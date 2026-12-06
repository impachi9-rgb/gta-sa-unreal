# Записи решений (ADR)

Каждое отклонение от exe, оптимизация, новый инструмент или отвергнутый подход — отдельная запись
по шаблону [`0000-template.ru.md`](0000-template.ru.md): контекст, решение, отвергнутые варианты,
измеренный результат, как вернуть, где код, статус. Числа берутся только из заметок
`docs/notes/*.ru.md`, `docs/status.ru.md`, `docs/bugs.ru.md` и коммитов; где замера нет, так и
написано. Для игрока итог собран в [`docs/changelog.ru.md`](../changelog.ru.md).

Записи 0001–0113 восстановлены 2026-11-25 по истории (2026-11-08…25). Номера идут диапазонами по
группам, новые записи берут следующий свободный номер своей группы:

| Группа | Номера | Следующий свободный |
|---|---|---|
| Архитектура | 0001–0009 | 0007 |
| Отклонения от exe | 0010–0039 | 0036 |
| Оптимизации | 0040–0059 | 0055 (**0053 зарезервирован** за сессией `shipping-lto-pgo`: Shipping-сборка, LTO, PGO) |
| Инструменты | 0060–0079 | 0073 |
| Отклонённые подходы | 0080–0099 | 0096 |
| Совпадает с exe | 0100–0199 | 0114 |

| Отклонённые подходы | 0080–0099 | 0095 |
| Совпадает с exe | 0100–0199 | 0115 |

| Инструменты | 0060–0079 | 0072 |
| Отклонённые подходы | 0080–0099 | 0095 |
| Совпадает с exe | 0100–0199 | 0115 |

## Как устроен порт

```mermaid
flowchart TB
  subgraph User["Установка пользователя (только чтение)"]
    Exe["gta_sa.exe 1.0 US"]
    Content["Конвертированный контент"]
  end
  subgraph Core["SaGameCore — CMake, без Unreal"]
    Step["Шаг 60 Гц: скрипты, педы, машины,<br/>физика, ИИ, стриминг, звук (логика)"]
  end
  subgraph Host["SaUnreal — UE 5.8"]
    In["Ввод каждый кадр"]
    Cam["Камера каждый кадр"]
    Draw["Отрисовка с интерполяцией:<br/>ISM, LOD, HLOD, тени, небо"]
    UI["HUD, меню, радар — реальное время"]
  end
  Exe -- "Unicorn: оракулы бит в бит (ADR 0002)" --> Core
  Content --> Host
  In --> Step --> Draw
  Step --> UI
  Cam --> Draw
```

## Кадр

```mermaid
flowchart LR
  A["Опрос ввода"] --> B["0..8 шагов ядра<br/>по 1/60 с"]
  B --> C["Камера<br/>(часы exe)"]
  C --> D["Хост: позы, тени, трава<br/>на рабочих потоках (ADR 0045)"]
  D --> E["Стример: бюджет создания<br/>1 мс, очередь 256 (ADR 0048)"]
  E --> F["Рендер Unreal: deferred, TSR,<br/>D3D12 SM6, кэш PSO (ADR 0159, 0044)"]
  F --> G["Ограничитель кадров<br/>по выбору (ADR 0024)"]
```

## Архитектура

Как устроен порт: ядро отдельно от Unreal, доказательство оракулами, фиксированный шаг.

| ADR | Решение | Статус | Ключ / как вернуть |
|---|---|---|---|
| [0001](0001-core-host-split.ru.md) | Ядро игры отдельно от Unreal (SaGameCore / SaUnreal) | принято | не применимо |
| [0002](0002-oracles.ru.md) | Оракулы: функции exe в Unicorn против порта, бит в бит | принято | пустой путь `SA_<FEATURE>_EXE` — тест пропускается |
| [0003](0003-fixed-step-interpolation.ru.md) | Фиксированный шаг симуляции и отрисовка с интерполяцией | принято (частота заменена ADR 0004) | — |
| [0004](0004-sim-60hz.ru.md) | Шаг симуляции 60 Гц по умолчанию | принято | `-SaSimHz=30`, `-SaSimRateExe` |
| [0005](0005-camera-every-frame.ru.md) | Камера считается каждый нарисованный кадр, часы камеры — как в exe | принято | `-SaCameraSmoothClock` (отклонение) |
| [0006](0006-exe-source-of-truth.ru.md) | Источник истины — gta_sa.exe; gta-reversed — только карта имён | принято | — |
| [0124](0124-marker-bob-between-frames.ru.md) | Качание 3D-маркеров между кадрами игры (баг 307) | предложено | — |

## Отклонения от exe (у каждого — ключ обратно)

Порт сознательно делает иначе, чем `gta_sa.exe`; поведение exe возвращается ключом.

| ADR | Решение | Статус | Ключ / как вернуть |
|---|---|---|---|
| [0010](0010-silentpatch-default.ru.md) | Исправления SilentPatch — поведение порта по умолчанию | принято | `-SaExeDirectionalLight`, `-SaExeTextPadding`, `-SaExeAntialiasing` |
| [0011](0011-generous-streaming-hd-800.ru.md) | Щедрый стриминг: HD-модели до 800 м, бюджет 768 МБ, предзагрузка вокруг | принято | `-SaStreamExe`, `-SaHdDistance=300` |
| [0012](0012-stream-visible-first.ru.md) | Стриминг читает сначала близкое и видимое | принято | `-SaStreamExeOrder` |
| [0013](0013-lod-fade-per-entity.ru.md) | Плавная смена LOD и HD по каждой сущности | принято | `-SaLodFadeExe` |
| [0014](0014-round-hud.ru.md) | Круглый радар, значки, прицел и снайперский прицел на широком экране | принято | `-SaOvalHud` |
| [0015](0015-sky-no-banding.ru.md) | Небо без полос: half-float постобработка, дизеринг, smoothstep | принято | `-SaNoOutputDither`, `-SaSkyLinear`, `-dpcvars=r.PostProcessing.PropagateAlpha=0` |
| [0016](0016-texture-deband.ru.md) | Сглаживание 8-битных ступеней в текстурах облаков, частиц и теней | принято | `-SaExeTextureSteps` |
| [0017](0017-hd-asset-overrides.ru.md) | HD-текстуры интерфейса из модов пользователя | принято | `-SaNoHd` |
| [0018](0018-lights-smooth-neon.ru.md) | Плавный свет фонарей и неона | принято | `-SaNeonExe`, `-SaLightsStepped` |
| [0019](0019-sun-corona-ztest.ru.md) | Солнце и короны как с SilentPatch (без теста глубины, SunSizeHack) | принято; формула SunSizeHack — ADR 0126 | `-SaCoronaZTestExe`, `-SaSunSizeExe` |
| [0126](0126-sun-size-silentpatch-release.ru.md) | SunSizeHack как в релизе SilentPatch 1.1.33.1: солнце на 0.665 × min(дальность, 1500) (баг 15) | принято | `-SaSunSizeExe` |
| [0020](0020-moon-phases.ru.md) | Фазы Луны и падающая звезда | принято | `-SaMoonNoPhases` |
| [0021](0021-mouse-uniform.ru.md) | Одинаковая чувствительность мыши по горизонтали и вертикали | принято | без `-SaMouseUniform` |
| [0022](0022-camera-follow-rate.ru.md) | Доворот камеры за целью не зависит от FPS | принято | `-SaCameraFollowRateExe` |
| [0023](0023-smooth-aim-strafe.ru.md) | Камера прицеливания не дёргается за педом в стрейфе | принято | без `-SaSmoothAimStrafe` |
| [0024](0024-frame-limiter.ru.md) | Ограничитель кадров и VSync в меню F10 (свой, на таймере) | принято | F10 «Frame limit» / «VSync» = Off (по умолчанию) |
| [0025](0025-far-ped-pose-rate.ru.md) | Реже обновлять позы дальних педов (опция) | принято (опция, выключена) | `-SaPedFarPoseRate=<n>` включает |
| [0026](0026-plants-farther.ru.md) | Трава дальше и без резкой границы | принято | `-SaPlantsExe` |
| [0027](0027-car-fade.ru.md) | Плавное появление машин трафика на любом расстоянии | принято | `-SaCarFadeExe` |
| [0028](0028-cutscene-scene-whole.ru.md) | Сцена катсцены загружается целиком | принято | `-SaCutsceneStreamExe` |
| [0029](0029-user-files-isolation.ru.md) | Свои файлы пользователя: сохранения и настройки оригинала не трогаются | принято | нет (постоянное отклонение) |
| [0030](0030-f10-graphics-menu.ru.md) | Меню графики Unreal по F10 | принято (всё выключено по умолчанию) | всё Off по умолчанию |
| [0031](0031-world-texture-mips.ru.md) | Mip-уровни для однослойных текстур мира; с 2026-12-03 — педов и рантайм-текстур (машины, одежда, оружие, вода, трава) | принято | `-SaWorldMips=source` (инструмент импорта), `-SaRuntimeMips=off` |
| [0032](0032-alpha-to-coverage.ru.md) | Alpha to coverage для моделей «рисовать последними» | заменено ADR 0159 | нет |
| [0033](0033-monster-truck-as-car.ru.md) | MONSTERMASH создаёт монстр-трак как обычную машину | принято | `-SaNoMonsterTruckAsCar` |
| [0117](0117-hlod-held-entity-reach.ru.md) | Сущности в прокси рисуются, пока прокси не непрозрачен (баг 291) | принято | `-SaHlodNoReach` |

| [0034](0034-flying-car-parts.ru.md) | Слетевшие детали машин; двери и капот на такте 30 FPS | предложено | `-SaSimHz=30`, `-SaSimRateExe` |
| [0035](0035-closed-shadow-meshes.ru.md) | Открытые теневые меши закрываются при загрузке (баг 289) | принято | `-SaStencilExeMeshes` |
| [0118](0118-vending-clip-without-can.ru.md) | Автомат: клипы взятия банки без самой банки (баг 305) | принято | — |

## Оптимизации

Числа — из заметок и коммитов; прогоны вне экрана, 2560×1440, RTX 5070 / 7800X3D, если не сказано иное. Разброс между прогонами велик (ADR 0070).

| ADR | Решение | Статус | Ключ / как вернуть |
|---|---|---|---|
| [0040](0040-lean-renderer.ru.md) | Лёгкий рендер: forward + MSAA 4x, без Lumen, VSM, RT, Nanite и размытия | заменено ADR 0159 (forward + MSAA) | F10 (сглаживание) |
| [0041](0041-ism-per-model.ru.md) | Мир — один ISM на модель; пустые компоненты скрыты; альфа — данными экземпляра | принято | `-SaKeepHiddenComponents`, `-SaFadeRenderState` |
| [0042](0042-unreal-world-lods.ru.md) | LOD Unreal на HD-мешах мира, выбор уровня на GPU | принято | `-SaWorldLods=restore` (инструмент) |
| [0043](0043-hlod-proxies.ru.md) | HLOD-прокси с 400 м (урок LOD3 и находка «0,12 мс») | принято | `-SaNoHlod`, `-SaHlodLod=3` |
| [0044](0044-d3d12-pso.ru.md) | D3D12 по умолчанию, кэш PSO и предкомпиляция | принято | `Play-D3D11.cmd`, `-dpcvars=r.PSOPrecaching=0` |
| [0045](0045-host-worker-threads.ru.md) | Работа хоста на рабочих потоках; меши «немедленного режима» | принято | `-SaStencilShadowsSerial`, `-SaPlantsSerial`, `-SaPedPoseSerial`, `-SaImmediateMeshSerial` |
| [0046](0046-streaming-step-spikes.ru.md) | Пики шага стриминга: удаление сущности из своих секторов | принято | нет (поведение не меняется) |
| [0047](0047-incremental-gc.ru.md) | Инкрементальная сборка мусора | принято | убрать `gc.AllowIncrementalReachability` из `DefaultEngine.ini` |
| [0048](0048-host-budgets.ru.md) | Бюджеты хоста: создание компонентов, очередь 256, прокси за кадр | принято | `-SaComponentBudgetMs=`, `-SaComponentQueueMax=0` |
| [0049](0049-preload-render-only.ru.md) | Предзагрузка мира, примитивы без физики, пулы не нужны | принято | `-SaNoPreload` |
| [0050](0050-car-lighting-gpu.ru.md) | Свет машин на GPU, общие меши машин | принято | `-SaCarProceduralMeshes` |
| [0051](0051-plants-immediate-mesh.ru.md) | Трава через меш «немедленного режима» вместо пересоздания | принято | `-SaPlantsProceduralMesh` |
| [0052](0052-ped-shadow-captures.ru.md) | Захваты теней педов в основном рендере | принято | `-SaShadowCaptureSeparate` |
| [0054](0054-pch-plugins.ru.md) | Сборка: общий PCH движка, лишние плагины только для редактора | принято | — |
| [0152](0152-lod-fade-dither-measure.ru.md) | Затухание LOD дизерингом вместо смешивания: по умолчанию смешивание, как в exe; `-SaFadeDither` оставляет альфа-тест смешанным; замер — `tools/fade_dither_bench.ps1` | заменено ADR 0162 (выигрыш ≈ 1 % на forward + MSAA, замер 2026-12-02) | `-SaFadeDither` |

## Инструменты и процесс

Как порт строится, проверяется и сравнивается с оригиналом.

| ADR | Решение | Статус | Ключ / как вернуть |
|---|---|---|---|
| [0060](0060-build-slots.ru.md) | Слоты сборки на ветку и пул папок для пакетов веток | принято | — |
| [0061](0061-package-modes.ru.md) | Пакет только кода по умолчанию, дозапекание, пакеты регионов | принято | `tools\package.ps1 -Full` |
| [0062](0062-scenario-runner.ru.md) | Сценарии вне экрана: виды, параллельный прогон, выбор по изменениям, ночной прогон | принято | `tools\run_scenarios.ps1` без `-Parallel` — последовательно |
| [0063](0063-logic-in-core-tests.ru.md) | Логика проверяется тестами ядра, сценарий — только для движка | принято | — |
| [0064](0064-write-now-verify-once.ru.md) | Проверки пачкой: «пиши сейчас, проверяй один раз» | принято | — |
| [0065](0065-original-frame-capture.ru.md) | Кадры оригинала по сценарию (FrameCapture.asi) | принято | — |
| [0066](0066-exe-mcp.ru.md) | Свой MCP-сервер sa-exe (Ghidra), индекс имён и карта покрытия | принято | — |
| [0067](0067-trace-recorder.ru.md) | Трассы шагов оригинала и порта | принято | — |
| [0068](0068-gpu-lock-cleanup.ru.md) | Замок GPU, уборка слитых веток, слияние списка сценариев | принято | — |
| [0069](0069-coordinator-feature-sessions.ru.md) | Координатор и сессии по функциям в своих worktree | принято | — |
| [0070](0070-perf-measurement-tools.ru.md) | Инструменты замера кадра | принято | — |
| [0071](0071-ped-spawn-probe.ru.md) | Пробник точек появления педов, оракулы номеров и точки педа | принято | — |
| [0072](0072-contributor-quick-path.ru.md) | Два пути участника: быстрый без Unreal (ядро и оракулы с одним `gta_sa.exe`) и полный; ONBOARDING.md, шаблон PR с моделью, AGENTS.md разделён на общие правила и правила владельца | предложено | — |

## Отклонённые подходы

Что пробовали или предлагали и почему не взяли; источник многих — `docs/plan-optimization.ru.md`.

| ADR | Решение | Статус | Ключ / как вернуть |
|---|---|---|---|
| [0080](0080-no-simulation-lod.ru.md) | Симуляция с уровнями детализации, свои частоты систем | отклонено | — |
| [0081](0081-no-parallel-simulation.ru.md) | Параллельная симуляция (граф задач) | отклонено | — |
| [0082](0082-no-world-partition.ru.md) | World Partition и его HLOD | отклонено | — |
| [0083](0083-no-pvs.ru.md) | PVS (заранее посчитанная видимость) | отклонено | — |
| [0084](0084-no-gpu-driven.ru.md) | GPU-driven рендер или свой рендерер мира | отклонено | — |
| [0085](0085-nanite-deferred.ru.md) | Nanite | отклонено | — |
| [0086](0086-no-hism-sector-merge.ru.md) | HISM и слияние мешей по секторам | отклонено | — |
| [0087](0087-no-external-tech.ru.md) | Zero-copy, DirectStorage, импосторы, сторонние библиотеки | отклонено | — |
| [0088](0088-no-custom-pathfinding.ru.md) | Свой поиск пути (CH, HPA*) | отклонено | — |
| [0089](0089-no-parallel-instance-values.ru.md) | Значения экземпляров стримера в ParallelFor | отклонено | — |
| [0090](0090-no-scenario-sequence-default.ru.md) | Последовательности сценариев в одном запуске по умолчанию | отклонено | — |
| [0091](0091-no-port-only-cheats.ru.md) | Свои коды для недостижимых читов | отклонено | — |
| [0092](0092-no-car-alpha-until-seen.ru.md) | Машина, созданная вне экрана, прозрачна до первого появления | отклонено | — |
| [0093](0093-no-camera-prediction.ru.md) | Предсказание камеры по мыши между шагами | отклонено | — |
| [0094](0094-no-depth-copy-stencil.ru.md) | Копия глубины в отдельную цель для стенсильных теней | отклонено | — |
| [0095](0095-sky-sprites-depth.ru.md) | Спрайты неба на глубине сферы неба (баг 300) | отклонено | — |

## Похоже на изменение, но так в exe

Странности, которые порт сохраняет, потому что так делает оригинал.

| ADR | Решение | Статус | Ключ / как вернуть |
|---|---|---|---|
| [0100](0100-cheat-jqntdmh-rancher.ru.md) | Код JQNTDMH даёт Rancher | принято (поведение exe сохранено) | — |
| [0101](0101-unreachable-cheats.ru.md) | Четыре чита нельзя набрать | принято (поведение exe сохранено) | — |
| [0102](0102-train-waits-at-start.ru.md) | Поезд стоит первые 22 с игры | принято (поведение exe сохранено) | — |
| [0103](0103-pickups-full-health.ru.md) | Аптечка не подбирается при полном здоровье | принято (поведение exe сохранено) | — |
| [0104](0104-shadows-as-exe.ru.md) | Тени: здания без теней, деревья — только близко, резкая тень только у CJ | принято (поведение exe сохранено) | — |
| [0105](0105-colours-as-exe.ru.md) | Цвета пальм, дорог и дальних LOD | принято (поведение exe сохранено) | — |
| [0106](0106-camera-transition-high-fps.ru.md) | Переход камеры на высоком FPS длится дольше | принято (поведение exe сохранено) | — |
| [0107](0107-grove-ring-no-traffic.ru.md) | На кольце Гроув-стрит нет трафика | принято (поведение exe сохранено) | — |
| [0108](0108-peds-appear-close.ru.md) | Педы появляются «перед лицом» при повороте камеры | принято (поведение exe сохранено) | — |
| [0109](0109-leave-car-at-speed.ru.md) | Выход из машины на скорости | принято (поведение exe сохранено) | — |
| [0110](0110-controls-quirks.ru.md) | Особенности управления | принято (поведение exe сохранено) | — |
| [0111](0111-vehicle-quirks.ru.md) | Машины: мерцание света, дым только при повреждении, лючок бака | принято (поведение exe сохранено) | — |
| [0112](0112-linear-texture-filter.ru.md) | Текстуры мира с линейной фильтрацией | принято (поведение exe сохранено) | — |
| [0113](0113-misc-exe-quirks.ru.md) | Прочее: радио, деньги после загрузки, тёмные кадры заставки | принято (поведение exe сохранено) | — |
| [0114](0114-entity-fade-hold.ru.md) | Удержание прозрачности сущности после взгляда в сторону (баг 293) | принято | `-SaFadeHold=0` |
| [0115](0115-frame-capture-jetpack-fire.ru.md) | FrameCapture снимает ранец, прицел и огонь | принято | — |
| [0119](0119-payspray-camera-sound.ru.md) | Камера и звуки Pay'n'Spray (баг 294) | принято (совпадает с exe) | — |
| [0121](0121-plates-and-ped-coors.ru.md) | Номера на модель; повторный корень в точке педа | принято (поведение exe сохранено) | — |
| [0120](0120-pickup-scale-light-tag-layer.ru.md) | Размер и свет пикапов, альфа слоя тегов — как в exe (баги 285–287) | предложено | — |
| [0116](0116-shipping-lto-pgo.ru.md) | Shipping-пакет с LTO и PGO для игры (−28…−37 % кадра против Development) | предложено | `build\package-play` (Development), `package.ps1 -Shipping -NoLTO` |
| [0122](0122-vehicle-water-sim-rate.ru.md) | Машина в воде: оракул car_water, доля кадра при sim-rate | принято | — |
| [0125](0125-rw-sqrt-tables-single-precision.ru.md) | Таблицы обратного корня RenderWare строятся при PC=24 (баг 313) | принято (совпадает с exe) | — |
| [0127](0127-story-pilot-drives-to-far-locates.ru.md) | Автопилот сюжета едет к далёкой области под ИИ машины, а не переносится (баг 257) | предложено | — (инструмент) |
| [0128](0128-ped-attractors-without-use-task.ru.md) | Педы у аттракторов без задачи использования аттрактора (баг 290) | предложено | `-SaNoPedAttractors` |

## Расхождения в документах, найденные при восстановлении

- `AGENTS.md` пишет «fixed 30 Hz step»; с 2026-11-16 по умолчанию 60 Гц (ADR 0004).
- `docs/bootstrap.md` и `docs/notes/streaming.ru.md` местами пишут HD 1500 м / ×3; в коде 800 м / ×1,5
  с `dd62da78` (ADR 0011).
- `docs/bugs.ru.md` (баг 156) описывает 8-битный задний буфер и «ключа нет»; сейчас буфер 10 бит
  (`5ffc21c3`), ключи есть (ADR 0015).
- Комментарий в `Config/DefaultEngine.ini` и `docs/notes/frame-hitches.ru.md` говорят, что RHI по
  умолчанию D3D11; с `08142ea1` — D3D12 (ADR 0044).
- `docs/notes/dawn-colours.ru.md` ссылается на «правило AGENTS.md» о SilentPatch; такого правила в
  `AGENTS.md` нет, источник — решение пользователя 2026-11-17 (ADR 0010).
- Число секций HLOD-прокси: 4768 и 35 077 в разных местах `docs/notes/world-hlod.ru.md` (ADR 0043).
- Последовательный прогон сценариев: ~95 мин (`AGENTS.md`), 101 мин (`testing-flow.ru.md`), ночной
  2026-11-24 — 153,9 мин на 136 сценариях (ADR 0062).

| [0036](0036-alpha-coverage-mips.ru.md) | Мипы с сохранением альфа-покрытия у альфа-тестовых текстур мира (баг 310) | предложено | `-SaAlphaCoverageMips=off` |

| [0123](0123-grass-stable-draw-order.ru.md) | Постоянный порядок отрисовки участков травы (баг 312) | принято | `-SaPlantsSortByDistance` |
| [0129](0129-trim-after-first-scene.ru.md) | Разовая очистка памяти (`FMemory::Trim`) после первой сцены вместо первой сборки мусора (баг 280) | предложено | `-SaNoSceneTrim` |
| [0130](0130-component-queue-drain.ru.md) | Затухающий компонент модели вместе с обычным, очередь компонентов разгружается за 0,1 с (баг 280) | предложено | `-SaNoFadingPrecreate -SaComponentDrainMs=0 -SaComponentQueueMax=256` |
| [0131](0131-frame-benchmark-set.ru.md) | Набор маршрутов bench, интервал рендер-потока, ночная проверка p99 (баг 280) | предложено | `nightly_regression.ps1 -NoPerf` |
| [0132](0132-train-camera-behindcar-looks.ru.md) | Камера поезда в `MODE_BEHINDCAR` (3): взгляд назад/вбок как у машины, с кастом; `-SaCameraWallCheck` (баг 12) | предложено | — (совпадает с exe) |
| [0133](0133-weapon-alpha-coverage.ru.md) | Альфа-части оружия в руке: свет педа, маска 20/255 с alpha to coverage (баг 266) | предложено | `-SaWeaponAlphaBlend` |
| [0135](0135-grass-view-cull.ru.md) | Трава только в кадре: `IsSphereVisible` в `CPlantMgr::Render`, поле 15° (баг 195) | предложено | `-SaPlantsNoCull` |
| [0134](0134-exe-tables-at-runtime.ru.md) | Таблицы данных exe (звук, стоковые группы анимаций, экраны меню) читаются из exe игрока при запуске; в репозитории их нет | предложено | — (данные те же, что в exe) |
| [0136](0136-gta-reversed-provenance.ru.md) | Происхождение кода измеряется (`upstream_similarity.py`), адаптированное из gta-reversed переписывается по exe | предложено | — |
| [0137](0137-clock-from-exe.ru.md) | CClock переписан по exe; оракул `clock_exe` вместо сравнения с upstream (знаковое сравнение тика, 32-битный MinutesUntil) | предложено | — (совпадает с exe) |
| [0138](0138-oracles-replace-upstream-adaptations.ru.md) | CullZones, ShoulderBoneRotation, обход DeleteRwObjectsBehindCamera — по exe под оракулами; камера далеко за картой не крутит 2^32 строк | предложено | — (совпадает с exe, кроме камеры за картой) |
| [0139](0139-swim-control-popcycle-provenance.ru.md) | ProcessControlInput пловца под оракулом `swim_control`; PopCycle — карта имён, плашки сняты | предложено | — (совпадает с exe) |
| [0140](0140-attribution-only-where-adapted.ru.md) | Плашка Plugin-SDK только в 22 файлах с адаптированным кодом; подсказка меню под оракулом `menu_helper` | предложено | — |
| [0143](0143-last-exe-tables.ru.md) | Последние таблицы exe: блики, кости IK и команды без обработчика читаются из exe; звуки ударов — код; чит-коды в белом списке аудита | предложено | — (совпадает с exe) |
| [0141](0141-audio-core-from-exe.ru.md) | Аудиоядро (кроме AudioHardware) переписано по exe; новые оракулы weather_audio, sound_manager, gun_audio; радио и двигатель игрока под оракулами | предложено | — (совпадает с exe; стерео из декодера) |
| [0142](0142-timecycle-audiohardware-from-exe.ru.md) | TimeCycle и вычисляющая часть AudioHardware переписаны по exe под оракулами `timecycle_exe` и `audio_hardware`; GetChannelPlayTimes заполняет на одно время меньше, частота канала 16 бит | предложено | — (совпадает с exe) |
| [0144](0144-font-menu-from-exe-last-tables.ru.md) | CFont и места меню по exe под оракулами `font` и меню; ключи читов, страницы статистики, перевод групп пешеходов и облака читаются из exe; детектор таблиц считает значения | предложено | — (совпадает с exe) |
| [0145](0145-setup-content-converter.ru.md) | Шаг 0 разработчика: исходник конвертера Resource System v0.10.2 в `converter/`, `tools/setup_content.ps1` (проверка exe, сборка, конвертация, импорт, пакет); конвертация совпала с нынешним content байт в байт | предложено | — |
| [0146](0146-core-dll-interface-check.ru.md) | Заголовки ядра компилируются в headless-сборке как интерфейс DLL редактора (`sa_core_dll_interface_check`); некопируемые экспортируемые классы с явным перемещением; `build_branch.ps1 -Target` берёт несколько целей | предложено | — |
| [0147](0147-backlog-github-issues.ru.md) | Бэклог для участников в GitHub Issues: `tools/sync_backlog.py` из покрытия порта (части до 15 функций, метки размера, пути и области), `/claim` и снятие захвата через 7 дней, `Model:` в PR, CI headless-ядра, ежедневный Pages со снимком чисел GitHub | предложено | — |
| [0148](0148-setup-content-speed.ru.md) | Шаг 0 быстрее при том же `Content/`: `tools/content_diff.py` сравнивает деревья по ассетам, серия скриптов в одном редакторе, параллельный импорт мира и части LOD по свободной ОЗУ, alpha coverage по тегу `Parent`, профили `core/game/full`; ≈ 160 → ≈ 60 мин (game ≈ 44), `Content/` идентичен | предложено | — (результат совпадает) |
| [0149](0149-story-run-report.ru.md) | Отчёт JUnit о сюжетных проверках без Unreal, сравнение с эталонным прогоном и поддержка штатного пути gta.dat в тестовом пилоте | предложено | — |
| [0150](0150-nightly-run-budget.ru.md) | Ночной прогон держит свой бюджет (`-Hours 10`, `-Deadline` сценариям, ожидания GPU с дедлайном) и всегда оставляет сводку: она переписывается после каждого сценария, `STOPPED` с непрогнанными, журнал фаз, `sa-nightly.lock`, `-DryRun`; предел задачи 12 ч как страховка (был 3 ч и убивал прогон) | предложено | `nightly_regression.ps1 -Hours`, `register_nightly.ps1 -LimitHours` |
| [0151](0151-backlog-paths-protected-draft.ru.md) | Путь задачи бэклога по тому, что нужно оракулу (только exe / контент / хост; оракулы разобраны по CMake и сверены со сборкой только с exe), размер функций-прыжков в защищённую секцию по телу цели, PR участника черновиком до прочтения человеком | предложено | — |
| [0153](0153-render-scale.ru.md) | Масштаб рендера (`r.ScreenPercentage`, Auto — динамическое разрешение), апскейлер (Spatial после MSAA / TSR; Auto ниже 100 % — TSR) и генерация кадров в F10; DLSS/FSR/XeSS только локальным плагином в `Plugins/Vendor` (лицензии не совместимы с GPL), порт лишь ставит их переменные | предложено | F10: 100 %, Auto, Off (по умолчанию) |
| [0154](0154-graphics-settings.ru.md) | Реестр графических настроек: опция объявляется один раз (ini, `-SaGfx=`, экран), «Graphics: Original / Modern» на странице Options, современный экран UMG (F10) | предложено | `-SaGfx=mode:original`, `-SaNoGraphicsEntry` |
| [0155](0155-sun-light.ru.md) | Солнце из timecycle (направление стенсильных теней exe, `m_nShadowStrength`, белый свет) с CSM как опция Modern graphics: lit-копии материалов со сплитом `C·(1−k)` + `C·k`, стенсильные тени и тени педов выключены, пока опция включена; по умолчанию выключено | предложено | без `-SaSunLight`; `-SaSunKeepExeShadows` |
| [0156](0156-deferred-package.ru.md) | Deferred вторым пакетом из того же дерева: профиль `Config/Custom/Deferred` (TAA, SM5 + SM6, без SSAO и DBuffer), `package.ps1 -Renderer Deferred` со своим куком и `Saved`, профиль вшит в загрузчик как `-ini:`, свой кэш PSO, дизеринг затухания по индексу джиттера, замер `perf_renderer.ps1`; собирается по запросу, переход — по замеру | заменено ADR 0159 | нет |
| [0157](0157-occlusion.ru.md) | COcclusion из exe (occl из IPL, обход списков, проекция окклюдеров, `IsEntityOccluded` в четырёх местах `CRenderer`) — по умолчанию, как exe; обход дальнего списка по кадрам 30 FPS; экземпляры мира остаются в ISM (GPU отсекает их по пирамиде), HZB Unreal по экземпляру — опцией до замера; HISM для стримера отвергнут | предложено | `-SaNoOcclusion`; `-SaInstanceOcclusion=0\|1` |
| [0158](0158-model-oracle-address-bindings.ru.md) | Именованные адресные привязки в оракуле моделей, неизменный эталон и аудит после добавления файлов в Git | предложено | SA_MODEL_INDICES_EXE |
| [0159](0159-deferred-only.ru.md) | Deferred — единственный рендер: профиль ADR 0156 в `DefaultEngine.ini` (SM6 на D3D12, без SSAO и DBuffer), forward + MSAA и механизм второго пакета удалены; сглаживание TSR / TAA / SMAA / FXAA / DLAA / Game menu, по умолчанию TSR (`kModernAa`), Original — уровень меню игры (выключен — нет, иначе SMAA); кэш PSO только SM6; ночной замер сравнивает только одинаково отрисованные ночи | предложено | режим Original или `-SaGfx=aa:gamemenu`; forward не вернуть без отката |
| [0160](0160-progress-from-ci.ru.md) | Сайт прогресса пересчитывается и публикуется в CI на каждый push в `main`: границы функций exe закоммичены адресами (`data/exe-functions.txt`, разрешение в аудите только для пар адресов), имена gta-reversed CI читает из клона и не коммитит; история и ночная сводка — из развёрнутого `progress.json`; пост в Discord по секрету; проценты не выше 100 % | предложено | нет (ручная публикация — из истории git) |
| [0161](0161-hitch-stacks.ru.md) | Стеки длинных кадров: поток-сэмплер при `-SaHitchLog` снимает стеки игрового, рендер- и RHI-потоков, пока кадр идёт дольше половины порога; имена из PDB в конце прогона, `-hitchstacks.json`, ранжирование причин `hitch_report.py`, обёртка `hitch_route.ps1`; Unreal Insights отвергнут как основной путь | предложено | `-SaHitchLogNoStacks` |
| [0162](0162-lod-fade-dither-temporal.ru.md) | Затухание LOD дизерингом при временном сглаживании (заменяет 0152): Modern + TSR / TAA / DLAA / апскейлеры — дизеринг (модель остаётся в G-буфере: свет, тени), SMAA / FXAA / без сглаживания и Original — смешивание exe; правило `sa::gfx::ChooseWorldFade` по `r.AntiAliasingMethod`, сразу при смене `aa`; `lodfade` «Original» и «Per object blended» дают `-SaFadeAlpha`; альфа-тест дизерит отсечение (`ue_world_alphatest_dither.py`, метка `SaFadeDithers`); замер CPU- и GPU-bound (200 %) — `fade_dither_bench.ps1` | предложено | `-SaFadeAlpha`, `lodfade`, не временное `aa`; `-SaFadeDither` |
| [0163](0163-world-prelight-audit.ru.md) | Аудит предосвещения мешей мира: данные рендера LOD 0 (Geometry Script) против glb — ночные байты в UV1/UV2 и дневные цвета вершин; UV лайтмапы (`dst_lightmap_index=1`) ночные каналы не перезаписывают; только чтение | предложено | неприменимо |
| [0164](0164-game-thread-draw-cost.ru.md) | Стоимость отрисовки на игровом потоке: диагностика стримера (`LodSwapMeter`, перекрытия LOD, тексты примеров) только по `-SaCaptureBurst=` / `-SaLodSwapMeter`; видимость и обновление наборов экземпляров — один проход по наборам; скиннинг катсцены и тела CJ — в рабочих потоках (`ParallelFor`), те же значения; фазы CSV `SA_CSV_PHASES`. Игровой поток p50: crowd 1.89 → 1.44, fastdrive 2.30 → 1.74, lscentre 2.29 → 1.87 мс; катсцена 1.38 → 0.56 мс | предложено | `-SaCaptureBurst=`, `-SaLodSwapMeter`; скиннинг — откат коммита |
| [0165](0165-render-thread-profile.ru.md) | Профиль рендер-потока `lscentre` (Insights деревом вызовов, `-SaProfileSystems`): ожидание видимости, MID машин, стенсил-тени, ProcMesh; 77 % draw calls — прокси HLOD, не ISM мира; вершины и scissor стенсил-теней считаются в лямбдах RDG вне рендер-потока (кадр p50 −0,09, p99 −0,27 мс); `r.EarlyZPass`, Static ISM, HISM/Nanite отвергнуты; экспорт Insights с `-nullrhi` | предложено | `-SaStencilShadowsSetupOnRenderThread` |
| [0167](0167-d3d12-resources-start-resident.ru.md) | Ресурсы D3D12 создаются резидентными (`D3D12.ResourcesStartResident=1`): менеджер резидентности UE больше не делает кучи резидентными в драйвере при первой отправке (`ExecuteSubset`, 7 из 18 пиков `fastdrive` с солнцем); `fastdrive` + солнце > 16,7 мс 12 → 1, max 29,7 → 17,0; `flight` > 8 мс 22 → 3; `ResidencyManagement=0` отвергнут (устройство удаляется) | предложено | `-ini:Engine:[ConsoleVariables]:D3D12.ResourcesStartResident=0` |
| [0172](0172-hd-radar-mips.ru.md) | Мип-уровни и трилинейный фильтр для HD-меток и плиток радара (баг 308): уменьшенная в 1,7–4 раза HD-текстура мерцала при сдвиге на доли пикселя; центр метки 38 px гуляет 0,21 → 0,024 px, яркость 8,1 → 1,9 %; текстуры игры без изменений | предложено | `-SaHdRadarNoMips` |
| [0173](0173-look-back-cars-whole.ru.md) | Машины целиком при взгляде назад (баг 336): машина, созданная вне кадра (38–45 м, позади), рисуется по правилу exe — ближе ~99 м без проявления (раньше полупрозрачная по деталям); плавное проявление ADR 0027 — только для созданных в кадре; camera cut на мгновенных скачках камеры (взгляд назад/в сторону, `RestoreWithJumpCut`, поворот >30° или сдвиг >20 м за кадр) | предложено | `-SaCarFadeOutOfView`, `-SaNoCameraCut` |
| [0166](0166-game-menu.ru.md) | Новое меню игры вместо фронтенда оригинала: вкладки, мышь (наведение, щелчок, ползунки, колесо, правая кнопка), клавиатура и геймпад; модель, раскладка и попадание мыши в ядре (`sa::menu::GameMenu`), шрифты и спрайты игры; карта, брифы и статистика — страницы exe внутри рамки; действия игры через `FrontendMenu`; экран графики ADR 0154 — вкладка Graphics (UMG удалён); настройки и клавиши в `SaUnrealSettings.ini` с импортом `gta_sa.set`; функции без бэкенда — выключены с пояснением | предложено | `-SaClassicMenu` |
| [0168](0168-shadow-overlap.ru.md) | Наложение теней (баг 248): тень педа не ложится на машины (машины под коробкой тени пишут custom stencil 1, как exe кладёт тени только на здания, 0x70A470/0x70A7E0); опция `shadowstack` «Single» по умолчанию — тень педа внутри стенсил-тени затемняет только сверх неё (маска экрана стенсил-теней для материалов), «Original» — двойное затемнение exe | предложено | `-SaShadowsStack` |
| [0169](0169-grass-cheaper-farther.ru.md) | Трава (баг 195): строится и заливается раз в кадр 30 FPS, как `CPlantMgr::Render` (поле отсечения 25°); `USaImmediateMeshComponent` пишет секции в свои RHI-буферы на месте, данные — на рабочих потоках (`SaImmediateMeshSet` на grass 0,304 / 0,201 → 0,265 / 0,027 мс включ./искл.); «Far» опции `grass` — 150 м (+0,2 мс кадра p50 на grass); инстансинг отвергнут — нужен новый материал | предложено | `-SaPlantsEveryStep`, `-SaImmediateMeshRecreate`, `-SaPlantsFar=100`, `grass` = Original |
| [0170](0170-hud-draw-cost.ru.md) | Цена HUD и радара: 9–12 пачек (draw calls) и ~0,2–0,3 мс рендер-потока за кадр; один проход на все пачки дал ~0,01 мс — не принят; счётчики `HudBatches`, `-SaHudBatchLog`, система `hud` в `-SaProfileSystems`; попутно: 0,4–0,7 мс рендер-потока — размытие теней педов через `DrawMaterialToRenderTarget` | предложено | неприменимо |
| [0171](0171-input-latency.ru.md) | Задержка ввода: ожидание лимитера Unreal уже до разбора сообщений; игровой режим тикает после `APlayerController` (раньше читал мышь и клавиши кадром позже: ввод→отправка p50 8,24 → 5,33 мс без лимита, 100 % движений в своём кадре); замер `-SaInputLatencyLog` (маркеры задержки движка, `tools\measure_frame_latency.ps1`); опция «Low latency» — плагин Reflex из движка (NVAPI MIT); сырая мышь в рабочем потоке движка (`UseWorkerThreadForRawInput`), Slate-цена 8000 Гц 0,06/0,17 мс на кадр | предложено | `-SaInputBeforeController`, `-SaRawInputOnGameThread`, `lowlatency:off` |
| [0176](0176-script-objects.ru.md) | Объекты CREATE_OBJECT (баг 326, дверь примерочной `CJ_BINCO_DOOR`): хэндлы в слотах 350+ после объектов карты, рисуются процедурным мешем со светом объектов как у пикапов; размещение, зона 13, курс, флаги и клипы PLAY_OBJECT_ANIM — по exe | предложено | нельзя |
| [0174](0174-use-reversed-projects.ru.md) | Наработки gta-reversed, re3/reVC и других проектов используются напрямую (решение владельца): код можно адаптировать без записи в `THIRD_PARTY_NOTICES.md`, поведение сверяется с exe оракулом; `third-party` в `public_audit.py` — только по запросу; заменяет запрет ADR 0006/0136 | принято | вернуть прежний текст правил |
| [0177](0177-world-no-prelight.ru.md) | Мир без предосвещения (баг 323: розовые и зелёные журналы, чашка, миска в доме CJ ночью): у glb без `COLOR_0`/`_NIGHT_COLOR` шейдер читал UV лайтмапы как ночной цвет; `tools/ue_world_no_prelight.py` даёт мировым родителям и лит-копиям параметр `SaPrelight` и ставит 0 экземплярам непрелит-материалов — предосвещение 0 плюс окружающий свет, как здание exe (`CEntity::SetupLighting` 0x553DC0); `--audit` ловит пропуск | предложено | `ue_world_no_prelight.py --restore` |
| [0175](0175-hitch-mark-ped-spawn.ru.md) | Баг 335: F9 в игре пишет последние 10 с в `Saved/Hitches` (времена кадров, длинные кадры > 33 мс со стеками сэмплера ADR 0161, работающего с 25 мс кадра, системы, где игрок, лог игры) и json для `hitch_report.py`; маршруты `sfdrive`/`sfdrivecold`; создание пешеходов длинных кадров на маршруте не дало — исправления нет | предложено | `-SaNoHitchMark` |
| [0180](0180-ray-traced-sun-shadows.ru.md) | RTX, этап 1 (`docs/notes/ray-tracing.ru.md`): пакет с `r.RayTracing=1`, но `r.RayTracing.Enable=0` в профиле устройства — без RT-опции BLAS не строятся; значение «Sun RT» опции `light` — RT-тени солнца без каскадов до 300 м, полутень по размеру солнца, только при D3D12 и DXR (иначе каскады ADR 0155); lit-копии дают клипу глубину 0 и в трассировке; баг 338: Custom-HLSL в форме HLSL 2021 (`select`/`and`, `ue_material_hlsl2021.py`), `material_compile_check.ps1` кукает материалы с RT и падает на материале без карты шейдеров | предложено | `light:sun` / `light:off`; `r.RayTracing=False` и полный кук |
| [0183](0183-entity-seek-world-service.ru.md) | Калькуляторы точек подхода: явная корректировка через хост без identity-fallback; побитовый oracle проверяет аргумент и результат | предложено | нужен эквивалент 0x5F5D80 на стороне хоста |
| [0178](0178-vehicle-offset-cache.ru.md) | Кэш дверных смещений: проверка нулевых компонент вместо float-суммы квадратов сохраняет широкий диапазон экспоненты x87 и не даёт ложный miss | предложено | совпадает с EXE, опции отклонения нет |
| [0181](0181-gtasa-pc-matching-first-source.ru.md) | gtasa-pc-matching — побайтовая декомпиляция SA 1.0 PC (GPL-3.0) — первый источник для каждого порта, сильнее gta-reversed; адреса compact оказались адресами 1.0 US (та же раскладка секций): все 23 595 функций сопоставлены, 80,7 % подтверждены байтами и ссылками (`tools/compact_map.py`, `data/compact-to-us.txt`) | принято | — |
| [0194](0194-rain-streak-width.ru.md) | Баг 340: штрихи дождя `CWeather::RenderRainStreaks` (0x72AF70; в exe — линии D3D9 без сглаживания, 1 px, альфа ≤ 66) рисуются поверх готового кадра после апскейлера (слой с тестом глубины сцены, композиция после тонмаппера, до зерна) — TSR их больше не гасит; ширина `высота окна / 480` px (отклонение). Заодно `AddRain` и функции отрисовки погоды идут раз в кадр 30 FPS, а не на каждом шаге 60 Гц | предложено | `-SaRainStreaksExeWidth`, `-SaRainStreaksInScene` |
| [0184](0184-ray-traced-reflections.ru.md) | RTX, этап 2: опция `reflections` (Off / RT) — Lumen HW-отражения без Lumen GI (hit lighting) на lit-копиях солнца, только при `light` Sun/Sun RT (`Value::needsSetting`) и D3D12+DXR; машины — Specular/Roughness из env-map и блика exe вместо своего env-map, мокрые дороги (по имени текстуры) от `CWeather::WetRoads`; стёкла машин и вода не перенесены; `r.RayTracing.Enable` общий (`SaRayTracing`) | предложено | `reflections:off` |
| [0182](0182-interior-alpha-dither.ru.md) | Баг 324: в интерьере (`currArea != 0`) draw-last альфа рисуется `M_GtaWorld_AlphaDither` (`tools/ue_world_interior_alpha.py`: альфа против временного шума, с глубиной) вместо порога 100/255 — exe там смешивает с порогом 0 (`CVisibilityPlugins::RenderEntity` 0x732B40); нарисованные тени пола в доме CJ были чёрными | предложено | `-SaInteriorAlphaTest` |
| [0179](0179-soft-stencil-shadows.ru.md) | Баг 322: тени CJ и байка — две системы и в exe (real-time тень только клумпа педа, байк — стенсильный объём); опция `softshadows` (Modern — мягкие края стенсил-теней: материал постобработки по маске ADR 0168 и «досягаемости» граней объёма вдоль света, полутень 0,02 м + 0,03 на метр, без перетекания через разрывы глубины), `shadowtone` Even — пик тени CJ затемняет как стенсил-тень (в exe в ~2,6 раза темнее) | предложено | `-SaStencilShadowsHard`, `-SaPedShadowExeDarkness` |
| [0185](0185-ped-group-membership-services.ru.md) | Состав группы на существующих слотах PedGroups с обязательными сервисами педа и oracle порядка вызовов | предложено | `SA_PED_GROUP_MEMBERSHIP_EXE` |
| [0186](0186-ped-types-exe-only-oracle.ru.md) | Проверка PedTypes одним EXE: синтетические строки и настоящий LoadLine, без converted content | предложено | `SA_PED_TYPES_EXE` |
| [0189](0189-road-textures-by-car-paths.ru.md) | Баг 341: дорожные текстуры мокрого асфальта (ADR 0184) — не по имени (асфальт ЛС `snpedtest1` не проходил), а замером `tools/road_textures.py`: площадь на проезжей части путей машин (`nodes*.dat`, полосы × 5,4 м) над мощёной коллизией, 77 имён в `RoadTextures.inc`; лучи Lumen до сферы неба 2 км (`r.Lumen.TraceDistanceScale`), а не 200 м | предложено | `reflections:off` |
| [0191](0191-ped-list-native-count-quirks.ru.md) | CPedList: раздельные count/слоты, shrinking bound, alias и переполнение назначения по EXE; обязательные ped/world services | предложено | `SA_PED_LIST_EXE` |
| [0192](0192-accident-manager-rounding.ru.md) | Реестр пострадавших: x87 compare-before-store, явные allocator/reference services; ResetPanel и доказанные PC bridge no-op | предложено | `SA_ACCIDENTS_EXE` |
| [0193](0193-tag-atomic-position-views.ru.md) | TagManager: явные atomic/pipeline views, живая ссылка позиции, cached percentage и reverse lookup по EXE | предложено | `SA_TAG_OPERATIONS_EXE` |
| [0190](0190-sf-drive-hitches.ru.md) | Баги 335/280: банки звука читаются на рабочем потоке, как CdStream (`AudioFileSystem::ReadAsync`); без стриминга текстур в игре (`r.TextureStreaming=0`, +0,6–1,4 ГБ видеопамяти); скан glb ломаемых моделей и текстуры эффектов — с загрузки, не в кадре; sfdrive: кадров > 16,7 мс 21 → 0, макс. 35 → 13 мс | предложено | `-SaAudioSyncReads`, `-dpcvars=r.TextureStreaming=1`, `-SaFxLazyTextures` |
| [0195](0195-frame-cost-ped-blur-stencil-passes.ru.md) | Баг 254: размытие real-time тени педа — проходы exe (RasterResample, 4× RasterBlur, градиент DrawBlurryRaster2) простыми шейдерами движка на render thread вместо `DrawMaterialToRenderTarget` (−0,26…0,45 мс render thread); маска и reach стенсил-теней прямо в цели материала без копий, reach только где стенсиль считает объём (GPU `SaStencilShadows` 0,18–0,30 → 0,045 мс); при 1440p кадр упирается в GPU, p50 −0,13…0,28 мс; TSR 2,5 мс — отдельное предложение | предложено | `-SaPedShadowMaterialBlur`, `-SaStencilShadowScreensCopied`, `-SaStencilReachEverywhere` |
| [0196](0196-ray-traced-gi-ao.ru.md) | Этап 3a RT: опции `gi` (Lumen HW GI) и `ao` (RTAO на весь цвет без GI, short-range AO Lumen с GI), только с солнцем; против двойного света предосвещения под GI доля lit-копий 0,42 и прямое солнце × 0,97 (замер `tools/gi_balance.py`: Грув 12:00 lit +0,2 %, тень +1,5 %; 23:00 −1,2/−2,0 %); материалы не меняются; цена lscentre 1440p: GPU 4,23 → 7,19 (gi) / 8,42 (gi+ao) мс | предложено | `gi:off`, `ao:off` |
| [0197](0197-rt-glass-water-local-shadows.ru.md) | RT этап 3b: стекло машин и вода отражают через front-layer translucency Lumen (lit-копии `M_GtaCarVertex_Alpha_Lit`, `M_GtaWater_Lit`, `tools/ue_rt_translucent_materials.py`); опция `localshadows`: CPointLights шага — до 8 источников Unreal в 60 м с RT-тенями, фары сдвинуты на 3 м из центра машины | предложено | `reflections:off`, `-SaReflectionsNoGlass/-NoWater`, `localshadows:off` |
| [0198](0198-rt-glass-fresnel.ru.md) | RT-стекло машин: F0 стекла 0,04 и Френель `EnvBRDFApprox` вместо силы env-map exe; новая копия `M_GtaCarVertex_Alpha_Fresnel_Lit` смешивается с премультипликацией (`BLEND_AlphaComposite`), отражение не умножается на непрозрачность: пиксель = F·отражение + (1−F)·смешивание exe | предложено | `-SaReflectionsGlassExe`, `-SaReflectionsNoGlass` |
| [0199](0199-rt-night-lights-rtao-samples.ru.md) | RT ночью: сила `localshadows` = π·0,385/(share·ambient игрока), измерена `tools/local_light_calibration.ps1` против повершинного света exe (×1 давал 0,18); нарисованные огни выходят из повершинного списка (без двойного света); RTAO 4 луча (зерно +0,53 → −0,21, +1,06 мс); ночная цена: Грув +1,26…1,78 мс за фонарь; прогоны кадров со своими user files | предложено | `-SaLocalShadowsUnitScale`, `-SaLocalShadowsKeepVertexLights`, `ao:off` |
| [0200](0200-rt-glass-linear-light.ru.md) | RT-стекло машин: отражение складывается в линейном свете — копия `M_GtaCarVertex_Alpha_Linear_Lit` сама берёт front-layer отражение Lumen и то, что сзади (SceneColor), и пишет encode(F·decode(R) + (1−F)·decode(lerp(B, C, A))) (sRGB; тонировка exe в байтах); отражение движка там выключено; замер `tools/glass_reflection.ps1/.py` | предложено | `-SaReflectionsGlassDisplay`, `-SaReflectionsGlassExe` |
| [0203](0203-wire-aa.ru.md) | Провода по Персону в пространстве текстуры: `M_GtaWorld_Wire` (копия `M_GtaWorld_Alpha`) усредняет протестированный тексель exe по следу пикселя (2–8 отсчётов на сторону), провод непрерывен шириной в пиксель с непрозрачностью по истинной ширине, ядро ≥ 100/255 пишет глубину и скорость; текстуры проводов находит `tools/wire_textures.py` по данным (56 текстур, 335 инстансов) | предложено | `wireaa` Original / `-SaWireAAExe`; контент `ue_world_wire_aa.py -SaWireAA=off` |
| [0201](0201-content-migration-whole-registry.ru.md) | Баг 344: `ue_world_blend_modes.py` обходит весь `WorldRegistry.txt` (флаги IDE из glb), а не grove-манифест, — исправление 183 не доходило до полного импорта; стример пишет `Opaque-list alpha:` для модели непрозрачных списков на translucent-родителе, сценарии 183/344 это запрещают | предложено | — |
| [0202](0202-ik-look-at-services.ru.md) | CTaskSimpleIKLookAt: handles целей, стабильные зарегистрированные ссылки, явные сервисы IK manager и oracle с порядком вызовов; базовый scheduler и скелетный host остаются отдельно | предложено | реализация IkLookAtServices / отключение модуля CMake |
| [0204](0204-projectile-registry-services.ru.md) | Таблица 32 снарядов: ThrownState и обязательные lifecycle services, порядок FX/world удаления по EXE | предложено | SA_PROJECTILE_REGISTRY_EXE |
| [0205](0205-colour-octree-context.ru.md) | COctTree: отдельный контекст, индексы и PoolSlots; сбой вставки и разрушающий FillPalette по EXE, PC24 | предложено | `SA_COLOUR_OCTREE_EXE` |
| [0206](0206-scripted-task-record-services.ru.md) | ScriptedTaskRecord: явные reference/task services, 128 записей, native callback order и primary-slot priority | предложено | `SA_SCRIPTED_TASK_RECORDS_EXE` |
| [0207](0207-bone-node-indexed-links.ru.md) | BoneNode: существующий IK node с индексами intrusive-списков, частичный Construct, no-op Destroy, явные native skip-флаги clamps | предложено | `SA_IK_BONE_LIFECYCLE_EXE` |
| [0208](0208-smooth-fade-host-services.ru.md) | SmoothFadeThread: 64 запроса, native logarithmic curve, unsigned retarget и reference/counter order; обязательные COM/kernel/clock services | предложено | `SA_AUDIO_SMOOTH_FADES_EXE` |
| [0209](0209-aa-menu-tsr-history.ru.md) | Сглаживание: modern-меню DLAA / TSR / TAA / SMAA / Off (FXAA убран, «Game menu» только у Original; старые ini — SMAA / умолчание с предупреждением), умолчание DLAA при плагине DLSS и RTX, иначе TSR (`ChooseModernAa`); история TSR 100 % (GPU −0,84 мс lscentre, −0,75 мс fastdrive, провода держатся), без цен у значений | предложено | `-SaTsrHistory200`, `-SaGfx=aa:gamemenu` |
| [0210](0210-memory-manager-explicit-metadata.ru.md) | MemoryMgr: allocator backend, aligned data/backing отдельно, typed block metadata, native tracking/ID stack и 16-byte charge | предложено | `SA_MEMORY_MANAGER_EXE` |
| [0211](0211-core-host-usage-report.ru.md) | Отчёт `tools/core_host_usage.py`: что из ядра называет хост, что только в тестах; подключены членство групп (0x5FC800, 0x087F), аварии (ReportAccident из CTaskSimpleDead), передача простой машины (0x6D0530) | предложено | `-SaNoPedGroupMembership`, `-SaNoAccidents`, `-SaNoSimpleCarGear` |
| [0212](0212-quick-path-lean.ru.md) | Quick path без лишней обвязки: 3–5 поломок по реальным рискам, заметка вместо дублей, ADR `new-<slug>` с номером при merge, merge main только по делу, потребитель в хосте — условие выбора задачи и раздел PR | принято | откатить правки ONBOARDING/AGENTS/backlog/шаблона PR |
| [0213](0213-quick-path-tooling.ru.md) | инструменты quick path — номера ADR при merge, саморегистрация cmake-модулей, каркас oracle, потребитель в бэклоге | предложено | `include(cmake/Features.cmake)`, `CMakeLists.txt`, `python tools/merge_adr_index.py --no-number` |
| [0214](0214-upsidedown-cars-ik-look-at.ru.md) | Перевёрнутые машины скриптов (0x018F/0x0190/0x0191, UpdateTimers 0x4655E0) и IK взгляда (планировщик 0x633C80, LookAt 0x618970, SetUpIK 0x66A850, BoneNodeManager) в игре; пустой пул узлов — отказ вместо падения | предложено | `-SaNoUpsideDownCarCheck`, `-SaNoIkLookAt` |
| [0215](0215-traffic-mips-off-game-thread.ru.md) | mip-цепочки машин трафика на потоке чтения; F9 показывает, куда ушло время кадра | предложено | `SaDecodeVehicleTextures(*Read)`, `bMips`, `RequestTrafficCarModel`, `-SaNoHitchMark` |
| [0216](0216-recording-lifecycle-boundaries.ru.md) | VehicleRecording: lifecycle, XY-перемотка, обязательные collision/renderer boundaries с порядком EXE | предложено | Реализация callback/renderer хостом |
| [0217](0217-stuck-car-world-services.ru.md) | StuckCarCheck: 16 записей, native таймер/порог, обязательные world/path/camera services и EXE-only oracle | предложено | `SA_STUCK_CAR_EXE` |
| [0218](0218-ci-dependencies-and-metadata-listener.ru.md) | Core устанавливает NumPy, Pages на форках требует opt-in, Backlog — metadata-only workflow_run и ручное восстановление | предложено | ENABLE_PROGRESS_PAGES / workflow_dispatch |
| [0219](0219-debug-run-exit-crash.ru.md) | код выхода 777003 — future скана glb отпускается до выхода движка; `tools/debug_run.py` | принято | `SaStartBreakModelScan` |
| [0220](0220-matrix-primitives-state.ru.md) | ADR: Portable state и сервис освобождения для CMatrix | предложено | `SA_MATRIX_PRIMITIVES_EXE`, `sa::Matrix` |
| [0221](0221-sit-sequence-animation-lease.ru.md) | ADR: освобождение ссылки на animation block сидячей последовательности | предложено | — |
| [0222](0222-loading-warmup.ru.md) | загрузочный экран ждёт прогрева (предзагрузка мира, PSO) | принято | `-SaNoLoadingWarmup`, `-SaLoadingWarmupMax=0` |
| [0223](0223-weapon-tick-rate.ru.md) | шаг игрока с оружием подшагами 500 Гц, ходьба с прицелом на 100 Гц (как SA-MP) | предложено | `-SaWeaponTickExe`, `-SaWeaponTickHz=<n>`, `-SaAimMoveHz=<n>`, `-SaAimMoveSamp=0` |
| [0224](0224-lod-chain.ru.md) | цепочка LOD из HD-моделей вместо LOD-моделей SA | предложено (прототип на районе Грув-стрит – Гантон – Айдлвуд) | `-SaOriginalLods`, `-SaSlodDistance1/2=`, `-SaSlodBand1/2=`, `tools/ue_world_slod.py -SaWorldSlod=restore` |
| [0225](0225-drop-sa-lods.ru.md) | LOD-модели SA не конвертируются | предложено | `tools/setup_content.ps1 -KeepSaLods`, `-SaOriginalLods` |
| [0226](0226-slod-landmarks.ru.md) | башни в SLOD — своей геометрией, не в оболочке | предложено | `-SaOriginalLods`, `-SaSlodLandmarkHeight=0` |
| [0227](0227-pr-publication-readiness.ru.md) | ADR: Публикация PR означает готовность автора к слиянию | принято | Это правило разработки, не поведение игры. |
| [0228](0228-sun-level-normals.ru.md) | солнце освещает геометрию мира без нормалей как горизонтальную | предложено | `tools\run_content_scripts.ps1 "ue_world_no_normals.py --restore"` |
| [0229](0229-sun-dont-cast-shadows-on.ru.md) | модели с флагом IDE 0x80 не берут солнце | предложено | `-SaSunShadowsOnAll` |
