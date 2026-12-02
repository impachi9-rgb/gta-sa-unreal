# ADR 0159: Deferred — единственный рендер проекта, forward + MSAA снят

- **Статус:** предложено
- **Дата:** 2026-12-02
- **Группа:** архитектура

## Контекст

Порт рисовал forward + MSAA 4x (ADR 0040). ADR 0156 добавил deferred вторым пакетом из того же
дерева и замерил оба на RTX 5070, 2560×1440, D3D12 (`tools\perf_renderer.ps1`, main `6745992b`):
GPU у deferred + TAA тот же или чуть меньше (−3…−8 %), кадр медленнее на 2–8 % из-за потока
рендера (p50 3,03 → 3,24 мс на `lscentre`), TSR добавляет +0,3…0,4 мс GPU. Рывки deferred-пакета
(11 кадров > 16,7 мс на `flight`), вероятно, от компиляции PSO: в пакете был кэш только SM5.

Владелец планирует RT, Lumen, апскейлеры производителей и современные шейдеры; в UE 5.8 всё это
требует deferred (`docs/notes/ray-tracing-study.ru.md`). Разница в 2–8 % по CPU при равном GPU —
цена, которую владелец принял: deferred становится единственным рендером, forward — история, его
больше не собирают и с ним не сравнивают. Цель дальше — сделать deferred как можно лучше и быстрее
(поток рендера — отдельная сессия).

## Решение

1. **Профиль ADR 0156 — в `Config/DefaultEngine.ini`:** `r.ForwardShading=False`, D3D12 — только
   `PCD3D_SM6`, D3D11 — `PCD3D_SM5` (запасной RHI, `Play-D3D11.cmd`, скрипты кадров с `-d3d11`),
   `r.DefaultFeature.AmbientOcclusion=False`, `r.DBuffer=False`. `r.MSAACount` из ini убран.
   Папка `Config/Custom/Deferred` удалена.
2. **Механизм второго рендера удалён:** `package.ps1 -Renderer` (свои кук, стейджинг, `Saved_Deferred`,
   `build\package-deferred`), `tools/renderer_args.ps1` и правка аргументов загрузчика, метка
   `renderer.txt` (`package.ps1` удаляет старую), подстановка профиля в `perf_routes.ps1`,
   `record_pso.ps1` и скриптах кадров. `tools/perf_renderer.ps1` и `perf_renderer_report.py`
   (forward против deferred) и `tools/perf_render_scale.ps1` (масштабы против MSAA) заменены
   `tools/perf_aa.ps1` / `perf_aa_report.py`: методы сглаживания и масштабы только в deferred.
3. **Сглаживание (опция `aa`, `GraphicsSettingsCatalog.cpp`):** TSR, TAA, SMAA (`r.AntiAliasingMethod
   5`, в движке есть), FXAA, DLAA (плагин DLSS на 100 %, путь производителей ADR 0153) и Game menu.
   Значения перечислены в `sa::gfx::AntiAliasing` (`GraphicsSettings.h`), хост ставит метод всегда.
   - **По умолчанию TSR на 100 %** (`kModernAa`, одна строка в `GraphicsSettings.h`; ini держит
     тот же метод до применения настроек). По движку TSR резче TAA на тонких деталях с альфа-тестом
     (провода, решётки, листва) и меньше двоится; Sharpen — постобработка тонмаппера с ореолами,
     а не восстановление деталей. Цена +0,3…0,4 мс GPU (ADR 0156). Кадры для окончательного выбора
     против TAA + Sharpen снимает координатор. Пресеты: Low — TAA (своё дешёвое TAAU при 67 %),
     Medium и High — значение по умолчанию, Ultra — TSR.
   - **Original — «Game menu»:** уровень сглаживания меню игры; выключен (так по умолчанию у
     exe) — без сглаживания, любой уровень — SMAA. Exe рисует каждый кадр сам по себе, без
     истории: резкие текстуры, ступеньки без сглаживания или MSAA. SMAA тоже сглаживает только
     края внутри одного кадра, без размытия и шлейфов, поэтому он ближе всего к MSAA. Число
     выборок меню эквивалента не имеет; это отклонение, лог `Antialiasing level n (kx in the
     executable): F10's "Game menu" anti-aliasing draws SMAA|none`.
   - **Upscaler:** Auto — апскейл самого метода (TSR, TAAU, DLAA), для SMAA, FXAA и «Game menu»
     ниже 100 % — TSR. Spatial — TAA и растяжение после него (`r.TemporalAA.Upsampling 0`); TSR и
     DLAA пространственного режима не имеют. Старое «Spatial после MSAA» ушло.
4. **Alpha to coverage** (ADR 0032, 0133) в deferred компилируется в обычный альфа-тест
   (`MaterialTemplate.ush`: `MATERIALBLENDING_MASKED_USING_COVERAGE` требует `FORWARD_SHADING`).
   Скрипты материалов (`ue_world_blend_modes.py`, `ue_car_vertex_material.py`,
   `ue_ped_vertex_material.py`) флаг больше не ставят. Узел маски оставлен: против порога он и
   есть тест exe `alpha >= reference`. У готового контента флаг остаётся и ничего не делает.
   Шаг `alpha coverage` в `setup_content.ps1` — это мипы с сохранением покрытия (баг 310), к MSAA
   отношения не имеет и остаётся.
5. **Дизеринг затухания** по индексу джиттера (ADR 0156) — единственный вариант:
   `ue_world_import.py` делает его новым материалам, `ue_world_dither_temporal.py` переводит
   готовый контент, `--revert` удалён. Без временного метода (SMAA, FXAA, без сглаживания) индекс
   0, то есть прежний неподвижный узор.
6. **Кэш PSO только SM6:** `record_pso.ps1` пишет `PSO_SaUnreal_PCD3D_SM6.spc` для одного пакета
   и удаляет устаревшие `PSO_SaUnreal_PCD3D_SM5.spc` и `Deferred\`. В Git кэш не хранится.
7. **Ночной замер:** `nightly_regression.ps1` сравнивает только с ночью, отрисованной так же
   (блок `rendering` отчёта: RHI, уровень, рендер, метод AA, масштаб). Первая ночь на deferred SM6
   становится новой базой, без ложных «регрессий» против forward. `FSaFrameRecorder` больше не
   пишет `msaa_count`.
8. **`r.CreateShadersOnLoad=1` только в игре** (`Config/DefaultDeviceProfiles.ini`: профиль
   `Windows` — 1, `WindowsEditor` — 0). Первый чистый кук после этого ADR падал через ~30 с на
   «Compiling global changed shaders»: `FShaderMapResource_InlineCode::InitRHI is unable to create
   a shader: frequency=11` (`ShaderResource.cpp:723`). Механизм: кук (и любой commandlet редактора)
   работает на Null RHI, а платформа шейдеров процесса — первая из `D3D12TargetedShaderFormats`,
   теперь `PCD3D_SM6`. Для SM6 `DataDrivenPlatformInfo.ini` задаёт `bSupportsWorkGraphs=true`, и в
   глобальную карту попадает `FDispatchShaderBundleWorkGraph` (`SF_WorkGraphComputeNode`,
   `ShaderBundles.cpp`). При `r.CreateShadersOnLoad=1` `CompileGlobalShaderMap` для платформы
   процесса зовёт `BeginCreateAllShaders` с `bRequired`, а Null RHI на `RHICreateWorkGraphShader`
   возвращает пустую ссылку (умолчание `FDynamicRHI`) — фатальная ошибка. Пакет ADR 0156 куковался,
   потому что база тогда начиналась с SM5 (без work graphs), а SM6 добавлял оверлей; кэши (`Saved`,
   DDC, `ShaderAutogen`) ни при чём. Игра читает профиль `Windows` до инициализации RHI, так что
   прогрев шейдеров (баг 168) прежний; D3D12 создаёт work-graph шейдер без обращения к устройству
   (`D3D12Shaders.cpp`), поэтому в игре ошибки нет. Редактору и commandlet'ам создание при загрузке
   ничего не даёт: они создают шейдеры при первом использовании, как движок по умолчанию.

## Отвергнутые варианты

- **Оставить forward собираемым** (второй пакет наоборот) — два кука, два кэша PSO, двойная
  проверка каждого изменения графики. Владелец отказался сравнивать дальше.
- **Оставить SM5 для D3D12 рядом с SM6** — D3D12 и так выбирает SM6; SM5 нужен только для
  сравнения с forward на том же уровне, а сравнения больше нет.
- **Убрать D3D11 совсем** (кук только SM6, вдвое меньше шейдеров) — сценарии, `Play-D3D11.cmd` и
  скрипты кадров запускают `-d3d11`. Это отдельное решение, оно меняет все сценарии.
- **Выключить work graphs** (переопределить `bSupportsWorkGraphs` для SM6) — в проекте нет
  настройки, которой движок это разрешает, и падение вызывает не сам шейдер, а создание всех
  шейдеров на Null RHI. Опция кука (`-dpcvars=r.CreateShadersOnLoad=0`) чинила бы только
  `package.ps1`, а не скрипты `tools/ue_*.py` с `-nullrhi`; чистка кэшей не помогает (кэш тут ни при чём).
- **«Game menu» = TAA или TSR** — у exe нет истории кадров, а временные методы дают размытие и
  шлейфы, которых в оригинале нет.
- **Уровень меню → качество SMAA** (2x/4x/8x → `r.SMAA.Quality` 1/2/3) — придуманное соответствие
  без опоры в exe. Взят один вид SMAA (качество движка по умолчанию, 2).

## Измеренный результат

Новых замеров нет: эта сессия не собирала пакет и не запускала игру. Основание — числа ADR 0156:
равный GPU, кадр в deferred дольше на 2–8 % (поток рендера). Проверено: ядро и
`graphics_settings_behavior` (новый тест `AntiAliasingIsDeferredOnly`), компиляция цели Unreal
`SaUnreal Win64 Development`. Кадры TSR против TAA + Sharpen и против SMAA, кук, кэш PSO SM6 и
ночной замер — у координатора.

Пункт 8 (2026-12-02): `tools\package.ps1 -Full -CleanCook` после переноса проходит (кук 442 с на
`PCD3D_SM6`, профиль `WindowsEditor`, пакет 16,9 мин, кэш PSO ещё не записан). Сценарий
`loading-screen` проходит (он запускает `-d3d11`, SM5). Отдельный запуск того же пакета без
`-d3d11`, `-RenderOffscreen`: D3D12, `PCD3D_SM6`, профиль `Windows`, `r.CreateShadersOnLoad 1`
(`LogSaShaderWarmup`), экран загрузки и первый игровой кадр.

## Как вернуть поведение exe / выключить

Сглаживание как у exe — режим Original или `-SaGfx=aa:gamemenu` (уровень меню: выключен — нет,
иначе SMAA). Вернуть forward нельзя без отката этого ADR: профиля и механизма второго пакета
больше нет (они в истории, коммиты ADR 0156 `3796fe7f`, `630fa47d`).

## Где код

- `Config/DefaultEngine.ini`, `Config/DefaultDeviceProfiles.ini`, `.gitignore`
- Ядро: `Source/SaGameCore/Public/GraphicsSettings.h` (`AntiAliasing`, `kModernAa`),
  `Private/GraphicsSettingsCatalog.cpp`; тест `tests/graphics_settings_behavior.cpp`
- Хост: `Source/SaUnreal/Private/SaGraphicsOptions.{h,cpp}`, `SaBootstrapGameMode.cpp`
  (`ApplyAntialiasing`), `SaInterface.cpp`, `SaFrameRecorder.cpp`
- Инструменты: `tools/package.ps1`, `tools/record_pso.ps1`, `tools/perf_routes.ps1`,
  `tools/perf_aa.ps1`, `tools/perf_aa_report.py`, `tools/nightly_regression.ps1`,
  `tools/capture_view.ps1`, `tools/capture_series.ps1`, `tools/capture_scenario_series.ps1`,
  `tools/ue_world_blend_modes.py`, `tools/ue_car_vertex_material.py`,
  `tools/ue_ped_vertex_material.py`, `tools/ue_world_import.py`, `tools/ue_world_dither_temporal.py`
- Заметки: `docs/notes/deferred-vs-forward.ru.md` (история), `ue-graphics.ru.md`,
  `upscalers.ru.md`, `graphics-settings.ru.md`, `docs/bootstrap.md` («Renderer: deferred only»)
