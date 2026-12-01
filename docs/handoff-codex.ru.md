# Передача работы: Claude -> Codex (8 ноября 2026)

Продолжаем порт GTA SA на UE5 в `<main checkout>`.
Прочитай `AGENTS.md`, `docs/roadmap.ru.md` (раздел «Текущее состояние»),
`docs/bootstrap.md` (раздел «World crop probe (P3)») и `THIRD_PARTY_NOTICES.md`.

## Что сделал Claude после твоей сессии

1. Квартал Grove рисовался дефолтным материалом: glTF-инстансы Interchange
   наследуют `M_Default` плагина без usage для ISM/HISM. Импортёр
   (`tools/ue_world_import.py`) переназначает MIC на проектные `M_GtaWorld`
   (opaque) и `M_GtaWorld_Alpha` (translucent для BLEND). Это unlit PC building
   pipeline: `текстура × цвет материала × (lerp(day, night, DNBalance) + Ambient)`
   в sRGB-байтах игры. Night-цвета приходят из `TEXCOORD_1/2` (профиль
   подготовки `static-visible-v2` в `tools/world_glb.py`). IDE-флаг
   `disableBackfaceCulling` даёт two-sided, `mipmaps: false` — текстуру без мипов.
2. CTimeCycle перенесён в `Source/SaGameCore/{Public,Private}/TimeCycle.*`:
   разбор `timecyc.dat` с особенностями оригинала и полный
   `CalcColoursForPoint` (боксы, extra colours, smog, underwater/tunnel,
   яркость меню, fog reduction, vision FX). Плюс `DayNightBalance` и
   `SkyBelowHorizon` (`CClouds::RenderSkyPolys`).
   Тесты: `tests/timecycle_behavior.cpp` и `tests/timecycle_upstream_comparison.cpp`
   с оракулом `tools/prepare_timecycle_oracle.py` (компилирует upstream
   TimeCycle.cpp/ColourSet.cpp с заглушками). 20 000 операций побитово
   совпали; три мутации порта тест поймал. CTest 6/6.
3. GameMode (`Source/SaUnreal/.../SaBootstrapGameMode.*`): `-SaContentRoot=`,
   `-SaClock=HH:MM`, `-SaWeather=N`, `-SaDNBalance=`, `-SaCaptureName=`. Каждый
   кадр пишет в `MPC_GtaWorld` DNBalance, Ambient, SkyTop, SkyBottom,
   BelowHorizon, PostFx1, PostFx2. Камера переводится в координаты GTA по тегу
   `SaGtaOrigin=` на post-process volume.
4. Сцена (`tools/ue_world_scene.py`): небо `M_GtaSky` по полосам
   `RenderSkyPolys`; `M_GtaColourFilter` после тонмаппинга (два прохода
   `CPostEffects::ColourFilter`). Замер на снимках подтвердил байтовое
   пространство: усиление 1.760/1.419 при расчёте 1.766/1.426.
5. Упакованная игра снята в 06:30, 12:00 и 22:00 (EXTRASUNNY_LA):
   `references/grove-{0630,1200,2200}-packaged.png`.
6. Сверка с exe: `python tools/exe_disasm.py <gta_sa.exe> <адрес> [N] [--through-ret]`
   (capstone; float-подсказки для адресов констант). Справочный exe —
   `%SA_GAME_DIR%\gta_sa.exe` (1.0 US, sha256 237dcd1b…).
   Найдено и исправлено:
   - угол солнца `minutes × 0x3B8EFA35` (π/720), fsin/fcos повышенной точности;
   - `DayNightBalance` × 1/60 (0x3C888889);
   - хелперы `ClockMinutesToday`/`ClockHoursToday` в форме exe;
   - оракул timecycle патчит строку солнца upstream так же.
7. CWeather перенесён по дизассемблеру: `Source/SaGameCore/{Public,Private}/Weather.*`.
   Тесты: `tests/weather_behavior.cpp` (ожидания по exe) и
   `tests/weather_upstream_comparison.cpp` с `tools/prepare_weather_oracle.py`.
   Оракул вырезает AddRain, частицы и RenderRainStreaks и сравнивает поля, где
   upstream совпадает с exe. Расхождения upstream с exe перечислены в
   `THIRD_PARTY_NOTICES.md`. Итог CTest 10/10 (с оракулами); мутации ловятся.
   GameMode: погода от региона камеры, порядок кадра часы → погода → timecycle,
   Foggyness идёт в below-horizon grey; `-SaWeather=N` = ForceWeatherNow.
8. CTimer перенесён по exe (`Source/SaGameCore/.../GameTimer.*`,
   `tests/timer_behavior.cpp`). GameMode: `CTimer::Update` по
   `FPlatformTime::Cycles64()`, затем часы, погода, timecycle. Причина:
   подвисание первых кадров UE без ограничения 300 мс уводило секунды часов
   за 59, и погода ложно меняла час (в логе было `2->0` вместо `2->2`).
   Вторая причина — `/fp:fast` у игрового target UE: на `seconds == 60`
   интерполяция выходила на ulp больше следующего кадра. `SaGameCore.Build.cs`
   теперь ставит `FPSemantics = Precise`; держи так для всего ядра.
   Тест `tests/frame_loop_behavior.cpp`.

9. Снимки погоды в 12:00: `references/grove-1200-{smog-la,rainy,foggy-sf}-packaged.png`.
   Лог упакованной игры пишет `Start weather …` и каждую смену погоды.

10. Туман и far clip (`tools/ue_world_import.py`, GameMode): MPC получил
    `FogStart`, `FarClip`, `FogColour`; описание и допущения — в roadmap.
    Изменение материалов требует пересоздать производные ассеты (см. ниже).
    Пути в `-script=` для UnrealEditor-Cmd пиши с прямыми слешами: обратный
    слеш UE разбирает как escape (`\t` в пути к tools становится табуляцией).

11. CRenderer: видимость, LOD и дистанции прорисовки
    (`Source/SaGameCore/*/WorldRenderer.*`, тест `tests/renderer_behavior.cpp`,
    расхождения с gta-reversed — в THIRD_PARTY_NOTICES). Сцена хранит в
    метаданных батча позицию, оси, LOD-ключ, флаги IPL и полное число
    LOD-детей каждой размещённой копии; GameMode строит `sa::WorldRenderer` и пишет
    альфу в per-instance custom data 0.

12. CCullZones из `codex/cullzones` слит в main (`7c58620`) и подключён в
    GameMode: загрузка из IPL, флаги для погоды, `Update` после погоды,
    туннельные атрибуты в `UpdateRenderer`. Для новой задачи создавай ветку
    от свежего main.

## Известные проблемы и что не проверено

- `UnrealEditor-SaUnreal.dll` не пересобран: Build.bat падает на SwarmInterface
  (нет .NET Framework 4.8 SDK; твоя per-user HKCU-регистрация в окружении
  Claude не видна). Python-шаги работают со старой DLL; упаковка собирает
  игровой target с новым кодом. Пересобери редактор у себя; запуск через
  редактор (`-game`) до этого использует старый GameMode.
- Погода считается, но не рисуется: дождь, молнии, ветер, heat haze, water fog.
- x87 single precision принята по коду RenderWare (`_rwD3D9CameraBeginUpdate`
  → `_rwProcessorForceSinglePrecision`); в exe не отслежена. Если
  понадобится, найди вызов в exe и сверь.
- Нет: облака, солнце,
  CShadows, множитель фильтра от освещённости игрока, alpha ref/depth у
  alpha-материалов, surfaceProperties.ambient (= 1), CStreaming, COcclusion,
  ScanWorld по секторам.
- Изменяя импортёр или материалы, удаляй производные `Content/WorldProbe`,
  `Content/SaMaterials`, `references/world-import-cache` и GroveProbe.umap
  (существующие материалы и MPC переиспользуются). Claude переносил старые
  копии в свой scratchpad, не удаляя.
- Запускать упакованную карту из PowerShell: Git Bash портит `/Game/...`.
- Первый коммит sa-unreal: `f5c32e8` на `main` (с разрешения пользователя).
  `Content/` и `references/` в git не входят (производные данные игры).

## Следующие шаги

0. В работе у Claude: `CCollision::ProcessColModels` (`CollisionModels.cpp`) написан
   по структуре gta-reversed с примитивами из exe, но ещё НЕ сверен. Оракул пар
   моделей готов (`tools/collision_models_oracle.py`, строки `pcm` в фикстуре);
   осталось написать разбор `pcm` в C++-тесте и сравнить. Примитивы
   (сфера-бокс/сфера/треугольник) уже совпадают с exe на 20 000 прогонах.
1. Коллизии (Claude): готовы загрузка COL, лучевые CCollision (сверены с exe в
   Unicorn) и FindGroundZ; дальше CWorld::ProcessLineOfSight и сфера/меш для
   персонажа. CPathFind — у Codex (`codex/pathfind`).
2. Стоимость render thread: draw call на кадр (замер — в roadmap, `-SaPerf`).
3. N0: аудит SA-MP 0.3.7-R1 и open.mp. Linux — только в самом конце, после
   всех механик под Windows (решение пользователя).

## Codex: CWaterLevel (ветка codex/waterlevel)

База — `e690136` из main. Ветка cullzones не менялась. Добавлены только
`WaterLevel.h/.cpp`, `waterlevel_behavior.cpp`, `prepare_waterlevel_oracle.py`,
свои записи CMake и документация. Запрещённые файлы и установка не менялись.

- Загрузка текста `water.dat`: координаты int16, параметры волн, fixed-point
  flow; дедупликация по XYZ с сохранением первых параметров; квады/треугольники,
  их порядок и флаги. `ReadWaterLevels` заменяет сцену целиком и откатывается
  при ошибке. Прямые AddWaterLevel* требуют последующего
  `FillQuadsAndTrianglesList()`; проверяйте bool результата.
- Блоки 12×12 по 500 метров: `WaterBlocks()` — исходный массив `0xC21B70`,
  `WaterBlockList()` — список комбинаций `0xC215F8`. Верхние два бита кодируют
  quad/triangle/combo, младшие 14 — индекс, конец комбинации — ноль.
- NoWaves/GetWaterLevel, интерполяция уровня/амплитуд, Z-ограничения,
  океан за пределами сетки, волны по LUT, интерполяция на сетке 2 м, нормали,
  цветовой множитель/блик. Для GetWaterLevelNoWaves передавайте оба wave-pointer
  либо ни одного: оригинал без них пропускает Z-фильтр у квадов, но не у треугольников.
- Чистые `CalculateSubmersion` и `CalculateWaterFog`; UE/Weather-код не менялся.

Адреса exe 1.0 US (SHA-256 `237dcd1b…e059`):

| Назначение | Адреса |
| --- | --- |
| Загрузка внутри WaterLevelInitialise | `0x6EAE80`, записи `0x6EAF80..0x6EB5EF` |
| Вершины / треугольники / квады | `0x6E5A40`, `0x6E7D40`, `0x6E7EF0` |
| Блоки / комбинации | `0x6E7B30`, `0x6E5750` |
| Проверки quad/triangle, NoWaves, GetWaterLevel | `0x6E5BB0`, `0x6E5E90`, `0x6E8580`, `0x6EB690` |
| Волны и интерполяция | `0x6E6EF0`, `0x6E7210`, `0x6E81E0` |
| LUT / нормализация | `0x59AC90`, `0x59C910` |
| Подводность в CCamera::Process | `0x52CC32..0x52CD83` |
| WaterFogFXControl в CWeather::Update | `0x72C2C9..0x72C398` |

Расхождения с gta-reversed `afbc26d7…` перечислены с полными хешами в
`THIRD_PARTY_NOTICES.md`: включённая граница ±3000 и ocean bigWaves=1;
перенос flowY второй вершины в первую у quad-записи; default flags=1 и
настоящая схема scanf; константы и порядок float-операций волн/LUT/нормалей.
Многие query/block/wave функции upstream пока только вызывают exe.
Поэтому оракул выполняет код exe в Unicorn, а не сравнивает с этими заглушками.

Для подключения host переводит камеру/forward в координаты GTA и вызывает:

```cpp
sa::WaterSubmersionInputs in;
in.cameraPosition = cameraPositionGta;
in.cameraForward = cameraForwardGta;
in.previousCameraDepth = previousCameraDepth;
in.waves = {timeInMilliseconds, waterTimeOffset, weather.State().wavyness,
    weather.State().sunGlare};
const auto submersion = water.CalculateSubmersion(in);
previousCameraDepth = submersion.cameraDepth;
cachedUnderWaterness = submersion.underWaterness;
```

Это поздняя фаза камеры. При следующем обновлении погоды/timecycle передать
сохранённое значение в `WeatherInputs::underWaterness` и
`TimeCycleInputs::underwaterness`: в оригинале обе системы вызываются до камеры.
Подводность считается по точке на 0.4 м впереди камеры; когда точка сухая,
старое значение camera depth сохраняется. `ms_nGameClockMinutes` не читается
проверенными запросами высоты/волнами, поэтому лишнего входа минут нет:
фаза зависит от `(timeInMilliseconds - waterTimeOffset)` с uint32 wrap.
WaterFogFXControl — envelope от alpha timecycle и предыдущего состояния.
`CalculateWaterFog(alpha, previous)` повторяет его как чистую функцию;
существующий Weather::Update уже делает этот расчёт, второй раз применять
его к состоянию погоды не нужно. Значение нельзя выводить только из геометрии воды.

Проверено Release x64, MSVC 19.44, `/fp:precise`: CTest **16/16**,
включая прежние тесты. **27/27 компилируемых мутаций пойманы**; исходники
восстановлены. Логи: `build/headless/water-analysis/mutations/`.
Для повторения оракула нужны Python capstone и unicorn (проверено 5.0.7/2.1.4):

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_WATER_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_WATER_DATA=%SA_GAME_DIR%/content/data"
cmake --build build/headless --config Release
ctest --test-dir build/headless -C Release --output-on-failure
```

Без этих необязательных входов ядро и обычный waterlevel_behavior собираются
без exe, данных и Unicorn. С ними — два дополнительных executable-теста.
Проверены оба локальных файла из `content/data` (только чтение):

| Файл | Вершины / квады / треугольники / список | SHA-256 |
| --- | --- | --- |
| water.dat | 1021 / 301 / 6 / 633 | `1562bc86766ce595d7513f3ca3ae3fc4147b574c8c4e703fe6a76678507969bf` |
| water1.dat | 867 / 261 / 6 / 548 | `c43d750c3a9b1d645235f0c987fac3b1f2fa20aafd78449e831f2aea36de5f68` |

Все вершины, полигоны и списки совпали; всего 10 092 запроса, 1000 прямых
расчётов волн/освещения, 360 проб камеры и 1000 шагов fog. NoWaves совпадает
побитово; допуск остальных float — 2e-6 (высота GetWaterLevel с волнами — 2e-5).
Оракул проверяет хеш exe и ревизию/хеши исходников; отказ на неверном exe проверен.
Производные фикстуры и identity JSON лежат в `build/headless/waterlevel_oracle/`
и не коммитятся; оригинальных данных в коммите нет.

Не проверено: запуск полного исходного процесса, его реальный FPU control word,
UE-сборка/визуализация, Linux и производительность. Эмуляция ставит x87 PC=24,
а portable LUT использует float sin вместо FSIN; файловые операции/scanf
оракула заменены, тождество CRT на ошибочных числовых токенах не заявляется.
Парсер безопасно отказывает на malformed/non-finite, неподдерживаемой форме
полигона и переполнении индексов; исходные переполнения массивов не воспроизводятся.
Отрисовка, texture animation, обновление flow, GetWaterDepth/коллизии земли не перенесены.

## Codex: CPathFind (ветка codex/pathfind)

База — `be993f8`, содержит `f4185e6`. Предыдущие ветки не менялись.
Новый код только в `PathFind.h`, `PathFind.cpp`, `PathFindQueries.cpp`,
`PathFindSearch.cpp`; разделение загрузки/запросов/поиска сохраняет размер файлов.
Добавлены `pathfind_behavior.cpp`, `prepare_pathfind_oracle.py`, свои цели CMake.
Существующие файлы ядра, UE/импортёры/коллизии не менялись.

Что перенесено:

- `LoadPathFindData(area, bytes, error)` читает пять little-endian uint32
  счётчиков, узлы 28 байт, navi 14 байт, связи, navi-link addresses, длины
  и intersection flags. В links/lengths/intersections есть 192 резервных
  слота на область; в navi-link addresses их нет. Данные копируются в
  собственные массивы, x86 pointers очереди не используются.
- Координаты узлов /8; ширина /16; у navi направление /100. Удерживаются все
  биты флагов, flood-fill и исходное состояние выключения. Инициализируются
  обе таблицы по 16 dynamic-link IDs значением -1; изменение динамических
  связей не реализовано. После всех загрузок вызывайте `ValidateLoadedGraph`.
- Области 8×8 по 750 м: `area = x + 8*y`, координатные индексы ограничиваются
  0..7. **Все 64 области постоянно загружены.** Оригинал стримит их по позиции
  через UpdateStreaming/LoadSceneForPathNodes; этого слоя здесь нет.
- Ближайший/n-й узел, ближайшая пара, обе версии script placement, ориентация
  машины, проверка водного узла, смежности и intersection bits. Эффективные
  флаги ближайшего запроса: тип vehicle/ped, avoidSwitchedOff, skipMarked,
  boatsOnly. Неиспользуемые аргументы оригинала и 8 interior-областей не выставлены.
- `DoPathSearch`, `ComputeRoute` (8 узлов), `TestCoorsCloseness`; ограничения
  стороны движения, воды, запрещённого узла и бюджета. Это обратный Dijkstra
  по uint8 длинам с 512 корзинами и int16 расстояниями, без эвристики A*.
- Road switches с распространением по соседям, восстановление original,
  кэш до 64 боксов, TidyUp до 54, DontWander и bridge-light flags.

Пример подключения (чтение файлов остаётся у host):

```cpp
sa::PathFind candidate;
for (std::uint16_t area = 0; area < 64; ++area) {
    if (!candidate.LoadPathFindData(area, bytesForArea[area], &error)) {
        return false; // Host сообщает error; рабочий граф остаётся прежним.
    }
}
if (candidate.ValidateLoadedGraph(&error)) {
    paths = std::move(candidate);
}
```

В host передаются координаты GTA в метрах. Nth — zero-based; временная
маркировка `0x200` сохраняется до следующего nth-запроса соответствующего типа.
`PathSearchResult::found` означает достижение исходного узла поиском, но
список может быть обрезан `maxNodes`; при одинаковых узлах он пуст, distance=0.
`maxNodes=0` означает запрос только расстояния. При провале расширения distance
сохраняет `initialDistance`; при отсутствии узлов/разных flood-fill равен 100000.
Не удалены лимиты оригинала: 32766 — недостижимость, visited >=4950 — отказ.
Выключение дороги сохраняет нативные флаги, но сам DoPathSearch их напрямую
не фильтрует: нужны соответствующие фильтры ближайшего запроса/вызывающего AI.

Источник истины — exe 1.0 US SHA-256 `237dcd1b…e059`. Адреса:

| Назначение | Entry / тело |
| --- | --- |
| LoadPathFindData | `0x4529F0 → 0x156F750` |
| Ближайший узел / область / сегменты | `0x44F460`, `0x44F2C0`, `0x44F190`, `0x412850` |
| Nth / пара | `0x44F8C0`, `0x44FEE0` |
| Script placement / orientation | `0x4505E0`, `0x450780`, `0x450320` |
| IsWaterNodeNearby | `0x450DE0` |
| DoPathSearch / ComputeRoute | `0x4515D0`, `0x452760 → 0x156B7D0` |
| TestCoorsCloseness | `0x452000` |
| Road boxes / регион / ped wrapper | `0x452C80`, `0x452820`, `0x452F00` |
| Переключение/eligibility/соседи | `0x452160 → 0x15646A0`, `0x44D3E0 → 0x1561710`, `0x4504F0` |
| TidyUp / DontWander / bridge | `0x44D3B0 → 0x156DE10`, `0x450560`, `0x44D400`, `0x44D960` |
| Смежность / road-cross / traffic light | `0x44D230`, `0x44D790`, `0x44D480` |

Расхождения с gta-reversed `afbc26d7…` (полные SHA-256 — в THIRD_PARTY_NOTICES):

- IsWaterNodeNearby в exe использует XY, sqrt и строгое `< radius`; upstream —
  XYZ squared и `<= radius²` (`0x450E0B..0x450E5B`).
- Two-node script placement использует другую сторону смещения и 3D normalise
  с оставшейся высотой первого узла в Z (`0x4508B4..0x4508EE`). Single-node
  обращается к `links[area][baseLink]`, а upstream ошибочно индексирует
  массив указателей областей через baseLink (`0x45064D..0x450660`).
- При восстановлении дорог сравниваются original-биты соседа, и считается
  степень самого соседа, а не текущего узла (`0x1564758..0x1564781`).
- Dynamic-link metadata сбрасывается для текущей области, а не первых 16
  строк таблицы (`0x156F9F5..0x156FA19`).
- Восстановление маршрута использует baseLink, правильное условие остановки
  и одно увеличение count (`0x4519FD..0x451B19`); draft upstream этого не делает.
  Многие остальные функции upstream — вызовы exe, поэтому сравнение с ними
  не является самостоятельным оракулом.

Сохранены особенности exe: weighted Manhattan + дистанция до links у nearest,
четыре кольца областей, порядок tie-break; направление пары к первому узлу;
проверка пустой очереди/бюджета до успеха; не полностью сдвигаемый road-cache.
TestCoorsCloseness меняет порядок точек и использует слот аргумента типа пути
как distance: при budget failure он может вернуть true. Константы взяты из exe,
в том числе `0x3AAEC33E`, `0x3E99999A`, `0x3E4CCCCD`, `0x42652EE0`.

Проверки: Release x64 MSVC 19.44, `/fp:precise`, весь CTest **19/19**.
Оракул Unicorn 2.1.4/PC=24 проверяет все 64 файла: 68 237 узлов
(30 587 vehicle + 37 650 ped), 31 466 navi и 143 622 основных адреса связей;
сравнивает счётчики/FNV-1a всех декодированных массивов и dynamic metadata.
Затем **1080 операций**: 240 closest, 24 nth, по 124 script/orientation/water/
intersection, 30 pair, 200 path searches, 20 ComputeRoute, 50 closeness,
15 road switches, 2 bridge, TidyUp и DontWander. Адреса, маршруты, расстояния
и состояние совпали точно; для координат/углов допуск 3e-5 из-за float atan2
вместо FPATAN и порядка округления. Лимит 4950 дополнительно сверён с exe
на синтетической цепочке. **34/34 компилируемых мутации пойманы**;
исходники восстановлены, логи — `build/headless/path-analysis/mutations/`.

```powershell
cmake -S . -B build/headless "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_PATHFIND_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_PATHFIND_DATA=%SA_GAME_DIR%/content/paths"
cmake --build build/headless --config Release
ctest --test-dir build/headless -C Release --output-on-failure
```

Предыдущие water/oracle параметры уже сохранены в локальном CMake cache.
Без дополнительных inputs ядро и обычный тест собираются без игровых данных,
exe, capstone и Unicorn: отдельно проверены свежая конфигурация
`build/path-portable`, сборка и pathfind_behavior. Неверный SHA-256 exe
отклонён до эмуляции. Оракул требует Python capstone/unicorn; заменены только
allocation/RwStreamRead и сбалансированная антиэмуляционная пара PUSH SS/POP SS
в `0xCB73F2` (сохранены stack/flags; её временная память сразу перезаписывается).
Полные хеши exe, исходников, всех nodes-файлов, фикстуры и версия эмулятора —
в `build/headless/pathfind_oracle/paths.identity.json`. Эти файлы не коммитятся.

Не проверено: UE-сборка/трафик, полный исходный процесс и его FPU control word,
производительность и Linux. Не перенесены streaming, dynamic interiors/links,
wandering/spawn AI и сохранения оригинала. Загрузка отклоняет повреждённые
счётчики/диапазоны и нестандартный initial distance; invalid addresses безопасны.
Не воспроизводятся исходные повреждения памяти/NULL crashes, ограничен размер
выдачи и обход патологических циклов переключения. На all-resident графе
результаты могут отличаться от оригинала с частично выгруженными областями.

## Codex: SurfaceInfos и HandlingData (ветка codex/surfaces-handling)

База — `365a283` из main. Ветки cullzones/waterlevel/pathfind не менялись.
Добавлены только свои файлы ядра, тесты/оракулы; CMake и документы дополнены
в конце. Существующие файлы SaGameCore, Collision/World/UE и установка не менялись.

SurfaceInfos:

- `LoadSurfaceInfos`, `LoadAdhesiveLimits`, `LoadSurfaceAudioInfos` принимают
  байты `surfinfo.dat`, `surface.dat`, `surfaud.dat`. Все 36 полей основной
  записи и девять аудиобитов: signed tyre/wet bytes, adhesion group,
  skidmark/friction/bullet FX, roughness/flammability и все bit flags.
  Двухбитные колонки усекаются до двух бит, остальные целые флаги — до одного.
  Bullet passthrough соответствует исходному ShootThrough, отдельной колонки нет.
- Все геттеры exe; у `GetWetMultiplier(id, wetRoads)` явный вход погоды.
  179 имён поверхностей, неизвестное имя возвращает DEFAULT (0).
- `MakeCollisionFilters()` возвращает `sa::SurfaceFilters`: два независимых
  `std::bitset<256>` seeThrough/shootThrough. Для вызова включите также
  `Collision.h`; этот файл не менялся. ID 179..255 изначально нулевые.

HandlingDataMgr:

- `LoadHandlingData(bytes,error)` хранит собственные массивы 210 vehicle,
  13 bike (`!`), 24 flying (`$`), 12 boat (`%`), 30 animation groups (`^`).
  Loaded* bitsets показывают фактически встреченные записи. Reload обновляет
  записи, сохраняя остальные, как исходный загрузчик.
- Все колонки машин: mass/reciprocal/turn mass/drag/COM/submerged/buoyancy,
  traction, engine/drive, transmission/gears, brakes/ABS, steering/suspension,
  damage, model/handling flags, seat/money/lights/anim group. Флаги сохраняются
  как raw uint32, включая неизвестные биты; доступны Has*Flag(mask).
- Машины и четыре bike angle-поля конвертируются в обе стороны. У transmission
  6 слотов вместе с reverse: безопасно принимаются 1..5 forward gears.
  Boat/flying поля остаются в исходных единицах: exe не вызывает дополнительный
  конвертер. Анимационные группы: base=88, 18 flags, special flags,
  5 общих и 4×2 чередующихся тайминга; door offsets изначально нулевые.
- FindExactWord — первый prefix match; при промахе возвращает entryCount
  (210 для штатной таблицы). GetHandlingId сравнивает до 14 байт и возвращает
  210 при промахе. Special pointer getters повторяют диапазоны/fallback;
  ошибочные выходы за массив безопасны.

Пример подключения (host читает свои байты):

```cpp
sa::SurfaceInfos candidateSurfaces;
sa::HandlingDataMgr candidateHandling;
if (!candidateSurfaces.LoadAdhesiveLimits(surfaceBytes, &error)
    || !candidateSurfaces.LoadSurfaceInfos(surfinfoBytes, &error)
    || !candidateSurfaces.LoadSurfaceAudioInfos(surfaudBytes, &error)
    || !candidateHandling.LoadHandlingData(handlingBytes, &error)) {
    return false;
}
auto filters = candidateSurfaces.MakeCollisionFilters();
surfaces = std::move(candidateSurfaces);
handling = std::move(candidateHandling);
```

Загруженные vehicle/bike данные уже находятся в игровых единицах. Повторно
вызывать Convert*ToGameUnits для них нельзя. Convert*ToWorldUnits не возвращает
точно исходный файл: потеряны requested speed и loader factor 0.4. Физика движения
не перенесена. Каждый Load* транзакционен; для атомарной смены трёх таблиц
используйте временный SurfaceInfos, как в примере.

Источник истины — exe 1.0 US SHA-256 `237dcd1b…e059`, upstream `afbc26d7…` —
карта имён. Полные хеши и расхождения — в конце THIRD_PARTY_NOTICES.md.

| Назначение | Адреса exe |
| --- | --- |
| Surface name / adhesion loader | `0x55D220`, `0x55D0E0` |
| Surface / audio loaders | `0x55EB90`, `0x55F2B0` |
| Surface getters / парное сцепление | `0x55E5C0..0x55EB30`, `0x55EB50` |
| Handling loader | `0x5BD830..0x5BE47F` |
| FindExactWord / GetHandlingId | `0x6F4F30`, `0x6F4FD0` |
| Vehicle game/world units | `0x6F5080`, `0x6F5010` |
| Bike game/world units | `0x6F5290`, `0x6F5240` |
| Gear ratios | `0x6D0460` |
| Flying / boat pointer ranges | `0x6F52D0`, `0x6F5300` |
| Front/rear wheel drive | `0x6A0480`, `0x6A04B0` |
| Constants init / animation init/copy | `0x854350`, `0x854390`, `0x5B9EB0`, `0x5B9E40` |

Основные расхождения с gta-reversed:

- Surface flags — усечение целого до bitfield, а не bool (`0x55EFF2..0x55F27B`).
- Name lookup при промахе возвращает 210, а не -1/assert; GetHandlingId
  использует ограниченное сравнение (`0x6F4F70..0x6F5001`).
- Загрузчик handling использует strtok/atof/atoi, не sscanf. ABS проверяет
  всё целое до усечения в байт (`0x5BE308..0x5BE315`). Nine-digit model flags
  сохраняют младшие 32 бита; числовой префикс `14s` допустим без сдвига колонок.
- RCBANDIT и USE_MAXSP_LIMIT используют requested speed, а не drag temporary
  (`0x6F5161..0x6F519C`). Drag и gear ratios имеют иной порядок операций;
  у gears сначала округляется reciprocal (`0x6D0483..0x6D04DA`).
- FSUB использует binary64 0.01 (`0x6F50FD`, operand `0x85A308`). Portable
  helper повторяет округление целочисленно: float .01 меняет результат RCBARON.
  Factor 0.4 до первого float-store (`0x5BE2B2`) применяется к десятичным цифрам.
  Acceleration/velocity: `0x39D1B717`/`0x3BB60B6A`, radians: `0x3C8EFA35`.
- Animation flags строятся из ненулевых значений (`0x5BDD31..0x5BE070`).

Оракулы исполняют оригинальные инструкции, включая Hoodlum jmp; защищённые
функции не подменяются. Заменены host file и CRT text services; x87 PC=24.
Surface: 3642 операции — массивы, имена, все геттеры, таблица сцепления,
2000 пар и 200 синтетических перезагрузок. Handling: 1537 операций —
259 транспортных записей и 30 animation groups, 422 name lookup,
200 world-конверсий, 400 прямых game-конверсий, bike в обе стороны,
100 gear initializations и 50 дополнительных загрузок. Float/целые поля
сравниваются побитово, кроме bike sin (допуск 1.2e-7) и world asin/degree (4e-6).

```powershell
cmake -S . -B build/headless "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_SURFACES_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_SURFACES_DATA=%SA_GAME_DIR%/content/data" "-DSA_HANDLING_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_HANDLING_DATA=%SA_GAME_DIR%/content/data"
cmake --build build/headless --config Release
ctest --test-dir build/headless -C Release --output-on-failure
```

Предыдущие water/pathfind oracle inputs уже сохранены в cache. Новые опции
необязательны; без них ядру и обычным тестам не нужны exe, данные и Unicorn.
Fixture/identity JSON — в ignored `build/headless/{surfaces,handling}_oracle`.
Адаптеры проверяют хеш exe и заданные ревизию/хеши upstream, записывают хеши
всех входов и фикстуры. Данные установки только читаются.

Не проверено: UE-сборка/запуск, полный исходный процесс и FPU control word,
Linux, производительность/интеграция в физику, точное поведение CRT на любых
ошибочных или halfway decimal токенах. Не реализованы vehicle physics,
animation playback, tyre FX/audio. Небезопасные индексы/переполнения и malformed
records отклоняются; пустые handling-строки пропускаются, шестая forward gear
не переписывает память. Совпадение на наборе проверок не доказывает идентичность
для любого модифицированного handling.cfg.

Итог проверки: Release x64 MSVC 19.44, `/fp:precise`, **CTest 23/23**,
включая все прежние тесты. **39/39 компилируемых мутаций пойманы**;
исходники восстановлены, логи — `build/headless/surfaces-handling-analysis/mutations/`.
Отдельная свежая конфигурация `build/surfaces-handling-portable` без оракулов/
игровых данных собрала ядро и прошла оба обычных теста (2/2). Проверен отказ
до эмуляции на неверном хеше exe и отказ при несовпадении хеша upstream.

## Claude (agent 4): матрицы объектов как в игре

`Source/SaGameCore/*/Placement.*`: `sa::EntityMatrixFromIpl(qx, qy, qz, qw, flags, position)`
повторяет CFileLoader::LoadObjectInstance (0x538090): статическая матрица из
кватерниона с инвертированной мнимой частью (CMatrix::SetRotate 0x59BBF0, порядок
операций из exe) только при |qx| > 0.05, |qy| > 0.05 или флаге 0x200 с ненулевыми
qx и qy; иначе SetHeading(acos(qw) * (qz < 0 ? 2 : -2)) и SetRotateZOnly (0x59B020:
right = (cos, sin, 0), forward = (-sin, cos, 0)). GameMode должен строить матрицы
для CollisionWorld/WorldRenderer этой функцией из IPL-кватерниона и флагов вместо
осей из метаданных сцены. Не сверено побитово: fcos/fsin/acos CRT заменены на
std::cos/sin/acos в double с округлением до float (оракул не делался).

## Codex: CTheZones и CPedStats/CPedType (ветка codex/zones-pedstats)

База — 8ca0dba из main, содержит merge surfaces/handling bfd9c4c и a473845.
Предыдущие четыре ветки не менялись. Добавлены TheZones.h, TheZones.cpp,
TheZonesQueries.cpp, TheZonesState.cpp, PedStats.h, PedStats.cpp,
PedStatsTypes.cpp, свои тесты/оракулы. CMake и документы дополнены в конце;
существующие файлы ядра, UE и коллизий только читались.

Зоны:

- LoadZonesFromIpl(bytes,error) добавляет zone-секцию из map.zon, info.zon или
  IPL. Сохранены нормализация запятых/контрольных символов, чанки 511 байт,
  section prefixes, comments и ранний выход после первого path-record.
  Прочие секции не загружаются. LoadZone принимает одну уже нормализованную
  запись без запятых, как вход CFileLoader::LoadZone.
- Owned storage: 380 navigation/info и 39 map slots. Init создаёт SAN_AND и
  THEMAP. Штатные файлы дали 379 navigation, 7 map и 378 shared info records.
  Type 0/1 создаёт navigation, 3 — map; type 2 — selector запроса, не запись.
  Метки uppercase, 7 байт плюс NUL; query labels регистрозависимы.
- Endpoints сортируются как float до int16 truncation/wrap. Одинаковые
  infoLabel делят одну mutable запись. FindSmallest использует XY perimeter,
  а не площадь/объём; при равенстве побеждает первый индекс. Вне карты — root.
  Перенесены FindZone, FindZoneByLabel, GetZoneInfo, GetLevelFromPosition,
  PointLiesWithinZone, containment, distance и indexed access.
- ZoneInfo хранит все 17 байт: 10 gang densities, dealer, RGBA, population
  type (5 bits), radar mode (2), no-cops, race mask (4) и остальные raw bits.
  Есть mutable info access, setters population/race/no-cops/dealer/gang по
  метке и SetZoneRadarColours. Конкретные ped groups выбирает CPopCycle/скрипты:
  сами .zon содержат геометрию, а не готовые плотности/модели пешеходов.
- FillZonesWithGangColours получает от host три gang colours и canStartGangWar
  по info-index. Нулевая сумма даёт alpha=0, ненулевая — integer clamp 55..120.
- TheZonesState содержит visited[100], zonesRevealed, currentLevel и timer.
  Update получает playerPosition, uint32 milliseconds, currentArea и offMap.
  Сохранены wrap времени, строгое >5000 и timestamp после вызова. Init не
  сбрасывает static timer state. SetZoneWasVisited меняет только байт;
  счётчик увеличивает SetCurrentZoneAsUnlocked. Discovery grid — не отдельное
  сюжетное ограничение въезда в города. CalcZoneVisitedIndex безопасно
  отклоняет final index вне 0..99, сохраняя native byte narrowing.

Пешеходные данные:

- PedStats::Initialise/LoadPedStats читают pedstats.dat в 43 owned slots:
  file-order ID, name[24], fleeDistance, headingChangeRate, fear/temper/
  lawfulness/sexiness (uint8), attackStrength, defendWeakness, flags (uint16),
  decision maker (signed byte). Shooting-rate column и есть flags; отдельной
  второй колонки флагов нет. Heading rate сохраняет исходные единицы.
- GetPedStatType даёт index/fallback 16; GetPedStatInfo — matching record/null,
  GetPedStatByArrayIndex безопасен. Initialise восстанавливает defaults;
  Load перезаписывает с индекса 0, сохраняя остальные записи и хвост имени
  после нового NUL. Owned names/padding изначально нулевые.
- PedTypes::Initialise/LoadPedData читают ped.dat: 32 строки по пять uint32
  масок Respect, Like, Ignore, Dislike, Hate. Loader знает четыре keyword;
  Ignore доступен через API. Новая category-строка заменяет старую маску.
  Неизвестные цели игнорируются; unsafe source с последующим relationship
  отвергается транзакционно вместо записи за массив.
- FindPedType, GetPedFlag, row/mask getters, raw SetAcquaintances,
  Set/Clear relationship/category и PoliceDontCareAboutCrimesAgainstPedType.
  Аргумент setters — маска, не номер бита. Любое пересечение с установленной
  маской даёт ранний выход; иначе биты очищаются в других четырёх категориях.

Подключение (GTA coordinates; file I/O остаётся у host):

~~~cpp
sa::TheZones zones;
sa::PedStats pedStats;
sa::PedTypes pedTypes;
if (!zones.LoadZonesFromIpl(mapZonBytes, &error)
    || !zones.LoadZonesFromIpl(infoZonBytes, &error)
    || !pedStats.Initialise(pedstatsBytes, &error)
    || !pedTypes.Initialise(pedBytes, &error)) {
    return false;
}
zones.Update({playerPositionGta, gameTimeMilliseconds, currentArea, playerOffMap});
~~~

Каждый Load* транзакционен отдельно. Для замены всего набора используйте
временные объекты. Init после загрузки зон очищает геометрию; mutable info
меняется сразу у всех зон с одинаковым infoLabel.

Адреса exe (SHA-256 237dcd1b…e059, upstream afbc26d7…):

| Назначение | Адреса |
| --- | --- |
| Init / population / discovery reset | 0x572670, 0x5720D0, 0x572110 |
| Visited / unlock / update | 0x572130, 0x572800, 0x572D10 |
| Assign info / create | 0x572180, 0x5728A0 |
| Containment / point / level / smallest / info | 0x572220, 0x572270, 0x572300, 0x572360, 0x572400 |
| Gang colours / distance / FindZone / label / radar | 0x572440, 0x5725B0, 0x572B80, 0x572C40, 0x572CC0 |
| IPL LoadScene / zone dispatch / LoadZone | 0x5B8700, 0x5B894B, 0x5B4AB0 |
| Ped stats init / loader / type / info / index | 0x5BF9D0, 0x5BB890, 0x6088D0, 0x608860, 0x5DE7C0 |
| Ped types init / loader / name / bit | 0x608E40, 0x608B30, 0x608790, 0x608830 |
| Relationships / police | 0x6089B0, 0x6089D0, 0x608E20, 0x6089F0, 0x608A20, 0x608A40 |
| CAcquaintance | 0x608960..0x6089A0, 0x608DA0 |

Расхождения с gta-reversed, подробнее и с хешами в THIRD_PARTY_NOTICES:

- Radar setter сохраняет alpha (0x572CDB..0x572CFD), не задаёт 255; gang alpha
  при sum=0 равен 0 (0x57251A..0x57253D), а не минимуму 55.
- Population reset сохраняет RGBA и upper race bits (0x5720E0..0x572104).
- Update сохраняет timestamp после unlock (0x572D54..0x572D65).
  Visited использует float 0x3ADA740E, byte casts и 10*x-y+9 вместо divide/clamp.
- CreateZone сортирует до int16 (0x5728A0..0x572900), info assignment вызывает
  до увеличения count (0x572B3F..0x572B4A).
- GetPedStatInfo возвращает совпавшую запись (0x6088A9..0x6088BB), upstream —
  первую несовпавшую. GetPedFlag имеет signed guard/masked shift для negative
  ID (0x608834..0x608840), а не size_t guard. FindPedType при промахе даёт 32;
  исходный source в LoadPedData — 32 (0x608B40), не MISSION8.

Оракулы исполняют original/Hoodlum instructions, x87 PC=24, fs:[0] через
mapped zero page. Заменены host allocation/CRT/file services; allocator
страницы нулевые. У native pedstats init name/padding не инициализируются:
для полного файла имена определены, а неиспользуемые байты в оракуле нулевые.
Decision-maker resource loading 0x5BF400 исключён; player position/gang-war
eligibility — входы. LoadScene остановлен в 0x5B8A25 после parsing и до world
linking. Защищённые функции не подменяются.

Побитово совпали 16 761 zone-операция: 3700 spatial queries, 2000 пар
distance/containment, 1664 name queries, 1000 update/unlock, 1000 visited,
15 gang-colour passes и snapshots. Также 2477 ped-операций: все 43 записи,
32 relationship rows, names/flags, 2000 изменений отношений, 30 stats reload
и 50 ped-data reload. Float-допусков нет.

Для оракулов задайте SA_ZONES_EXE и SA_PEDSTATS_EXE путём к reviewed exe,
SA_ZONES_DATA и SA_PEDSTATS_DATA — content/data. SA_GTA_REVERSED_ROOT включает
проверку ревизии/хешей. Затем стандартные команды:

~~~powershell
cmake --build build/headless --config Release
ctest --test-dir build/headless -C Release --output-on-failure
~~~

Опции необязательны; fixtures/manifests лежат в ignored
build/headless/{zones,pedstats}_oracle. Старые oracle inputs сохранены в cache.
Данные установки только читались; игровые/производные фикстуры не коммитятся.

Не проверено: UE, полный процесс/FPU state, Linux, performance, save/load,
GXT, полный CPopCycle/gang wars, decision maker definitions, ped physics/AI.
Не перенесён неиспользуемый FindIndexWithPedStat. Invalid indices, переполнения,
имена stats >23 байт и malformed/non-finite input безопасно отклоняются;
поведение CRT на любом ошибочном токене и случайные allocator bytes не обещаны.

Итог: Release x64 MSVC 19.44, /fp:precise; полный CTest — 28/28,
включая прежние тесты. 41/41 компилируемая мутация поймана, исходники
восстановлены; логи в build/headless/zones-pedstats-analysis/mutations/.
Свежий build/zones-pedstats-portable без oracle inputs собрал ядро и прошёл
оба обычных теста (2/2). Проверены отказ до эмуляции на неверном exe hash и
отказ на неверном upstream source hash. Source/exe/game-data/fixture hashes
лежат в identity.json рядом с локальными oracle fixtures.

## Codex: PopCycle и PopulationGroups (ветка codex/population)

База — `2ff723f`, содержит merge `1a84827` (zones/pedstats, `fd5e38c`).
Предыдущие ветки, существующие файлы SaGameCore, UE, Collision/Placement/Anim,
импортёры и roadmap не менялись. CMake и документы только дополнены в конце.
Установка `gta sa glb` использовалась только для чтения exe и трёх DAT-файлов.

Что перенесено:

- `PopCycle::Load(bytes,error)`: все 480 записей (20 zone types × 2 week
  selectors × 12 двухчасовых периодов), шесть scalar byte-полей и 18 весов
  групп в каждой записи. Порядок файла zone/week/time преобразуется в
  time/week/zone. Всегда выполняется исходная float-нормализация к 100 с
  остатком у последнего максимального веса; сохраняются byte casts.
- `Update(zones,inputs,random)`: исходный выбор working/weekend, текущая
  зона игрока, сохранение зоны на высоте >=950 м, доли и целевая численность
  peds/cars, rain/taxi/frenzy, riot lighting, dealer growth, dodgyness и gang
  area. Входы времени/погоды/режимов явные; dealer growth меняет переданный
  TheZones. Current zone хранится индексами, без фиксированных адресов.
- `PickARandomGroupOfOtherPeds`, `PickGangToCreateMembersOf`, race acceptance,
  `IsPedAppropriateForCurrentZone`, `FindNewPedType`, `ChooseCarModel` и
  `PlayerKilledADealer`. Запросы читают живую ZoneInfo: изменения её флагов
  между Update и query видны сразу. Состояние RNG — `sa::CrtRandom`, который
  host передаёт явно; случайные вызовы и порядок tie-break сохранены.
- `PopulationGroups::LoadPedGroups/LoadCarGroups`: собственные массивы
  57×21 и 34×23, counts и sentinel 2000. Host сначала передаёт `SetModels`
  с именами/ID из IDE и metadata. Неизвестные имена пропускаются, но
  расходуют token budget; пустые ped/car строки трактуются по-разному.
  Частичный reload сохраняет последующие группы. Каждый Load транзакционен.
- Таблица 33×3 abstract group → LA/SF/LV, `IsPedInGroup`, выбор civilian,
  gang и police occupations, compatible stats/sunbather, выбор машины для
  загрузки, gang/police/default cop car, weighted/least-used loaded car.
  У CivilianOccupation исходные 3/5/7 проходов по **всем восьми** слотам
  с reference-count как внешним циклом. Times-used у машин — signed byte.
- Выбор gang car из загруженного пула выполняется даже тогда, когда его
  модель потом отбрасывается: именно так exe расходует rand() перед
  отдельным выбором из 23-слотовой таблицы. Простой флаг доступности группы
  этого не воспроизводит. `CarSelectionInputs::loadedGangCars` принимает
  десять временных spans; host сохраняет их storage до завершения запроса.

Подключение (host сам читает файлы; ошибки Load нужно проверять):

```cpp
sa::PopulationGroups population;
population.SetModels(modelMetadata, &error);
population.LoadPedGroups(pedgrpBytes, &error);
population.LoadCarGroups(cargrpBytes, &error);
sa::PopCycle cycle;
cycle.Load(popcycleBytes, &error);

sa::PopCycleInputs input;
input.playerPosition = playerPositionGta;
input.hour = clockHour;
input.weekday = originalClockWeekday;
input.now = nowMilliseconds;
input.previous = previousMilliseconds;
input.rain = rain;
input.dayNightBalance = dayNightBalance;
input.gangWarsActive = gangWarsActive;
input.riots = riotsActiveHere;
cycle.Update(zones, input, random);
```

В inputs weekday передаётся исходный байт часов: 0/7 — weekend; 1 до 20:00
ещё weekend, 6 с 20:00 уже weekend, 2..5 — working. При значениях 8..255
exe сохраняет предыдущий week selector. Hour должен быть 0..23, rain —
обычная конечная интенсивность погоды. `taxiMission` означает одновременно
mission + in-vehicle + TAXI/CABBIE; frenzy — отдельный bypass дождя.
WorldZone групп — **0=LA, 1=SF, 2=LV**; это не численные значения ZoneLevel.
PoliceCarInputs использует ZoneLevel 0..3 и исходные SA ID специальных
police-моделей. Для остальных групп ID задаются исключительно host-таблицей.
Metadata/loaded slots, references, frequency, vehicle class, carsCanDriveMask
bit 0x1000 (`onFootEligible`), stats/race/anim/type, suppression/block/phase,
wanted flags и фактические population counters host поддерживает сам.
Ключи `PopulationModel::id/name` после загрузки групп менять нельзя.

Источник истины: exe 1.0 US SHA-256 `237dcd1b…e059`, upstream afbc26d7… —
только карта имён/структуры. Полные хеши и подробные расхождения — в новом
разделе THIRD_PARTY_NOTICES.md. Основные адреса:

| Назначение | Адреса |
| --- | --- |
| Popcycle load / update | 0x5BC090 / 0x610BF0 |
| Percentages / dealer growth / dodgyness / gang area | 0x610770 / 0x6104B0 / 0x610560 / 0x6106D0 |
| Rain percentage / group / gang / dealer kill | 0x610310 / 0x610420 / 0x60F8D0 / 0x610490 |
| Appropriateness / membership / acceptance | 0x610150 / 0x610210 / 0x610720 |
| New ped / car category | 0x60FBD0 / 0x424CE0 |
| Ped/car loaders | 0x5BCFE0 / 0x5BD1A0 |
| Civilian / gang / police occupations | 0x612F90 / 0x611550→0x5DE5A0 / 0x610F40 |
| Stats compatible / sunbather | 0x610F50 / 0x611760 |
| Car to load / police / default cop car | 0x421900 / 0x421980 / 0x407C50 |
| Weighted / least-used / gang car | 0x611C50 / 0x611E90 / 0x421A40→0x614490 |
| Gang random sequence | 0x421740→0x15616E0 / 0x421770→0x1565130 |

Важные расхождения с upstream: dealer fraction — **min(0.1,d*0.01)**,
не max; riot max-peds — **max(20,base)**, не min; погодная поправка
возвращает int в EAX. Dealer growth работает на смене минуты, перебирает
used info count и использует нормированный rand(), расходуя его даже при
cap. Dodgyness складывается по одной банде. Appropriateness проверяет
18 весов, а не указатель на массив/33 группы. Civilian перебирает refs,
потом слоты; compatible stats проверяет оба аргумента. Направление gang
sequence — bit 4 второго rand(), не bit 2. Под streets cheat пешеходы
выбираются из восьми банд, машины — из диапазона [0,9). Учтены также
native load/reset, token budget и порядок float-операций.

Проверка: MSVC 19.44 x64 Release, `/fp:precise`. Основной CTest — **32/32**,
включая прежние тесты и два новых executable oracle. Свежая конфигурация
`build/population-portable` без exe/data/oracle inputs — полный **19/19**.
**41/41 различных компилируемых неэквивалентных мутаций пойманы**; исходники
восстановлены. Логи — `build/headless/population-analysis/mutations-final/`
и `mutations-gang-car/` (два car-case повторены после добавления gang draw).
Нейтральная замена fallback 0 на -10 проверена отдельно и исключена из счёта:
она не меняет результат выбора положительного максимума.

Оракул Unicorn исполняет original/Hoodlum gameplay, x87 PC=24, с mapped
null page для fs:[0]. Сравниваемые функции выбора/обновления не переписываются.
Подменены
host file/CRT services, name lookup, zone query (отдельно уже проверена в
TheZones), player/mission/wanted/streaming/script predicates и rand service.
Script-specific attractor eligibility — явный boolean metadata-вход;
сама 0x6110E0 не портирована и в differential test подменена этим входом.

Popcycle: 960 snapshots записей (реальный файл + synthetic negative/wrapped
bytes), 1200 Update, по 1200 ordinary/gang/appropriateness queries,
400 FindNewPedType и 600 car choices. Group oracle: все 57/34 группы и
частичные reload, 1000 civilian, по 500 gang/car-to-load/membership,
2025 пар stats, 600 weighted+least-used и 400 police+default choices.
Все результаты и float-биты совпали без допусков; next rand тоже сравнивается.
Проверены отказы на неверном exe hash и изменённом upstream source hash.

Для повторения добавьте к существующему CMake cache четыре опции:
SA_POPCYCLE_EXE/SA_POPULATION_EXE — reviewed exe,
SA_POPCYCLE_DATA/SA_POPULATION_DATA — content/data.
SA_GTA_REVERSED_ROOT включает проверку pinned revision и 18 source hashes.
Затем `cmake --build build/headless --config Release` и
`ctest --test-dir build/headless -C Release --output-on-failure`.
Для oracle нужны Python capstone и unicorn; без этих опций ядро и обычные
тесты их не требуют. Фикстуры и identity.json с полными hashes находятся
в ignored build/headless/{popcycle,population}_oracle; игровые данные и
производные фикстуры не коммитятся.

Не проверено: UE/Linux runtime, performance, реальный FPU state полного
процесса и campaign/spawning integration. Не перенесены ped/vehicle factory,
streaming requests и обслуживание loaded pools, population counter updates,
PickPedMIToStreamInForCurrentZone, couples, script-attractor parser, special
cheats changing group membership, AI/physics и сохранения. Некорректные
индексы, лишние строки, zero-weight sums/zero-count gang sequences безопасны;
исходные stack overruns, неинициализированная память и malformed CRT parsing
не воспроизводятся. Для полной замены трёх DAT используйте временные объекты:
транзакционность отдельного Load не означает общую транзакцию набора файлов.
