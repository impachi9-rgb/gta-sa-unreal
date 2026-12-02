# ADR 0168: Задержка ввода — порядок тиков, замер ввод→кадр, Reflex, сырая мышь в рабочем потоке

- **Статус:** предложено
- **Дата:** 2026-12-02
- **Группа:** оптимизация (хост; геймплей и `gta_sa.exe` не затронуты)

## Контекст

TODO в `docs/bugs.ru.md`: где ждёт лимитер кадров (`framelimit`, `t.MaxFPS`) — до чтения мыши или
после (идея ModernFpsLimit: ждать, потом читать свежий ввод), замерить задержку ввод→кадр, NVIDIA
Reflex / AMD Anti-Lag, цена мыши 8000 Гц (у владельца RTX 5070 и мышь 8 кГц).

Порядок кадра Unreal 5.8 (`Runtime/Launch/Private/LaunchEngineLoop.cpp`, `FEngineLoop::Tick`):

1. `UpdateTimeAndHandleMaxTickRate` — ожидание лимитера (у порта — `FSaFrameLimiter`, ADR бага 280:
   сетка стартов кадров, waitable timer высокого разрешения + отдача кванта; системный таймер не
   трогается);
2. `SetInputSampleLatencyMarker`, затем `PumpMessages` — `WM_INPUT` обрабатывается **сразу** при
   разборе очереди (`GPumpingMessagesOutsideOfMainLoop = false` → `DeferMessage` вызывает
   `ProcessDeferredMessage` немедленно) и попадает в `UPlayerInput` (накопитель);
3. `OnSamplingInput`, `FinishedInputThisFrame` (накопленные движения вьюпорта);
4. `GEngine->Tick` — тики акторов.

То есть **ожидание уже стоит перед чтением ввода**, как в ModernFpsLimit; переносить его не нужно.
Но в п. 4 была своя задержка: накопитель `UPlayerInput` переносится в читаемые значения
(`RawValue`, `bDown`, события нажатий) в тике `APlayerController` (`EvaluateKeyMapState`), а
`ASaBootstrapGameMode::PollInput` читает их в своём тике той же группы `TG_PrePhysics` без порядка
между актёрами. Замер ниже: игровой режим тикал раньше контроллера в **каждом** кадре — мышь и
клавиши каждого кадра читались кадром позже.

Мышь: в 5.8 сырой ввод на игровом потоке регистрируется **без** `RIDEV_NOLEGACY` (тот флаг — у
рабочего потока, `FWindowsRawInputRunnable::HandleRegister`), каждый пакет — `WM_INPUT`, два
`GetRawInputData` и `FSlateApplication::OnRawMouseMove`. В движке есть
`WindowsApplication.UseWorkerThreadForRawInput` (по умолчанию 0): сырой ввод читает поток
`WindowsRawInputThread` с приоритетом Highest, игровой поток после разбора очереди забирает
движения кадра одним суммарным `OnRawMouseMove` (`FWindowsApplication::ProcessWorkerInputs`) —
то же, что пакетирование через `GetRawInputBuffer`.

Reflex: в Unreal 5.8 есть собственный плагин Epic `Engine/Plugins/Runtime/Nvidia/Reflex`
(`IMaxTickRateHandlerModule` с `NvAPI_D3D_SetSleepMode`/`NvAPI_D3D_Sleep` и
`ILatencyMarkerModule` с маркерами NVAPI). NVAPI в движке — MIT
(`Engine/Source/ThirdParty/Licenses/NVAPI_v615.license`), плагин — часть движка под его EULA, как
весь остальной Unreal: это не закрытый SDK производителя, путь ADR 0153 (`Plugins/Vendor`) не нужен.
AMD Anti-Lag 2: в движке плагина нет; у AMD отдельный плагин, имён переменных из первичного
документа нет — не подключён.

## Решение

1. **Порядок тиков.** Игровой режим получает предпосылку тика — `APlayerController`
   (`AddTickPrerequisiteActor`, при первом `PollInput` с контроллером): ввод, разобранный в этом
   кадре, читается в этом же кадре. `-SaInputBeforeController` — прежний порядок.
2. **Замер** `-SaInputLatencyLog` (`SaInputLatency.cpp`): свой `ILatencyMarkerModule` (маркеры
   движка: выборка ввода перед разбором очереди, present на RHI-потоке, иначе конец отправки кадра),
   препроцессор Slate (время каждого сырого движения мыши при доставке), `InputRead` из `PollInput`
   (в каком кадре прочитано). Без окна мыши нет: каждые 11 кадров контроллеру даётся движение на
   1 отсчёт сразу после разбора очереди — как его доставила бы очередь. `-SaRawMouseLoad=<Гц>` —
   синтетическая нагрузка: столько `OnRawMouseMove` в секунду по одному. Скрипт
   `tools\measure_frame_latency.ps1`.
3. **Опция «Low latency»** (`lowlatency`: Off / On / On + boost, экран Display): плагин Reflex
   включён в `SaUnreal.uproject` (Win64) и подгружается из кода, если проектный файл пакета старый;
   опция делает то же, что `UReflexBlueprintLibrary::SetReflexMode` (флаги 1/3), но только
   обработчикам производителя, не лимитеру порта. Reflex регистрируется раньше лимитера порта и,
   включённый, сам ведёт темп кадров (`NvAPI_D3D_Sleep`, лимит кадров — его минимальный интервал);
   выключенный — лимитер порта как раньше. Без NVIDIA значение недоступно (`IsAvailable`).
   `r.XeLL.Enabled`/`t.Streamline.Reflex.Enable` по-прежнему ставит только генерация кадров.
4. **Сырая мышь в рабочем потоке:** `WindowsApplication.UseWorkerThreadForRawInput=1` в
   `SaUnrealModule::StartupModule` (не в редакторе). `-SaRawInputOnGameThread` — путь движка по
   умолчанию.

## Отвергнутые варианты

- Перенести ожидание лимитера перед чтением ввода — оно уже там (п. 1 контекста).
- Свой Reflex через NVAPI в `SaUnreal` — дублирует плагин движка.
- Свой `GetRawInputBuffer` в обработчике `IWindowsMessageHandler` — рабочий поток движка уже
  пакетирует движения кадра и снимает с игрового потока и `PeekMessage`/`DispatchMessage`.
- Мерить 8000 Гц через `SendInput` — сырой ввод приходит только окну на переднем плане (без
  `RIDEV_INPUTSINK`), а `SendInput` двигал бы курсор владельца; без окна (`-RenderOffscreen`,
  нулевое приложение) сырого ввода нет вовсе.

## Измеренный результат

Пакет ветки (`tools\branch_package.ps1`), D3D12, без окна, 1920×1080, CJ на Гроув-стрит, без
скриптов и населения, 40 с, первые 20 с не считаются; по одному прогону. Без окна нет swapchain и
present: конец кадра — конец отправки кадра на RHI-потоке (`SetRenderSubmitLatencyMarkerEnd`),
то есть **GPU и очередь показа не входят** (GPU кадра здесь 0,6–0,8 мс, frame-evenness.ru.md).

| случай | ввод→отправка p50 / p99 / max, мс | прочитано в кадре +0 / +1 | кадр p50 / p99, мс |
|---|---|---|---|
| без лимита, прежний порядок (`-SaInputBeforeController`) | 8,24 / 11,00 / 13,32 | 0 / 764 | 2,46 / 3,54 |
| без лимита | 5,33 / 6,54 / 8,09 | 822 / 0 | 2,29 / 3,14 |
| 60 | 4,30 / 5,40 / 5,69 | 116 / 0 | 16,67 / 18,12 |
| 144 | 3,60 / 4,42 / 4,79 | 276 / 0 | 6,93 / 8,20 |
| 240 | 3,46 / 4,52 / 5,10 | 460 / 0 | 4,19 / 5,48 |
| 144 + Reflex On | 3,57 / 4,47 / 4,71 | 276 / 0 | 6,96 / 8,09 |

- Прежний порядок добавлял ровно кадр: +2,9 мс при ~2,4 мс кадра без лимита; при лимите 60 это
  было бы +16,7 мс (не мерилось отдельно — следует из «+1 кадр» в каждом случае).
- С лимитом ввод→отправка не растёт (4,3 мс при кадре 16,7): ожидание стоит до выборки ввода.
  С лимитом меньше, чем без него: без лимита рендер-поток и RHI заняты предыдущим кадром.
- Первый прогон 144/240 дал кадр p99 22,7/19,0 мс и ввод→отправка p99 23/27 мс; повтор того же
  exe — 8,2/5,5 и 4,4/4,5. Разовый шум (что-то ещё на машине), не лимитер; не исследовался.
- Reflex On без окна: включается (маркеры Reflex `GetEnabled`), темп 144 держится, но его
  собственная задержка — 0 (Reflex меряет до показа, а present нет). Выигрыш Reflex — в очереди
  GPU/показа, которой без окна нет: **не измерен**.
- Нагрузка сырой мыши на игровой поток (только путь Slate после `GetRawInputData`, без цены
  самих `WM_INPUT`): 1000 Гц — 0,02 / 0,06 мс на кадр (p50/p99), 7,5 мкс на движение;
  8000 Гц — 0,06 / 0,17 мс на кадр, 3,1 мкс на движение (p50) при кадре 2,4 мс (~19 движений).
  При 60 FPS это ~133 движения на кадр, ~0,4 мс плюс неизмеренная цена Win32. С рабочим потоком
  движка Slate получает одно движение на кадр.
- Разбор очереди сообщений без окна — 0,00 мс p50 (сообщений нет).

## Что не проверено

- Ничего не запускалось с окном и настоящей мышью: present, очередь показа, Reflex, рабочий поток
  сырого ввода (в том числе кнопки мыши через него) и цена 8000 Гц на Win32. Для владельца:
  `Play.cmd` + `-SaInputLatencyLog` даёт в логе ввод→present по настоящей мыши, число сырых движений
  за кадр и длину разбора очереди; сравнить с `-SaRawInputOnGameThread` и с Low latency On.
- Цель редактора не собиралась (меняются только хост и каталог настроек; ядро — `ctest -R
  graphics_settings`).

## Как вернуть / выключить

- Порядок тиков: `-SaInputBeforeController`.
- Сырая мышь на игровом потоке: `-SaRawInputOnGameThread`.
- Reflex: «Low latency» Off (по умолчанию) или `-SaGfx=lowlatency:off`; плагин — удалить запись
  `Reflex` из `SaUnreal.uproject`.

## Где код

- `Source/SaUnreal/Private/SaInputLatency.cpp`, `Public/SaInputLatency.h` — замер.
- `Source/SaUnreal/Private/SaBootstrapGameMode.cpp` (`PollInput`) — порядок тиков, `InputRead`.
- `Source/SaUnreal/Private/SaGraphicsOptions.cpp` — опция `lowlatency`, обработчики производителя.
- `Source/SaGameCore/Private/GraphicsSettingsCatalog.cpp`, `tests/graphics_settings_behavior.cpp`.
- `Source/SaUnreal/Private/SaUnrealModule.cpp` — рабочий поток сырого ввода.
- `SaUnreal.uproject` — плагин Reflex; `tools/measure_frame_latency.ps1`; `docs/bootstrap.md`.
