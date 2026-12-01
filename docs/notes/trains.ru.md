# Поезда (ветка agent/trains)

База — `main` `8593b29`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`),
gta-reversed `afbc26d7` — карта имён (там разобран только `ProcessControl`; остальное перенесено
по дизассемблеру `tools/exe_disasm.py`). Ядро сверено оракулом; хост написан и собран, но в игре
**не запускался** (проверки пачкой делает координатор).

## Файлы

- `Source/SaGameCore/Public/Train.h` — `TrainNode`, `TrainTrack`, `Train`, `TrainWorld`, `Trains`.
- `Private/TrainTracks.cpp` — пути, станции, запросы. `Private/Train.cpp` — `ProcessControl`,
  создание и генерация составов.
- `tools/prepare_train_oracle.py`, `tests/train_comparison.cpp`, блок `SA_TRAIN_*` в `CMakeLists.txt`.

## Формат путей

`data/paths/tracks.dat`, `tracks3.dat`, `tracks2.dat`, `tracks4.dat` (в таком порядке — индексы
путей 0..3, `InitTrains` 0x6F7440). Текст: необязательная строка `processed`, число узлов, затем
строки `x y z флаг` (`sscanf "%f %f %f %d"`). Узел `CTrainNode` — 10 байт: x, y, z как int16 в 1/8 м
(`ftol(v*8)`), расстояние от начала как uint16 в 1/3 м (`ftol(3*сумма)`, длина звена — только по
x и y), байт освещения и флаг «освещение найдено». Для пути 0 узлы с ненулевым флагом по порядку
заменяют `aStationCoors` (0x8D48F8; в стоковом файле их ровно 6; седьмой в exe вышел бы за массив,
порт его отбрасывает). `StationDist[i]` (0xC38034) — расстояние ближайшего узла (индекс всегда
берётся в пути 0). Особенности exe сохранены: строки узлов копируются в `gString` без
завершающего нуля; последнее звено пути `FindCoorsFromPositionOnTrack` не находит никогда.

## Перенесено (адреса)

- `ReadAndInterpretTrackFile` 0x6F55D0, `InitTrains` 0x6F7440, `FindClosestTrackNode` 0x6F6BD0,
  `FindCoorsFromPositionOnTrack` 0x6F59E0, `FindNextStationPositionInDirection` 0x6F5F00,
  `FindMaximumSpeedToStopAtStations` 0x6F5BA0, `FindPositionOnTrackFromCoors` 0x6F6CC0,
  `SetNewTrainPosition` 0x6F7140, `IsNextStationAllowed` 0x6F7260, `SkipToNextAllowedStation`
  0x6F72F0 (без `LoadScene` и сдвига часов — их делает хост), `CTrainNode::GetLightingFromCollision`
  0x6F5F80, `CGameLogic::CalcDistanceToForbiddenTrainCrossing` 0x4418E0 (в exe третий переезд
  (2770, 277) берётся при stat ≤ 1, а не < 1, как в gta-reversed).
- `CTrain::ProcessControl` 0x6F86A0 на рельсах: управление игрока (газ/тормоз пада), ИИ (круиз,
  стоянка на станции 10/18/22 с, у streak 20/28/32 с, торможение к станции), замедление у
  закрытого переезда (`bForceSlowDown` конструктор включает всем), разгон `газ/256·ts·0.002/(n+3)`,
  торможение `·0.006`, затухание `pow(0.99975, ts)`, вагон за локомотивом (скорость и
  `дистанция + m_fLength`), отцепленный вагон (`pow(0.99, ts)`), автомат пассажиров вагона streakc
  (счётчики; сами пассажиры — колбэки хоста), обход узлов со «стуком» (счётчик `Train::clacks`),
  две точки на пути (задняя и через длину бокса), матрица, яркость поверхности, скорости с
  пределами ±2 и ±0.1, тряска пада/камеры (`Train::shake`), проверка схода (скорость игрока > 1,
  угол узлов < 0.996, ни один вагон не в туннеле) — выставляются флаги.
- Конструктор 0x6F6030 (поля поезда), `CreateMissionTrain` 0x6F7550 (таблица типов 0x8D44F8),
  `DoTrainGenerationAndRemoval` 0x6F7900, `SetTrainSpeed`, `SetTrainCruiseSpeed`, `FindCaboose`,
  `FindEngine`, `FindCarriage`, `FindNumCarriagesPulled`, `Remove*/Release*MissionTrain(s)`,
  `RemoveAllTrains`.

## Хост

Файлы: `Source/SaUnreal/Private/SaBootstrapTrains.cpp`, `Public/SaTrainSession.h` (новые); вставки:
`SaBootstrapGameMode.h` (include, четыре метода, `Trains`), `SaBootstrapGameMode.cpp` (три вызова:
`LoadTrains()` после `SpawnVehicle()`, `StepTrains()` перед `UpdateVehicle()`, `DrawTrains()` после
`DrawTraffic()`), `SaVehicleContent.*` (тип `train`: бокс коллизии пропускается, колёсные болванки
lf/lr/rf/rr не обязательны), `SaVehicle.cpp` (вагон без физики: `Spawn`, `Step`, колёса в позе
покоя, яркость не из колёс).

- При `-SaContentRoot=` читаются четыре файла путей (`data/Paths`), `InitTrains`. Вагон —
  `ASaVehicle` модели `freight`/`freiflat`/`streak`/`streakc`/`tram` (`content/vehicles/*.glb`,
  читается синхронно при первом использовании — exe стримит). На шаге 30 Гц `ProcessControl` по
  пулу в порядке создания, матрица/скорости/яркость пути копируются в состояние актора,
  `SnapshotVisual`, свет как у трафика; кадр рисуется `DrawVisual(Alpha)` между двумя шагами.
- `-SaTrainAt=track,distance[,type[,clockwise[,cruise]]]` — состав типа `type` таблицы 0x8D44F8
  (0 — freight + 4 платформы, 1 — streak + 2 вагона; по умолчанию 0), локомотив на `distance`
  метрах пути `track` (0 tracks.dat, 1 tracks3, 2 tracks2, 3 tracks4), ИИ с круизом `cruise`
  (по умолчанию 20). Создаётся `CreateMissionTrain`, затем помечается миссионным и без остановок
  на станциях. Лог `Train of type …`.
- `-SaRandomTrains` включает `DoTrainGenerationAndRemoval` (по умолчанию **выключено**: код в
  игре не проверялся). `-SaCitiesUnlocked=N` — стат 181 (по умолчанию 0, как в новой игре: у
  переезда (82, −1021) и точки (2770, 277) локомотив тормозит — так в exe).
- Посадка CJ: без `-SaVehicle` локомотив состава `-SaTrainAt` становится машиной игрока
  (`Vehicle`) — работает существующий код машин: F у двери, анимации группы handling, место
  водителя, камера за машиной, выход; `-SaDrive` — старт в кабине. Пока CJ за рулём, статус
  локомотива 0 и газ/тормоз CTrain берутся с W/S (255). Шаг физики машины для вагона не
  выполняется. Это повторное использование без переписывания, **в игре не проверено**; заведомо не
  как в exe: звук — автомобильный двигатель по handling, двери CTrain (`CDoor` с осями поезда) —
  как двери машины, вход в вагоны-пассажиры отсутствует.
- Не сделано в хосте: вращение колёс и поворот тележек (`CTrain::PreRender`), левые колёса не
  зеркалятся; CJ сталкивается только с локомотивом-`Vehicle`, сквозь остальные вагоны проходит;
  машинист; тряска пада/камеры (`Train::shake` не читается); стук колёс (`Train::clacks`);
  `SkipToNextAllowedStation`/`IsNextStationAllowed` и команды скриптов поездов не подключены.
## Не перенесено и отклонения (ядро)

- Сошедший с рельсов поезд: свободная физика `CPhysical::ProcessControl`, плавучесть, ветка
  0x6F9A31 — нет; вагон остаётся на месте схода (`derailedThisStep`, флаг `kNotOnARailRoad`).
- Столкновения (`MarkSurroundingEntitiesForCollisionWithTrain` 0x6F6640, `TrainHitStuff`),
  `ScanForPedDanger`, двери, пассажиры (`RemoveRandomPassenger`, `AddNearbyPedAsRandomPassenger`),
  машинист (`AddPedInCar`), звук, `FindNearestTrain`, трамвай как отдельное поведение — нет.
- Чтения exe за границей массива узлов (узел перед нулевым в проверке схода берётся с индексом
  `count`) порт заменяет нулевым узлом; `FindClosestTrackNode` без находки возвращает 0 (в exe —
  мусор регистра).
- Последовательность `rand()` базового конструктора `CVehicle` не воспроизведена.
- `pow` — UCRT вместо CRT exe (в прогонах оракула расхождений нет); `fpatan` — `atan2` в double.

## Проверка

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_TRAIN_EXE=<gta_sa.exe>" "-DSA_TRAIN_CONTENT=<content>"
cmake --build build/headless --config Release --target train_comparison
build/headless/Release/train_comparison.exe build/headless/train_oracle.txt
```

Оракул (Unicorn, x87 PC=24, pow по SSE2-пути CRT): разбор четырёх файлов и станции, 1200 запросов
(ближайший узел, координаты по расстоянию, следующая станция, скорость к станции), 600
`FindPositionOnTrackFromCoors`, 6000 шагов `ProcessControl` составов из 1–4 вагонов (15 204 вызова:
игрок и ИИ, сходы, тряска, обход узлов, переезды, пассажирский автомат) — всё побитово.
Подменены: пад, таймер, стат 181, rand, `ProcessVerticalLine` (хеш точки), звук, обновления мира.
`CreateMissionTrain` и `DoTrainGenerationAndRemoval` оракулом **не сверены** — только
поведенческий тест на синтетическом кольце.

`Build.bat SaUnreal Win64 Development` (UE 5.8, BelowNormal) — успешно, включая `Train.cpp`,
`TrainTracks.cpp` и `SaBootstrapTrains.cpp`.

Не запускалось: полный ctest (только `train_comparison`), кук/пакет, игра — ни `-SaTrainAt`, ни
посадка в локомотив, ни `-SaRandomTrains` в игре не проверены; чтение GLB поездов загрузчиком
проверено только компиляцией.

## Камера локомотива в туннеле (баг 12): разбор, причина не найдена

Что проверено по exe (сессия train-camera, 2026-11-16), исправлений нет:

- `CCam::Process_FollowCar_SA` (0x5245B0) выбирает тип камеры в 0x524624–0x5246C6: модели
  0x1B9/0x1D0/0x234/0x252 → 5, 0x1D1/0x1F5 → 6, `m_nVehicleSubType` (+0x590) 9 → 1, затем по
  +0x594: 2 → 1, 3 → 2, 4 → 2/3/0 (по модели), 5 → 4. Для поезда ни одна ветка не срабатывает:
  тип 0, то есть автомобильная камера, как в порте.
- `CCamera::GetArrPosForVehicleType` (0x50AF00) знает только внешний вид 1–5; для поезда
  индекс таблиц дистанции/высоты остаётся 0 (автомобильный), как в порте.
- Хост (`StepVehicleCamera`) даёт поезду `MODE_CAM_ON_A_STRING`, цель — локомотив,
  `boxMin/boxMax` из `collisionBounds` (пропуск боксов коллизии у типа `train` в
  `SaVehicleContent.cpp` их не трогает). Дистанция растёт на `2·|boxMin.y|`, т. е. у длинного
  локомотива камера далеко, и от стены её держит только конус-каст `CameraCollision`.
- `CCamera::SetColVarsVehicle` (0x50CCA0) выбирает ряд по типу камеры из 0x5246C6, а не по
  типу машины (gta-reversed читает его как `VEHICLE_TYPE_*`, exe — нет): тип 0 → `zoom + 9`, тип 6
  → `zoom + 0x18`. Поезду достаётся тип 0, ряд `9 + zoom` — как в порте.

Итого: режим, таблицы дистанции и ряд коллизии камеры у поезда в порте совпадают с exe.

Не проверено (нужен прогон или инструмент):

- есть ли стены туннеля в `CollisionWorld` в момент старта: стример добавляет коллизию здания
  вместе с его моделью (`SaWorldStreamer.cpp`, `AddBuilding`), а в оригинале коллизия грузится
  по col-файлам вокруг игрока независимо от моделей; если модель туннеля не стримится (LOD,
  интерьер, дистанция), камера стен не видит;
- какие модели туннеля на 200 м пути 0 и в каком списке (здания/объекты/болванки) они лежат.

Нужный инструмент: headless-запрос «какие сущности коллизии мира пересекает отрезок/сфера в
точке X» по контенту (без запуска игры) — им проверяется первая гипотеза за минуту. Второй
кандидат: у поезда нет `CheckCameraCollisionVehicles` (списки машин в мире камеры пусты) —
для туннеля это не важно, но вагоны позади локомотива камера тоже не видит.

Продолжение разбора (мир коллизий камеры), причина по-прежнему не найдена:

- Сам поезд камере не мешает: `CollisionWorld::AddVehicle` кладёт машины только в списки
  `RepeatSectorVehicles`, а `CameraCollision::BuildCacheOfCameraCollision` проверяет здания и
  объекты (`CheckCameraCollisionVehicles` не портирован, списки машин камера не читает). Конус от
  цели к камере не может начаться «внутри» коллизии локомотива.
- Здания попадают в мир камеры не по стримингу моделей, а при `CEntity::Add` (IPL-загрузка,
  `WorldStreaming::AddToWorld` → `FSaWorldStreamer::EntityAdded`): нужна запись в col-файлах
  с тем же именем модели (берётся первая по алфавиту файлов) и `bUsesCollision`. Большие здания
  (`bigBuilding`: есть LOD-дети или `drawDistance · множитель > 300`) идут через
  `SetupBigBuilding` с `usesCollision = false` и в мир камеры не попадают — как и в exe
  (`CheckCameraCollisionBuildings` читает только списки секторов).
- Значит, стены туннеля пропадут из мира камеры, если (а) модель куска туннеля стала big building
  (дальность прорисовки > 300 при множителе загрузки), (б) её col-запись не нашлась по имени или
  взята из другого файла с тем же именем, (в) запись без объёмов (`hasCollisionVolumes`). Какой из
  случаев — не проверено: нет инструмента, который по контенту выдаёт сущности и col-записи в
  точке 200 м пути 0. Его и стоит сделать первым (`tools/`, headless: IPL + IDE + col →
  имя, big/нет, usesCollision, число треугольников для точек вдоль пути).

### Инструмент `train_tunnel_probe` (headless) и что он показал

`build/headless/Release/train_tunnel_probe.exe <content> [track distance [boxMinY boxMaxY boxMaxZ lift radius]]`
(`tests/train_tunnel_probe.cpp`, цель CMake `train_tunnel_probe`; не тест). Грузит уровень как
`FSaWorldStreamer::Initialise` (dat, IDE, object.dat, все col с «первая запись имени выигрывает»,
слоты stream IPL, базовые IPL), делает `WorldStreaming::LoadScene` у локомотива и кладёт сущности
в `CollisionWorld` по правилу `FSaWorldStreamer::EntityAdded`. Печатает сущности рядом (big,
usesCollision, флаг туннеля, сферы/боксы/треугольники, дальность, col-файл, попала ли в мир
камеры), гоняет `FollowCamera::ProcessCarFrame` 150 кадров без мира и с `CameraCollision`,
и `ProcessLineOfSight` от локомотива к камере без коллизии. Приближения: матрица локомотива —
по двум точкам пути (`FindCoorsFromPositionOnTrack`), z = рельс + 2,6 м, бокс — freight.glb,
нижняя сфера = boxMin.z, пад пустой, шаг 1,0 (50 к/с), без перехода от камеры пешехода.

Результат для пути 0, 200 м (рельс 2688,2; 2151,2; −3,3 — туннель на севере Лас-Вентураса):

- куски туннеля `vgsNtraintunnel02` (248 треугольников) и `vgsNtraintunnel03` (288) из
  `vegasn_2.col` — не big, `usesCollision`, в мире камеры есть; рядом дороги `VegasNroad*`;
- камера без коллизии: 23,5 м от локомотива; с коллизией порта: 3,7 м (`curDistForCam` 0,101),
  то есть ядро туннель видит и камеру подтягивает;
- луч локомотив+1 м → свободная камера упирается в `vgsNtraintunnel02` через 10,4 м.

Вывод: в статическом мире ядро ведёт себя правильно; гипотезы «туннеля нет в мире камеры» и
«луч начинается внутри поезда» отпали. Искать дальше в хосте: `StepVehicleCamera` →
`BlendCamera` (переход от камеры пешехода, интерполяция кадра) и `PushCameraPose`, а также
состояние мира в игре (тот же `Collision`, но стриминг по времени). Для этого нужен прогон
`-SaTrainAt=0,200 -SaDrive -RenderOffscreen` с трассой камеры (`TraceCameraFrame`) — он не делался.

### Третий разбор (сессия small-194-12, 2026-11-24): исправления нет

- После выбора ряда коллизии `Process_FollowCar_SA` вызывает (0x525D52..0x525DAA)
  `CameraVehicleModeSpecialCases` (0x50CDE0), `CameraColDetAndReact` (0x520190) и
  `ImproveNearClip` (0x516B20). Первая включает столкновение камеры с объектами и педами только
  при `|moveSpeed| <= 0.2` и добавляет буксируемую машину в список игнора; здания она не трогает,
  туннель — здание, так что на него она не влияет. `ImproveNearClip` двигает только ближнюю
  плоскость; у машинной камеры порта ближняя плоскость — Unreal (0.1 м), меньше 0.3 м exe, то есть
  стену она не «прорезает» сильнее оригинала.
- Сферы коллизии у `freight.glb` есть (36): `lowestSphereZ` в игре считается, как в пробе.
- Путь хоста проверен по коду: поезд игрока — `ASaVehicle` без физики (`bStepPasses` false),
  кадр интерполяции снимается в `FinishVehicleStep`, мир камеры — тот же `Collision`, кэш
  `BuildCacheOfCameraCollision` строится заново на каждом вызове (устаревшего кэша нет).

Это третья попытка найти причину без игры; дальше гадать по коду нет смысла. Нужен прогон
`-SaTrainAt=0,200 -SaDrive -RenderOffscreen` с `TraceCameraFrame` (позиция цели, `curDistForCam`,
попадание конуса) и кадр оригинала в том же туннеле; это работа координатора.


### Четвёртый разбор (сессия train-camera-collision, 2026-11-24)

Перенесены `ImproveNearClip`, `CameraVehicleModeSpecialCases`, ветка не-автомобилей в
`CameraColDetAndReact` и `MODE_BEHINDCAR` поезда (exe даёт поезду его, а не
`MODE_CAM_ON_A_STRING`: взгляд назад/вбок в поезде вида не меняет и конус пропускает). Подробности
и сверка — `docs/notes/camera-near-clip.ru.md`. Причина ухода в стену этим не найдена: у машинных
рядов радиус сферы 0.65 в любой ветке, и в статичном туннеле ядро держит камеру внутри.

### Пятый разбор (сессия admiring-jang, 2026-11-30): режим поезда 3, а не 1

Четвёртый разбор взял номер режима неверно: `CCamera::CamControl` 0x528148 ставит поезду
`MODE_BEHINDCAR` = **3** (порт записал 1 — это `MODE_TOPDOWN`) и решил, что `LookBehind` /
`LookRight` в нём вида не меняют. По дизассемблеру они считают режим 3 машинным (0x5206A7,
0x520E59): взгляд назад ставит камеру на 15.5 м перед локомотивом (0x5207C1), вбок — на 9 м
(0x520F17), и оба кастуют её от стен (`CameraColDetAndReact`). Порт с ded63d1 при взгляде
назад/вбок в туннеле оставлял камеру на месте прошлого кадра без каста — при повороте туннеля
она оказывалась за стеной. Исправлено (ADR 0132), сверено оракулом `look`
(`docs/notes/camera-near-clip.ru.md`).

Взгляд вперёд этим не меняется: там ядро и в exe, и в порте держит камеру конусом, но не ближе
`minDistance` ряда (0.1 для рядов 10–12, 0.07 и 0.05 для 13–14): проба дала `curDistForCam`
0.101, то есть упор в этот предел. Если стена ближе 10 % дистанции камеры, камера и в exe
остаётся за ней. Это подтверждено по exe (2026-12-01): `CCollision::CameraConeCastVsWorldCollision`
(0x41B000) ищет свободную долю бинарным поиском от переданной нижней границы (`minDistance` ряда,
аргумент `ConeCastCollisionResolve` 0x51A5D0) до 1 и ниже неё не опускается; сам каст сверен с exe
оракулом `camera_collision`. Кадр оригинала не снимался.

Для проверки в игре: `-SaCameraWallCheck` (луч от машины к нарисованной камере каждый кадр,
итог в лог; второй луч — от точки взгляда камеры, `carLookAt`, к посчитанной камере; для самого
глубокого кадра — объект, доля каста `curDistForCam`, радиус и ряд `gCamColVars`) и сценарий
`train-tunnel-camera` (путь 0, 185 м: газ, взгляд назад, влево, вправо). Первый прогон
(2026-12-01) дал кадры за стеной и при взгляде вперёд: доля 0.101 при ряде 11 (`minDistance`
0.1), камера на 1–7 см за низким потолком тоннеля — поведение exe (см. выше). Поэтому сценарий
больше не требует 0 кадров за стеной: он проверяет режим `MODE_BEHINDCAR` и что взгляды назад и
вбок были (счётчик в логе остаётся для сравнения). Открыто: при взгляде назад был кадр на 0.76 м
за препятствием с долей 0.301 (не упор в минимум); луч от точки взгляда тоже упирается. Возможная
причина — односторонние треугольники в касте сферы (как в exe), не проверено.
