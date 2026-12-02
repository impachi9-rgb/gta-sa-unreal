# Отложенный рендер (deferred) рядом с forward + MSAA

> **Историческая заметка.** С [ADR 0159](../adr/0159-deferred-only.ru.md) (2026-12-02) deferred —
> единственный рендер проекта, forward + MSAA снят и больше не собирается и не сравнивается.
> Механизм второго пакета, описанный ниже (`Config/Custom/Deferred`, `package.ps1 -Renderer
> Deferred`, `tools/renderer_args.ps1`, `renderer.txt`, `tools/perf_renderer.ps1`), удалён;
> профиль перенесён в `Config/DefaultEngine.ini`. Заметка оставлена как запись замера, на котором
> держится решение: GPU одинаковый, кадр в deferred на 2–8 % дольше из-за потока рендера.

Ветка `claude/serene-roentgen-3688ce`, ADR 0156. Задача: сделать deferred-вариант собираемым из того
же дерева, не трогая вариант по умолчанию, найти, что в нём ломается на нашем unlit-контенте,
написать замер обоих режимов и посчитать цену поддержки двух. Владелец планирует RT, DLSS и
современные шейдеры; в UE 5.8 всё это требует deferred (`ray-tracing-study.ru.md`, раздел 1).

**Что сделано и что нет.** Механизм сборки, правки инструментов и скрипт замера готовы. Кук,
упаковка и запуски игры **не делались**: владелец играл, задача их запрещала. Поэтому чисел
производительности здесь нет, раздел 5 — что запустить и как читать. Всё, что про вид кадра,
выведено из исходников движка и проекта, кадрами **не проверено**.

## Коротко

* `tools\package.ps1 -Renderer Deferred -Full` собирает `build\package-deferred` из того же дерева:
  кукер читает `Config/Custom/Deferred/DefaultEngine.ini` (`r.ForwardShading=False`, TAA, SM5 + SM6,
  без SSAO и DBuffer), свои папки кука, стейджинга и `Saved`. Пакет по умолчанию не меняется.
* Готовый deferred-пакет сам передаёт игре свой профиль: аргументы `-ini:` вшиты в загрузчик
  `Windows\SaUnreal.exe`. `Play.cmd`, `run_scenarios.ps1`, `colour_survey.ps1` работают без правок,
  скрипты, запускающие внутренний exe, получили одну строку (`tools\renderer_args.ps1 -Game`).
* Кадр unlit-контента в deferred тот же, кроме сглаживания: MSAA в deferred нет. Альфа-тест теряет
  alpha to coverage, тонкие провода и столбы зависят от TAA/TSR/SMAA, у педов TAA/TSR даёт
  ореолы (нет векторов движения у CPU-скиннинга). Дизеринг LOD исправлен: под TAA он теперь
  сглаживается, forward-кадр не меняется.
* Цена второго режима измерена пока только для forward: полный кук 7,3 мин (9,2 мин весь пакет),
  пакет 3,25 ГБ. Второй режим — второй такой же кук и пакет, свой кэш PSO и свои прогоны
  сценариев. Рекомендация — раздел 7: **два пакета, deferred собирать только по запросу** до замера;
  после замера — правило выбора между «двумя пакетами» и «весь проект на deferred».

## 1. Как собрать deferred из того же дерева

### Почему не один пакет и не `CustomConfig` в цели

Рендерер задаётся при компиляции шейдеров на всю платформу (`ray-tracing-study.ru.md`, раздел 1),
так что deferred — это второй кук. Штатный способ второго профиля — `CustomConfig` в
`*.Target.cs`: UnrealBuildTool вписывает его в исполняемый файл (`CUSTOM_CONFIG`, глобальное
определение компиляции, `UEBuildTarget.cs`), и тогда UAT стейджит `Config/Custom/<имя>`. Глобальное
определение требует уникальной среды сборки, а установленный UE 5.8 её не допускает (то же
ограничение, из-за которого `-LTCG` передаётся в командной строке, `package.ps1 -Shipping`).

### Что сделано

| Шаг | Где | Что |
|---|---|---|
| Профиль | `Config/Custom/Deferred/DefaultEngine.ini` (единственный источник) | `+D3D12TargetedShaderFormats=PCD3D_SM6`, `r.ForwardShading=False`, `r.AntiAliasingMethod=2` (TAA), `r.MSAACount=1`, `r.DefaultFeature.AmbientOcclusion=False`, `r.DBuffer=False`. `.gitignore` пропускает эту папку, профили регионов остаются вне Git |
| Кук | `package.ps1 -Renderer Deferred` | `-AdditionalCookerOptions=-CustomConfig=Deferred -saveddirsuffix=Deferred` (слой `{PROJECT}/Config/Custom/{CUSTOMCONFIG}`, как у `-Region`), `-CookOutputDir=build\cook-deferred\Windows`, `-stagingdirectory=build\stage-deferred`, архив в `build\package-deferred`, лог `build\package-deferred.log`, в конце время кука (`Took … to run UnrealEditor-Cmd`) |
| Игра | `tools\renderer_args.ps1 -Patch` | Собранная игра `Config/Custom` не читает (staging пропускает custom-папки без `CustomConfig` в квитанции цели, `CopyBuildToStagingDirectory.Automation.cs`). Ключи профиля уходят игре как `-ini:Engine:[Section]:Key=Value`, `+Key` дописывает массив (`ConfigCacheIni.cpp`, `OverrideFromCommandline`). Их получает ресурс 202 загрузчика (аргументы, которые `BootstrapPackagedGame` передаёт внутреннему exe; `Win/WinPlatform.Automation.cs`, язык 1033) |
| Метка | `build\package-deferred\renderer.txt` | `Deferred`; по ней `renderer_args.ps1 -Game` выдаёт аргументы для внутреннего exe |
| Ключи шейдеров | `-saveddirsuffix=Deferred` | Кук пишет стабильные ключи в `Saved\Shaders\<формат>` (`GetShaderCodeIntermediatePath`, `ProjectSavedDir()/Shaders`), а следующий `-iterate` forward-кука берёт их оттуда (`AddExistingShaderCodeLibrary`). Без суффикса deferred-кук подменил бы ключи forward, и кэш PSO ADR 0044 собирался бы с чужими |
| Кэш PSO | `record_pso.ps1 -Renderer Deferred` | Ключи из `build\cook-deferred`, записи в `build\pso\recordings-deferred`, кэш `Build\Windows\PipelineCaches\Deferred\PSO_SaUnreal_PCD3D_SM6.spc`. Кукер ищет `*SaUnreal_<формат>.spc` рекурсивно (`ShaderLibraryCooking.cpp`): forward SM6 не собирает и файл не берёт. Обратное: SM5-формат deferred-кука находит forward-файл и раскрывает его с deferred-ключами. Выживают только PSO общих шейдеров (глобальные, пост); D3D11 кэш не читает, D3D12 на SM5 их использует. Вреда нет, но это шум в логе кука |

Проверено без запуска игры:

* `renderer_args.ps1 -Patch` на копии загрузчика из `build\package-play`: ресурс 202 был
  `SaUnreal`, стал `SaUnreal /Game/Maps/WorldStream -SaRenderer=Deferred -ini:…`. Повторный
  `-Patch` идемпотентен, `-Renderer Forward` возвращает `SaUnreal`.
* Пропатченный загрузчик с подставленной вместо игры программой, которая пишет свою командную
  строку: внутренний exe получил вшитые аргументы, затем аргументы вызывающего.

### Найденные ловушки

* **Карта — первый токен.** Движок берёт карту из первого токена после имени проекта; если он
  начинается с `-`, открывается `GameDefaultMap` (`UnrealEngine.cpp`, разбор карты из командной
  строки), у нас это `ResourceProbe`. Загрузчик ставит свои аргументы *перед* аргументами
  вызывающего. Поэтому в ресурс 202 вшито `/Game/Maps/WorldStream` перед `-ini:`. Скрипты,
  запускающие внутренний exe, ставят `$rendererArgs` после карты. Следствие: deferred-загрузчик
  всегда открывает WorldStream, карта вызывающего игнорируется. Другую карту запускают внутренним
  exe.
* **Shipping не поддерживается.** `-ini:` в Shipping не действует
  (`ALLOW_INI_OVERRIDE_FROM_COMMANDLINE`), а встроить профиль в цель нельзя (см. выше).
  `package.ps1` отказывает на `-Renderer Deferred -Shipping`.
* **Уровень шейдеров.** D3D12 берёт старший заявленный уровень, который поддерживает карта
  (`WindowsDynamicRHI.cpp`), и только из заявленных в конфиге *запуска*. Поэтому `+…=PCD3D_SM6`
  тоже передаётся игре. SM5 в deferred-куке нужен для D3D11 (`Play-D3D11.cmd`, скрипты кадров с
  `-d3d11`) и для сравнения «тот же уровень, что у forward»:
  `-ini:GameUserSettings:[D3DRHIPreference]:PreferredFeatureLevel=sm5` (конфигурация замера
  `def-sm5-taa`; что движок это принимает, ещё не проверено, отчёт замера покажет).
* **Скрипты, которые запускают внутренний exe и ещё не знают профиля:** `run_frame_profile.ps1`,
  `run_look_frames.ps1`, `run_one_offscreen.ps1`, `run_pass_dump.ps1`, `port_ab_frames.ps1`,
  `run_streaming_routes.ps1`, `run_play_routes.ps1`, `measure_input_latency.ps1` и другие из
  списка `Start-Process` в `tools/`. На deferred-пакете им нужна одна строка, как в
  `capture_view.ps1`. Не сделано: по задаче эти скрипты на deferred не нужны.

## 2. Что в кадре иначе (аудит по исходникам)

| Что | Forward + MSAA сейчас | Deferred | Сделано |
|---|---|---|---|
| Unlit-материалы мира, педов, машин, неба | Emissive в цвет сцены | GBuffer пишется, но unlit в проход света не попадает; Emissive тот же. Кадр должен совпасть до сглаживания | — |
| Сглаживание | MSAA 4x из меню игры | `r.AntiAliasingMethod=3` в deferred движок превращает в «без сглаживания» (`SceneUtils.cpp`, `GetDefaultAntiAliasingMethod`). По умолчанию в профиле TAA. F10 «Game menu (MSAA)» возвращает значение профиля (TAA), TSR и апскейлеры ставят 4, как в forward. Уровень меню игры ни на что не влияет | Лог один раз: `Deferred renderer: the antialiasing level has no effect …` (`ApplyAntialiasing`). Значение уровня сохраняется |
| Alpha to coverage (`M_GtaWorld_AlphaTest*`, педы, машины: `use_alpha_to_coverage`) | Края листвы, заборов, волос сглажены покрытием MSAA | Без MSAA это обычный альфа-тест с порогом 100/255 или 140/255. Ступенчатые края, как в exe без сглаживания (по умолчанию в exe AA выключен), TAA их размывает и мерцает | — (кадры, раздел 6) |
| Щели на стыках (`seams-aa.ru.md`) | MSAA сглаживает в кодировке дисплея (сцена до `M_GtaDisplayDecode` в байтах дисплея); это и есть решение со стыками | Временной проход идёт **до** `BL_SceneColorBeforeBloom` (`PostProcessing.cpp`: апскейлер между AfterDOF и BeforeBloom), то есть тоже в кодировке дисплея. Субпиксельная щель мерцает точками с джиттером, история её усредняет в том же пространстве, что MSAA. Ожидание — как MSAA, не хуже | — (кадры) |
| Провода, столбы, тонкие ветки | Покрытие MSAA держит линии в 1 пиксель | TAA: тонкие линии бледнеют и мерцают (история отвергает субпиксельное). TSR лучше держит тонкую геометрию. SMAA (метод 5, в 5.8 есть) без истории: линия рвётся на точки, как без AA, но ореолов нет | SMAA в замере (`def-smaa`). В F10 его нет, это файл сессии меню |
| Затухание LOD дизерингом (ADR 0152) и HLOD-прокси | Шум IGN неподвижен на экране, MSAA его не сглаживает | Неподвижный узор TAA/TSR не усредняют: дырки остаются | **Исправлено:** шум сдвигается на индекс джиттера `View.TemporalAAParams.x` (`SceneRendering.cpp`). Без временного метода индекс 0, узор и forward-кадр прежние. С TAA/TSR узор меняется каждый кадр и сглаживается в затухание. Новые материалы — `ue_world_import.py`, готовые — `tools/ue_world_dither_temporal.py` (запускает координатор) |
| Ореолы | — | Педы скинятся на CPU в `ProceduralMesh`: векторов движения вершин нет, конечности и одежда двоят при TAA/TSR. Машины движутся трансформом, их скорости есть. Прозрачные эффекты без скоростей размазываются. Это то же, что forward + TSR сегодня (ADR 0153) | — (кадры; лечится выдачей предыдущих позиций вершин, отдельная задача) |
| Солнце и тени (ADR 0155) | Lit-копии, CSM в forward-маске теней | Те же lit-копии в проходе освещения deferred. Отличие — BaseColor в GBuffer хранится 8-битным sRGB, на сотые доли шага. Края теней CSM под TAA мягче | — (кадры с `-SaSunLight` в обоих пакетах) |
| SSAO | В forward его нет | В deferred включён по умолчанию, а на unlit без sky light не меняет ни пикселя (только непрямой свет) | Выключен в профиле |
| DBuffer-декали | Не используются | При `r.DBuffer=1` deferred форсирует полный предпроход глубины и читает DBuffer в каждом пикселе базового прохода (`ShouldForceFullDepthPass`) | Выключен в профиле: в проекте нет декалей. Forward полный предпроход делает всегда |
| Тени педов (`SaBootstrapPedShadows.cpp`) | `USceneCaptureComponent2D`, `SCS_SceneDepth`, только пед | Каждый захват — проход deferred-рендера (GBuffer для одного меша). Дороже по GPU, по кадру не отличается | Маршрут `crowd` в замере |
| Custom stencil (`r.CustomDepth=3`, баг 80) | Работает | Работает так же | — |
| Захват кадров, сценарии | — | Через загрузчик — без правок. Внутренний exe — через `renderer_args.ps1 -Game` | Правка в `capture_view`, `capture_series`, `capture_scenario_series`, `perf_routes`, `record_pso` |
| Отчёт `-SaPerf` | — | — | Блок `rendering` (рендерер, RHI, уровень, метод AA, MSAA, масштаб) и видеопамять (`video_memory_mb`, `peak_video_memory_mb`, по DXGI через `RHIGetMemoryStats`; в Shipping 0: RHI обновляет её только со STATS) |

## 3. Где расходится код двух режимов

* `Config/Custom/Deferred/DefaultEngine.ini` — весь профиль, 6 ключей.
* `ASaBootstrapGameMode::ApplyAntialiasing` — лог «уровень не действует» (одна ветка).
* `tools/package.ps1`, `renderer_args.ps1`, `record_pso.ps1` — ветки `-Renderer`. Пять скриптов
  кадров и замера — по одной строке.
* Материалы — ничего (дизеринг одинаков в обоих режимах, разница только в индексе джиттера).
* Ядро (`SaGameCore`) не затронуто.

Расходятся не код, а **поведение**: что значат уровень AA меню игры и F10 «Game menu (MSAA)»;
края альфа-теста; провода; ореолы педов; Shipping (только forward).

## 4. Цена двух режимов

| Что | Forward сейчас (измерено) | Второй режим |
|---|---|---|
| Полный кук | 436,75 с в `UnrealEditor-Cmd` (из них «cook by the book» 401,9 с), весь `BuildCookRun -Full` 9 мин 9 с, 130 531 пакет (`build\package-play.log`, 2026-11-14) | Ещё столько же на каждый `-Full`. В первый раз плюс холодная компиляция материалов deferred SM5 и SM6 (DDC общий, но шейдеры другие), не измерено: `package.ps1` печатает время кука, лог `build\package-deferred.log` |
| Диск | `build\package-play` 3,25 ГБ (паки 1,98 ГБ). Архивы шейдеров SM5: глобальный 13,0 МБ, проекта 5,1 МБ (`perf_renderer.ps1 -ReportOnly`) | ~3,3 ГБ пакета + кук и стейджинг в `build\`. Шейдеры SM5 + SM6 deferred — не измерено (таблица «Disk» отчёта) |
| Кэш PSO | Один, `record_pso.ps1` (2 пути × 240 с + раскрытие) | Второй такой же прогон и `-Full` после него. Кэш forward к deferred не подходит |
| Сценарии | Ночной прогон ≈ 95 мин последовательно, ≈ 17 мин `-Parallel 8` (AGENTS.md) | Если deferred проверять так же — вдвое. Разумно гонять на нём только `visual` и `perf` сценарии |
| Пакет для игрока | Один | Два ярлыка и две папки по 3,3 ГБ, если раздавать оба |

## 5. Замер: что запустить

Координатору, когда владелец не играет (GPU-лок, вне экрана, 2560×1440, D3D12; forward-пакет `-Full` — 9 мин, первый deferred-кук не измерен, замер ≈ 3 ч по длине маршрутов):

```powershell
tools\package.ps1 -Full                       # forward, если пакет не свежий
tools\package.ps1 -Renderer Deferred -Full    # первый раз: холодный кук SM5 + SM6
tools\perf_renderer.ps1                       # 15 конфигураций × 5 маршрутов × 1 прогон, ≈ 12 мин на конфигурацию
tools\perf_renderer.ps1 -Configs fwd-msaa4,def-taa,def-tsr -Runs 3 -Prefix renderer3   # ключевые три ещё раз, разброс
```

Конфигурации (`perf_renderer.ps1`, шапка): `fwd-msaa4` (опорная, MSAA принудительно 4x),
`fwd-taa`, `fwd-tsr`, `def-taa`, `def-tsr`, `def-smaa`, `def-sm5-taa`, масштабы ADR 0153
`fwd-67spatial`, `fwd-67tsr`, `def-67taa`, `def-67tsr` и то же для 50 % (`-Scales 85,77,67,58,50` —
все). Маршруты: `lscentre`, `fastdrive`, `flight`, `turn` (набор бага 280 со стримингом) и `crowd`.

Отчёт `build\perf-routes\renderer-report.md`: по маршрутам кадр mean/p99, GPU p50/p99, render thread
p50/p99, draw calls, примитивы, пик видеопамяти и разница с `fwd-msaa4`. Под таблицами — проверка,
что каждый прогон шёл в заявленном режиме (рендерер, метод AA, масштаб, уровень SM). Проверка
поймала обе намеренные ошибки на синтетических данных: forward-прогон под именем deferred и SM6
вместо SM5. Внизу — размеры пакетов и время куков.

**Чисел нет.** Ожидание по прошлым замерам: кадр 3–5 мс упирается в CPU, GPU занят 0,4–0,8 мс
(ADR 0040, 0152). Значит, deferred вероятно не меняет FPS даже при +0,3…1 мс GPU. На render thread
deferred может оказаться дешевле: forward всегда рисует полный предпроход глубины, deferred без
DBuffer — только непрозрачное без маски. Колонка draw calls это покажет. Это гипотеза, не результат.

## 6. Кадры, которые нужны для решения

Те же ракурсы в обоих пакетах. Внутренний exe получает профиль сам:

```powershell
foreach ($p in 'build\package-play', 'build\package-deferred') {
    $n = Split-Path -Leaf $p
    tools\capture_view.ps1 -Package $p -Name "seams-$n" -Camera '2441,-1662,26.9' -LookAt '2520,-1668,14.6' -Extra '-SaFreezeClock'
    tools\capture_view.ps1 -Package $p -Name "wires-$n" -Camera '2300,-1650,20' -LookAt '2400,-1650,25' -Extra '-SaFreezeClock'
}
python tools\frame_diff.py <seams-package-play.png> <seams-package-deferred.png>
```

Плюс `capture_series.ps1` пролёта ADR 0152 с `-SaFadeDither` на обоих пакетах (после
`tools/ue_world_dither_temporal.py`) и тот же ракурс с `-SaGfx=upscaler:tsr` и
`-ini:Engine:[ConsoleVariables]:r.AntiAliasingMethod=5` (SMAA). Смотреть: стыки, провода и столбы,
края деревьев, ореолы CJ при ходьбе, затухание. Ракурс проводов выше — пример, а не выверенная
точка; лучше взять из `poles-2.md`.

## 7. Рекомендация

Из трёх вариантов: только forward / два пакета / весь проект на deferred.

* **Только forward** — нет: RT, Lumen и DLSS в forward невозможны (`ray-tracing-study.ru.md`).
* **Сейчас: два пакета, deferred собирается только по запросу** (`package.ps1 -Renderer Deferred`),
  не в каждом батче и не в ночном прогоне. Цена, пока его не трогают, — ноль. Пакет по умолчанию,
  его кэш PSO и сценарии не меняются.
* **После замера** (раздел 5) и кадров (раздел 6) решить по правилу:
  - Если `def-taa` или `def-smaa` на всех маршрутах не хуже `fwd-msaa4` по кадру p99 и GPU p50
    больше чем на 10 % и 0,25 мс (порог `perf_routes_report.py --regression`) и владельца
    устраивают кадры стыков, проводов и листвы, то **весь проект на deferred**. Второй кук,
    второй кэш PSO и двойные сценарии исчезают, RT становится переключателем на ходу внутри
    одного пакета (`r.RayTracing.EnableOnDemand`). MSAA-картинка уходит, и это отклонение с
    отдельным ADR.
  - Иначе **два пакета надолго**: forward + MSAA по умолчанию, deferred — пакет «Modern/RT» для
    тех, кому нужны RT и DLSS. В батчах он собирается только по запросу, в ночном прогоне на нём
    гоняются только `perf` и `visual` сценарии.

## Что проверено и что нет

* Проверено: генерация аргументов из профиля; запись и чтение ресурса загрузчика на копии; передача
  аргументов загрузчиком (подставной внутренний exe); отчёт замера на синтетических данных
  (2 из 2 намеренных расхождений режима пойманы); сбор размеров forward-пакета; синтаксис
  PowerShell всех изменённых скриптов; сборка `SaUnreal Win64 Development` (`build_branch.ps1`).
* Не проверено (не запускалось по условию задачи): deferred-кук (что `-CustomConfig` с
  `-saveddirsuffix` проходят через `-AdditionalCookerOptions` UAT как ожидается); что игра с
  `-ini:` действительно стартует в deferred (это покажет блок `rendering` в отчёте `-SaPerf` и лог
  `Deferred renderer: …`); `PreferredFeatureLevel=sm5`; все числа; все кадры; скрипт
  `ue_world_dither_temporal.py` на Content (Content есть только в главном checkout). Редактор
  (`SaUnrealEditor`) не собирался.
