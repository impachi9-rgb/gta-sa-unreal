# ADR 0156: Отложенный рендер вторым пакетом из того же дерева, решение о переходе — по замеру

- **Статус:** предложено
- **Дата:** 2026-12-02
- **Группа:** инструменты

## Контекст

Владелец планирует RT, DLSS и современные шейдеры. В UE 5.8 RT-тени, Lumen и MegaLights работают
только в deferred на SM6 (`docs/notes/ray-tracing-study.ru.md`). Апскейлеры производителей требуют
временного метода сглаживания, то есть не MSAA (ADR 0153). Порт рисует forward + MSAA 4x (ADR 0040).
Рендерер задаётся при компиляции шейдеров на всю платформу, так что deferred — это второй кук.
Владелец хочет иметь deferred под рукой и не медленнее нынешнего forward. Отвечать надо замерами.

## Решение

1. **Профиль** `Config/Custom/Deferred/DefaultEngine.ini`: `r.ForwardShading=False`, TAA
   (`r.AntiAliasingMethod=2`), `+D3D12TargetedShaderFormats=PCD3D_SM6` рядом с SM5,
   `r.DefaultFeature.AmbientOcclusion=False` и `r.DBuffer=False`. Последние два — проходы
   deferred, которые на этом контенте не меняют пикселя: SSAO гасит только непрямой свет, а его у
   unlit нет; декалей в проекте нет, а DBuffer форсирует полный предпроход. Пакет по умолчанию
   профиль не читает.
2. **Сборка:** `tools\package.ps1 -Renderer Deferred [-Full]` — кук с `-CustomConfig=Deferred`
   и `-saveddirsuffix=Deferred` (иначе ключи шейдеров в `Saved\Shaders\<формат>` подменили бы
   ключи forward-кука, а по ним `-iterate` собирает кэш PSO ADR 0044), свои `build\cook-deferred`,
   `build\stage-deferred`, `build\package-deferred`, лог `build\package-deferred.log`.
3. **Запуск:** собранная игра `Config/Custom` не читает, поэтому ключи профиля — это `-ini:`
   аргументы (`tools\renderer_args.ps1`). Они вшиты в загрузчик `Windows\SaUnreal.exe` (ресурс 202,
   после `/Game/Maps/WorldStream`: карта — первый токен). Скрипты, запускающие внутренний exe,
   добавляют их сами (`renderer_args.ps1 -Game`, по метке `renderer.txt`). Только Development.
4. **Свой кэш PSO:** `tools\record_pso.ps1 -Renderer Deferred` пишет
   `Build\Windows\PipelineCaches\Deferred\PSO_SaUnreal_PCD3D_SM6.spc`.
5. **Видно в замерах:** отчёт `-SaPerf` получил блок `rendering` (рендерер, RHI, уровень, метод AA,
   MSAA, масштаб) и видеопамять. Игра один раз пишет в лог, что уровень MSAA меню в deferred не
   действует.
6. **Дизеринг затухания** (HLOD-прокси, `-SaFadeDither`) сдвигается на индекс джиттера
   `View.TemporalAAParams.x`. Без временного метода индекс 0, и кадр forward + MSAA не меняется.
   Под TAA/TSR узор сглаживается в затухание вместо дырок. Новые материалы — `ue_world_import.py`,
   готовые — `tools/ue_world_dither_temporal.py`.
7. **Замер:** `tools\perf_renderer.ps1` гоняет оба пакета по маршрутам `lscentre`, `fastdrive`,
   `flight`, `turn` и `crowd`: forward MSAA 4x / TAA / TSR, deferred TAA / TSR / SMAA / SM5, масштабы
   ADR 0153. Отчёт `build\perf-routes\renderer-report.md` (`tools/perf_renderer_report.py`)
   проверяет, что каждый прогон шёл в заявленном режиме.
8. **Порядок до замера:** deferred-пакет собирается только по запросу координатора или владельца,
   не в батчах и не ночью. Правило выбора после замера — `docs/notes/deferred-vs-forward.ru.md`,
   раздел 7.

## Отвергнутые варианты

- **`CustomConfig = "Deferred"` во второй цели `*.Target.cs`** — штатный путь. Но это глобальное
  определение `CUSTOM_CONFIG`, оно требует уникальной среды сборки, а установленный UE 5.8 её не
  собирает.
- **Подложить ini рядом с паком** (`Saved\Config`, `Config\UserEngine.ini`). Собранная игра не
  читает сохранённые ini (`ConfigContext.cpp`, `GenerateDestIniFile`), а свободные ini вне пака
  ограничены (`IsNonPakFilenameAllowed`). `-ini:` уже работает в `Play.cmd`
  (`LocalPlayerClassName`).
- **Аргументы только в `Play.cmd`** — сценарии и скрипты кадров запускают игру сами и стартовали
  бы forward на deferred-шейдерах.
- **Сразу перевести проект на deferred** — меняет картинку по умолчанию (MSAA, решение со
  стыками). Задача это запрещала, и чисел, чтобы решать, ещё нет.
- **Только SM6 у D3D12** — тогда D3D11 и сравнение с forward на том же уровне шейдеров
  невозможны. SM5 оставлен; уровень выбирается при запуске.

## Измеренный результат

Цена кадра **не измерена**: кук и запуск игры отложены, владелец играл. Измерено: forward-пакет —
3,25 ГБ, паки 1,98 ГБ, архивы шейдеров SM5 13,0 + 5,1 МБ; полный кук forward — 436,75 с в
`UnrealEditor-Cmd`, весь `-Full` 9 мин 9 с (`build\package-play.log`, 2026-11-14). Механизм
загрузчика проверен на копии и подставном exe. Проверка режима в отчёте поймала 2 из 2 намеренных
расхождений на синтетических данных. Что запустить — заметка, раздел 5.

## Как вернуть поведение exe / выключить

Пакет по умолчанию не изменён: forward + MSAA, `build\package-play`. Deferred-пакет — отдельная
папка; удалить её, `build\cook-deferred`, `build\stage-deferred` и `Saved_Deferred`. Дизеринг —
`tools/ue_world_dither_temporal.py --revert`.

## Где код

- Профиль: `Config/Custom/Deferred/DefaultEngine.ini`, `.gitignore`
- Инструменты: `tools/package.ps1`, `tools/renderer_args.ps1`, `tools/record_pso.ps1`,
  `tools/perf_renderer.ps1`, `tools/perf_renderer_report.py`, `tools/perf_routes.ps1`,
  `tools/capture_view.ps1`, `tools/capture_series.ps1`, `tools/capture_scenario_series.ps1`,
  `tools/ue_world_import.py`, `tools/ue_world_dither_temporal.py`
- Хост: `Source/SaUnreal/Private/SaFrameRecorder.cpp`, `Public/SaFrameRecorder.h`,
  `Private/SaBootstrapGameMode.cpp` (`ApplyAntialiasing`)
- Заметка `docs/notes/deferred-vs-forward.ru.md`, `docs/bootstrap.md` («Deferred renderer package»)
