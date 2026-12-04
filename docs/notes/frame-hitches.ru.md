# Рывки кадра: шейдеры, PSO-кэш, бюджеты хоста, журнал пиков (баги 20, 168)

Продолжение `frame-time.ru.md`. Жалобы: кадр иногда до 12 мс (20); просьба о предкомпиляции
шейдеров и групповой отрисовке теней (168). В exe ничего из этого нет: он не компилирует шейдеры
и не создаёт компонентов, поэтому всё ниже — цена Unreal на стороне хоста, а не отклонение игры.
Симуляция, порядок и число созданий в ядре не менялись.

## Что выяснилось до кода

- **На D3D11 PSO-кэша нет.** Проект рисует через D3D11 (`DefaultGraphicsRHI_DX11`). В UE 5.8
  `GRHISupportsPipelineFileCache` и `GRHISupportsPSOPrecaching` ставят только D3D12, Vulkan, Metal и
  OpenGL (`D3D12RHI.cpp:156-157`); `FPipelineFileCacheManager::ShouldEnableFileCache` на D3D11
  возвращает false. Значит, `r.ShaderPipelineCache.*` и PSO precaching на нынешнем RHI не делают
  ничего, и одна настройка кэша рывков не уберёт.
- **D3D12 можно включить без второго кука.** D3D12 RHI берёт для SM5 тот же формат `PCD3D_SM5`
  (`WindowsD3D12Device.cpp:962`), а список `D3D12TargetedShaderFormats` проекта был пуст. Добавлен
  `+D3D12TargetedShaderFormats=PCD3D_SM5`: `-d3d12` работает на уже приготовленных шейдерах.
- **Для D3D11 у движка есть `r.CreateShadersOnLoad`.** При регистрации шейдерной карты материала
  (`FMaterialShaderMap::Register`) создаются все её RHI-шейдеры (`BeginCreateAllShaders`), а не
  при первой отрисовке. Это и есть прогрев для D3D11.
- **Тени уже рисуются группами.** Стенсильные тени — один проход объёмов на весь кадр (один
  `DrawPrimitive` на все треугольники пула 64) и один проход затенения
  (`SaBootstrapStencilShadows.cpp`); тени педов идут проходами основного рендера (баг 81,
  `frame-time.ru.md`). Отдельной «групповой отрисовки теней» делать не пришлось; если просьба была о
  другом — нужен кадр/место, где тени дорогие (`-SaProfileSystems=shadows,pedshadows`).

## Что сделано

### Шейдеры (168)

- `Config/DefaultEngine.ini`: `r.CreateShadersOnLoad=1`; `r.ShaderPipelineCache.Enabled=1`,
  `StartupMode=1` (быстрый режим с начала); `[DevOptions.Shaders] NeedsShaderStableKeys=true` (кук
  пишет `Metadata/PipelineCaches/*.shk`, без них запись не превратить в кэш);
  `+D3D12TargetedShaderFormats=PCD3D_SM5`.
- `SaShaderWarmup.cpp` (вызовы в `BeginPlay`, на конце экрана загрузки и в `EndPlay`):
  - до экрана загрузки грузит все `UMaterial` из `/Game/SaMaterials` (25 родителей мира, педов,
    машин, эффектов, воды, теней) через реестр ассетов и вызывает `BeginCreateAllShaders` их карт
    (с `r.CreateShadersOnLoad` они уже созданы при загрузке — вызов страхует старый конфиг);
    материалы держатся до конца прогона. Лог `Shader warm-up: N materials ..., M shaders`.
  - лог `Shaders: RHI ...; PSO file cache on/off (supported), PSO precaching ..., N PSOs to
    precompile` — что умеет текущий RHI;
  - PSO-кэш: быстрый режим, пока виден экран загрузки, фоновый после
    (`FShaderPipelineCache::SetBatchMode`); экран загрузки не ждёт конца предкомпиляции;
  - с `-logPSO` в конце прогона сохраняет запись (`SavePipelineFileCache(BoundPSOsOnly)`;
    автосохранение движка в 5.x выключено как сломанное).
- `tools/record_pso.ps1`: прогоняет пакет вне экрана с `-d3d12 -logPSO` по путям `fly` и `play`,
  копит записи в `build\pso\recordings`, затем `ShaderPipelineCacheTools expand` записей вместе со
  стабильными ключами кука в `Build\Windows\PipelineCaches\PSO_SaUnreal_PCD3D_SM5.spc` (производное
  от контента пользователя, игнорируется Git). Следующий `package.ps1 -Full` находит `.spc` и кладёт в
  пак `SaUnreal_PCD3D_SM5.stable.upipelinecache` (`UCookOnTheFlyServer::CreatePipelineCache`).
- `tools/package.ps1` пишет рядом с Play.cmd `Play-D3D12.cmd` (`SA_RHI=d3d12`) и сообщает, вложен ли
  кэш (`PSO cache bundled: ...`). `Play.cmd` берёт RHI из `SA_RHI` (по умолчанию `d3d11`).

### Бюджеты хоста (20)

- **Компоненты стримера** (`SaWorldStreamer.cpp`): новый `UInstancedStaticMeshComponent`
  (NewObject, материалы, `RegisterComponent`) — не больше `-SaComponentBudgetMs=` (1.0 мс) игрового
  потока за кадр; одно создание за кадр проходит всегда. Сущность, у модели которой компонента ещё нет,
  ждёт в очереди (в порядке ядра: ближние и видимые первыми) и создаётся в начале следующего `Draw`;
  инстанс в уже существующем компоненте добавляется сразу. `LoadScene` создаёт всё разом.
  Удаление RW-объекта или модели убирает сущность из очереди. Лог в конце прогона:
  `Component budget: ... ms a frame; N instances waited, at most K at once`; CSV-столбец
  `SaUnreal/DeferredCreates`. Переходы в набор затухания (`Moves`) бюджетом не ограничены: отложенный
  переход сломал бы учёт альфы (значение уже записано в `EntityFade`).
- **HLOD-прокси** (`SaWorldHlod.cpp`): не больше `-SaHlodCreatesPerFrame=` (2) новых компонентов
  прокси за кадр; ячейка без компонента держит свои сущности, как с ещё не загруженным мешем.
- **Выделения памяти за кадр:** массивы альфы и переходов `FSaWorldStreamer::Draw` (по float на
  каждую сущность мира, десятки тысяч) живут между кадрами, а не создаются каждый кадр.
- Просмотр остального хоста: `UMaterialInstanceDynamic::Create` везде при создании объекта или
  кэшируется (стример — один MID на исходный материал); синхронная загрузка в кадре одна —
  `SyncRead` внутри `LoadScene`, как в exe. Сборка мусора — уже 0.5 мс за кадр (`frame-time.ru.md`);
  журнал пиков показывает, совпал ли пик со сборкой.

### Журнал пиков `-SaHitchLog[=мс]`

`SaProfileSystems.cpp`: с ключом области `SA_SYSTEM_SCOPE` работают и без `-SaProfileSystems`
(окна с выключением систем — нет). Каждый кадр длиннее порога (8 мс) — строка лога `Hitch at ...`
и строка в `Saved/Perf/<имя>-hitches.csv`: время кадра, игровой поток (движок), последние
известные рендер-поток и GPU (могут отставать на кадр), шаги симуляции, созданные компоненты
(стример и HLOD), сборка мусора и её время, пакеты асинхронной загрузки, текстуры, ждущие стриминга,
время каждой системы и «прочее» игрового потока (вне областей). В конце (`Hitches: ...`) — сколько
пиков возглавила каждая система. Сценарий `hitch-log-fly`.
Стеки потоков в кадрах пиков и ранжирование причин — `hitch-detector.ru.md` (ADR 0161).

## Сан-Фиерро на машине (баги 335, 280; ADR 0190)

Прогоны `sfdrive`/`sfdrivecold` (`tools\perf_routes.ps1 ... -Extra "-SaHitchLog=16"`, по 2) и стеки
(`hitch_report.py`). Кадры > 16 мс по системам:

- стриминг текстур — игровой поток ждёт задачи `FRenderAssetStreamingManager` (16–31 мс);
- рендер-поток ждёт RHI/рабочие потоки (20–35 мс) — совпадает с чужой нагрузкой машины, «после» при
  ~1 ядре чужой нагрузки не видно;
- чтение файлов на игровом потоке: первый `BreakObject` (скан всех glb, 25–32 мс), первая частица/след
  шин (PNG и `texdeband`, 20 мс), банки звука (`AudioBankLoader`, до 312 мс при занятом диске);
- сам журнал пиков (`Flush` на строку);
- PSO, GC, создание компонентов, асинхронная загрузка — ни одного тёплого пика.

Исправлено: банки читаются на рабочем потоке, как CdStream (`AudioFileSystem::ReadAsync`,
`-SaAudioSyncReads` — по-старому); `r.TextureStreaming=0` в профиле Windows (+0,6–1,4 ГБ видеопамяти);
список glb — задачей с загрузки; текстуры эффектов — за экраном загрузки (`-SaFxLazyTextures`); журнал
без сброса на строку. Итог (p99 / p99.9 / макс. / кадров > 16,7 / > 33,3, мс; среднее 2 прогонов):

| маршрут | до | после |
|---|---|---|
| sfdrive | 5,49 / 10,41 / 35,0 / 21 / 1,5 | 4,25 / 5,57 / 13,0 / 0 / 0 |
| sfdrivecold | 4,94 / 7,14 / 30,4 / 8 / 0 | 4,33 / 7,20 / 12,0 / 0 / 0 |

Кадров 50–80 мс, как у пользователя, вне экрана не было ни до, ни после. Разница с игрой пользователя:
звук с устройством, скрипты сюжета, `-SaSimHz=60`, холодный кэш диска (прогоны читают файлы из кэша ОС).
Чтение банков на игровом потоке — единственная найденная причина, которая растёт с холодным диском и
совпадает с появлением пешеходов; её больше нет. Не проверено в игре пользователя. Если пики останутся —
F9 в момент пика (`Saved/Hitches`).

Инструменты: строка прогона `perf_routes.ps1` теперь кончается `other processes N cores (...)` — сколько
CPU заняли другие процессы (компиляции других сессий дают ожидания рендер-потока);
`python tools\perf_routes_table.py build\perf-routes\<метка> ...` — таблица выше.
Не хватает инструмента, который сбрасывает кэш файлов ОС перед прогоном (холодный диск, как у
пользователя): `EmptyStandbyList` требует прав администратора.

Баг 346: задача-скан списка glb (`GBreakModelScan`, `SaBootstrapBreakObjects.cpp`) была глобальным
`TFuture`; его разрушали статические деструкторы CRT уже после того, как UE снёс пул событий
`FPlatformProcess`. Возврат события в пул читал ноль (`FLockFreePointerListLIFORoot::Push`), обработчик
падений UE падал на этом сам и завершал процесс кодом `ECrashExitCodes::CrashReporterCrashed` = 777003
после чистого `LogExit: Exiting.` (каждый запуск с `-SaPed`). Теперь future отпускается в
`FCoreDelegates::OnEnginePreExit`; скан по-прежнему живёт между уровнями до выхода. Найдено
`tools/debug_run.py` (ADR new-debug-run-exit-crash).

## Что координатору запустить и измерить

1. Собрать Unreal и `tools\package.ps1 -Full -CleanCook` (меняется `Config/`: стабильные ключи и
   формат D3D12). `-CleanCook` обязателен в первый раз: материал добавляет свои стабильные ключи только
   когда кук сохраняет его пакет (`UMaterial::Serialize` → `SaveShaderStableKeys`), а `-iterate`
   пропускает неизменённые материалы. Первый кук с `-iterate` так и записал только
   `ShaderStableInfo-Global-PCD3D_SM5.shk`; `expand` нашёл 28 PSO и ~100 раз написал
   `No shaders found with hash`. Последующие куки с `-iterate` берут ключи пропущенных пакетов из
   `Saved\Shaders\PCD3D_SM5\ShaderStableInfo-SaUnreal-PCD3D_SM5.shk` прошлого кука
   (`FEditorShaderStableInfo::AddExistingShaderCodeLibrary`). `record_pso.ps1` теперь требует именно
   `ShaderStableInfo-SaUnreal-*.shk` и иначе подсказывает `-CleanCook`.
2. `tools\run_frame_profile.ps1 -Name hitches-after -Extra "-SaHitchLog=6"` и тот же путь с
   `-Extra "-SaHitchLog=6 -SaComponentBudgetMs=0 -SaHlodCreatesPerFrame=0 -SaNoShaderWarmup"`
   (прежнее поведение, кроме `r.CreateShadersOnLoad`; его — `-dpcvars=r.CreateShadersOnLoad=0`) подряд
   одним exe: p99/p99.9, кадры > 6 мс в секунду, `Component budget:`; в CSV пиков — что их держит.
3. `tools\record_pso.ps1 -Clean` (старые записи ссылаются на шейдеры прошлого кука), затем снова
   `package.ps1 -Full`; лог пакета `PSO cache bundled`, лог игры с `-d3d12` — `Shaders: RHI D3D12; PSO
   file cache on (supported 1), ..., N PSOs to precompile` с N в сотнях и больше, а не 28. Код выхода
   `expand` скрипт теперь читает (раньше `exit )`: у объекта `Start-Process -PassThru` без открытого
   `Handle` пустой `ExitCode`).
4. D3D11 против D3D12 тем же путём: `run_frame_profile.ps1 -Name d3d12 -Rhi d3d12 -Extra "-SaHitchLog=6"`
   против `-Rhi d3d11` (новый параметр; два ключа RHI в одной командной строке — ошибка движка).
   Решение о RHI по умолчанию — по этим числам; заодно проверить MSAA и вид кадра на D3D12.

## Не сделано и не проверено

- Ничего не собиралось и не запускалось (Unreal-цель, пакет, игра): сессия «пишем сейчас,
  проверяем раз». Ядро не менялось, его тесты не запускались.
- Код прогрева, записи PSO и `record_pso.ps1` не проверены на деле: что `-d3d12` стартует на этом
  пакете, что запись появляется в `Saved/CollectedPSOs`, что `expand` принимает ключи кука и что кук
  кладёт кэш в пак.
- Сколько памяти добавит `r.CreateShadersOnLoad` (все шейдеры каждой загруженной карты, не только
  нужные фабрикам вершин) — не измерено.
- Драйвер D3D11 может доделывать шейдер при первой отрисовке с конкретным состоянием; прогрев
  создаёт шейдеры, но не рисует. Если пики первой отрисовки останутся — рисовать каждый материал
  один раз вне экрана за экраном загрузки.
- Экран загрузки не ждёт конца предкомпиляции PSO; если первый проход оставит пики после загрузки,
  держать экран до `NumPrecompilesRemaining() == 0` (с пределом).
- Бюджет переходов в набор затухания и создания машин/педов не вводился.
- `run_frame_profile.ps1 -Rhi d3d12` добавлен, но не запускался.
