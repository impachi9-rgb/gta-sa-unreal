# ADR 0156: Отложенный рендер вторым пакетом из того же дерева, решение о переходе — по замеру

- **Статус:** заменено ADR 0159 (deferred — единственный рендер; механизм второго пакета удалён)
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

`tools\perf_renderer.ps1 -Configs fwd-msaa4,def-taa,def-tsr -Runs 3 -Prefix renderer3`, 2026-12-02,
main `6745992b`, RTX 5070, 2560×1440, D3D12, вне экрана. Маршруты: `lscentre`, `fastdrive`,
`flight`, `turn`, `crowd`. Отчёт: `build\perf-routes\renderer-report.md`. Проверка режима: каждый
прогон шёл в заявленной конфигурации.

| маршрут | forward MSAA4 mean | deferred TAA | deferred TSR | GPU p50 fwd / TAA / TSR |
|---|---|---|---|---|
| lscentre | 3,20 | 3,45 (+8 %) | 3,45 (+8 %) | 0,73 / 0,69 / 1,06 |
| turn | 2,06 | 2,17 (+5 %) | 2,20 (+7 %) | 0,61 / 0,59 / 0,94 |
| fastdrive | 2,19 | 2,23 (+2 %) | 2,27 (+4 %) | 0,57 / 0,57 / 0,92 |
| flight | 2,03 | 2,15 (+6 %) | 2,18 (+8 %) | 0,65 / 0,66 / 1,02 |
| crowd | 2,26 | 2,35 (+4 %) | 2,48 (+10 %) | 0,70 / 0,66 / 1,02 |

- **GPU.** Deferred + TAA стоит столько же или чуть меньше, чем forward + MSAA4 (−3…−8 %).
  TSR добавляет +0,3…0,4 мс (+45…53 %).
- **Render thread.** У deferred он дороже на 5–8 % (p50 3,03 → 3,24 мс на `lscentre`), и кадр
  упирается в CPU, поэтому кадр медленнее на 2–8 %. Число draw calls то же (−1 %). Значит,
  гипотеза «deferred дешевле на рендер-потоке без полного предпрохода» не подтвердилась.
- **Рывки.** У deferred + TAA на `flight` 11 кадров длиннее 16,7 мс (у forward 0), на `fastdrive`
  3 против 1. В пакете есть кэш PSO только для SM5 (`SaUnreal_PCD3D_SM5.stable.upipelinecache`),
  а D3D12 рисует SM6, так что вероятная причина — компиляция PSO. Нужен прогон
  `tools\record_pso.ps1` для deferred SM6.
- **Пакет и кук.** Deferred-пакет 2,73 ГБ, паки 2,13 ГБ, архивы шейдеров SM6 73 + 12 МБ.
  Первый кук 283 с против 56 с у инкрементального forward.

Итог: deferred + TAA пока медленнее forward на 2–8 % по CPU и дёргается без кэша PSO.
Forward остаётся пакетом по умолчанию. Deferred — второй пакет: на нём можно пробовать RT и Lumen.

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
