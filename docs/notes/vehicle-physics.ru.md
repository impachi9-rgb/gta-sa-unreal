# Физика автомобиля (VehiclePhysics)

Ветка `agent/vehicle-physics` (от main `475386a`). Порт в ядро `SaGameCore` физики
`CAutomobile` для машины игрока против статического мира: управление, подвеска, колёса,
трансмиссия, движение по земле и столкновения со зданиями (стены, бордюры, склоны).
Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`); gta-reversed `afbc26d7`
использовался только как карта имён и раскладок, код не копировался.

Новые файлы:

- `Source/SaGameCore/Public/VehiclePhysics.h` — интерфейс для хоста;
- `Source/SaGameCore/Private/VehiclePhysicsInternal.h` — общие помощники трёх частей;
- `Private/VehiclePhysicsControl.cpp` — `ProcessControl`, ввод, трение/гравитация/воздух,
  конструктор и `SetupSuspensionLines`, кадр целиком;
- `Private/VehiclePhysicsWheels.cpp` — подвеска, `ProcessWheel`, пары колёс, трансмиссия,
  физика `PreRender`;
- `Private/VehiclePhysicsCollision.cpp` — `CPhysical`-силы, `ProcessEntityCollision`,
  отклики, проходы `ProcessCollision` / `ProcessShift`;
- `tests/vehicle_physics_behavior.cpp` — синтетическая проверка поведения и сравнение с exe;
- `tools/vehicle_glb.py` — чтение `vehicles/<name>.glb` для оракула;
- `tools/prepare_vehicle_oracle.py` — оракул Unicorn.

Изменённые общие файлы: `CMakeLists.txt` и `THIRD_PARTY_NOTICES.md` — только дописаны свои
разделы в конец. Физика пешехода (`PedPhysics*`) не менялась: из неё переиспользуются
готовые функции (`pedphys::CrossProduct`, `Pow`, `MulPow`, `Round24`, `BuildingIsTouching`,
`Sector`), поведение педа то же (тесты ped зелёные).

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CAutomobile::ProcessControl` | 0x6B1880 | физическая часть: без урона, звука, огня, сирен, бомб, гидравлики, воды |
| `CAutomobile::ProcessAI` | 0x6B4800 | ветка `STATUS_PLAYER` |
| `CAutomobile::ProcessControlInputs` | 0x6AD690 | ввод CPad → руль, газ, тормоз, ручник, бернаут |
| `CAutomobile::ProcessControlCollisionCheck` | 0x6A29C0 | |
| `CAutomobile::ProcessSuspension` | 0x6AFB10 | вместе с переворачиванием на колёса |
| `CAutomobile::ProcessCarWheelPair` | 0x6A4EC0 | ручник 20000, бернаут, температура шин |
| `CVehicle::ProcessWheel` | 0x6D6C00 | статик «уже буксует» — см. расхождения |
| `CVehicle::ProcessWheelRotation` | 0x6D1230 | |
| `cTransmission::CalculateDriveAcceleration`, `CalculateGearForSimpleCar` | 0x6D05E0, 0x6D0530 | |
| `CAutomobile::DoSoftGroundResistance` | 0x6A4AF0 | песок и, без песка, торможение колёс на RAILTRACK (0x6A4D88) |
| `CPhysical::ProcessControl`, `ApplyGravity`, `ApplyAirResistance`, `ApplyFriction` | 0x5485E0, 0x542FE0, 0x544C40, 0x5454C0 | |
| `CPhysical::ApplyMoveSpeed/TurnSpeed/ApplySpeed`, `ApplyMoveForce/TurnForce/Force/FrictionForce` | 0x547B80 и др. | |
| `CPhysical::ApplySpringCollisionAlt`, `ApplySpringDampening` | 0x543D60, 0x543E90 | |
| `CPhysical::ApplyCollisionAlt`, `ApplySoftCollision`, `SetDamagedPieceRecord` | 0x544D50, 0x543890, 0x5428C0 | |
| `CAutomobile::ProcessEntityCollision` | 0x6ACE70 | линии подвески, доп. точки колёс (куски 13..16) |
| `CPhysical::ProcessCollisionSectorList`, `ProcessShiftSectorList`, `CheckCollision`, `ProcessCollision`, `ProcessShift` | 0x54BA60, 0x546670, 0x54D920, 0x54DFB0, 0x54DB10 | только здания |
| `CVehicle::SpecialEntityCalcCollisionSteps` | 0x6D0E90 | |
| Проходы `CWorld::Process` для машины | 0x568952.. | столкновение до безопасного положения, «застрял», два сдвига, гашение застрявшего игрока |
| `CAutomobile::CAutomobile` (нужные поля), `SetupSuspensionLines` | 0x6B0A90, 0x6A65D0 | |
| `CAutomobile::PreRender`, физическая часть | 0x6AAB50 | `DoBurstAndSoftGroundRatios`, высота колёс (0x6AABBB..0x6AADCF), вращение колёс (0x6ABD0B..0x6ABFC6) |

Точность: всё — float в порядке операций exe при x87 PC=24. Где exe держит промежуточные
значения на стеке (расширенный порядок, денормали), используются помощники `Add24`/`Mul24`
(округление в 24 бита без потери порядка); `pow` CRT (SSE2-путь) — `PowDouble`/`MulPow`;
`asin` CRT (0x821E70) — косинус `sqrtf((1+x)*(1-x))` в float, `fpatan` как binary64 `atan2`,
одно деление с округлением до float. Константы статических инициализаторов
(0x850000..0x858000, считаются при FPCW 0x27F) взяты битами из exe: масштаб сцепления
0xC1BFEC = `0x3B83126E`, DEG2RAD = `0x3C8EFA35`; трение колёс `cHandlingDataMgr+4` = 0.9
из `CGame::Init2` (0x5BFAA4).

Состояние только в экземплярах: `VehiclePhysicsState` (поля CAutomobile/CVehicle/CPhysical) и
`VehiclePhysicsWorld` (глобалы и статики exe: флаги проходов `CWorld`, массивы `CColPoint`
0xB73710 и 0xC1BFF8, статик `ProcessWheel` 0xC1CDAC, scan code зданий).

Квадроцикл (`CQuadBike`: `ProcessControl` 0x6CDCC0, `ProcessControlInputs` 0x6CE020, `ProcessAI`
0x6CE460) — автомобиль с подтипом 2 и строкой байка, `quad-bike.ru.md`; оракул этой заметки
сверяет его сценами `--quad-scenes`.

## Расхождения gta-reversed с exe (по адресам)

- `CVehicle::ProcessWheel` (0x6D6C00): «already skidding» — статик 0xC1CDAC, изначально 0,
  никогда не сбрасывается и общий для всех машин. В gta-reversed без bugfix-флага это
  локальная переменная, равная `true` на каждый вызов. Порт хранит его в
  `VehiclePhysicsWorld::wheelAlreadySkidding`.
- Коэффициент руля `ProcessAI` (0x6B4D0D): gta-reversed берёт `std::asin` в double; exe
  вызывает CRT `asin` при одинарной точности (см. выше) — младшие биты различаются.
- `CAutomobile::UpdateWheelMatrix` (0x6AA290) в gta-reversed не разобрана (вызов по адресу);
  в порт не входит (это отрисовка), рецепт для хоста — ниже.

Места, где легко ошибиться (сверены по инструкциям, в gta-reversed записаны верно):
`ApplySoftCollision` колёс гасит 0.9 составляющей вдоль оси **right** машины (0x543B2F), прочие
куски выталкиваются вдоль нормали с глубиной ≤ 0.5 и коэффициентом 0.95 (0x543C18);
`ProcessShiftSectorList` добавляет машине скорость `shift * 0.008 * ts` без отрицательного z
(0x546C28); бернаут отпускает задний тормоз и обнуляет заднее сцепление (0x6A4FBA), а в
`ApplyTurnForce` (0x6A5073) точка контакта левого колеса идёт как сила, а ось right — как
плечо; блок «быстрый игрок» в отклике зданий (0x54CE1D) срабатывает при |v.x| > 0.2 и
|v.y| > 0.2 и вычитает из трения поворота `outTurn`.

## Проверка

`vehicle_physics_behavior` без аргументов — синтетическая проверка поведения (линии
подвески, стоянка на четырёх колёсах, разгон, переключение передач, тормоз, поворот,
удар о стену) на плоском полу и стене; запускается всегда.

Сравнение с exe — опции CMake `SA_VEHICLE_EXE` (путь к gta_sa.exe) и `SA_VEHICLE_CONTENT`
(каталог `content` установки): при сборке `tools/prepare_vehicle_oracle.py` строит
`build/headless/vehicle_oracle/steps.txt` (+ `.identity.json`; в репозиторий ничего не
кладётся), тест `vehicle_physics_executable_comparison` сравнивает **побитно** состояние
после каждой стадии кадра (матрица, скорости, силы трения, флаги, сжатия и колёса, точки
контакта колёс, вращение/скорость/состояния колёс, руль, педали, передача, сцепление,
температура шин, записи столкновений, урон-запись, высоты над дорогой и т. д.).

Оракул: Unicorn x86, x87 PC=24, оригинальные `CAutomobile::ProcessControl`,
`ProcessCollision`, `ProcessShift`, `SetupSuspensionLines`, `DoBurstAndSoftGroundRatios` и
фрагменты `PreRender` со всем, что они вызывают; заменены только службы (звук, урон,
частицы, задачи, `CPad`-геттеры, `FindPlayerVehicle/Ped`, `rand` → 0 — его зовут только
эффекты: искры `ApplyFriction` 0x5458C5 и неиспользуемый вызов в `ProcessBuoyancy` 0x6A8C36).
Мир — здания из `content` (как в оракуле ped objects) в радиусе 110 м вокруг случайной точки
автомобильных путей районов 13, 14, 15, 21, 22, 23 (Гроув, Ганг, центр Лос-Сантоса).
Машины — greenwoo, admiral, sultan, glendale, stratum, blistac из `content/vehicles`;
handling из `content/data/handling.cfg`. Сцены по 200 кадров: прямо (газ, затем тормоз),
повороты, ручник, задний ход, случайный ввод (в т. ч. газ+тормоз → бернаут); шаг времени
0.5…2, «толщина» `GetFatAndMuscleModifier` 0.75…1.25, падение с высоты, начальная скорость.

Результат (60 сцен, 12000 кадров: 11534 на колёсах, остальное в воздухе, 473 кадра о стены):
**все кадры совпадают побитно**. Дополнительный ручной прогон `--scenes 300` (60000 кадров,
57734 на колёсах, 3619 о стены) тоже совпадает целиком; он нашёл два последних отличия —
торможение на рельсах и двойное округление крошечного угла руля (`ProcessControlInputs`
0x6ADCED хранит квадрат в статике 0xC1C218: произведение x87 округляется до 24 бит с широким
порядком, потом ещё раз при записи денормала).

Не сверено: объекты, другие машины и педы как препятствия (в мире только здания), вода и
плавучесть, урон и лопнувшие шины, нитро, гидравлика, автобусы, мотоциклы/лодки/самолёты,
модели с > 80 гранями коллизии (группы граней) и боксами в коллизии машины, `status` кроме
игрока, руль мышью/джойстиком (только пад -128..128).

## Не перенесено (следующие шаги)

- столкновения с объектами, машинами и педами (`ProcessCollisionSectorList` для
  `CPhysical`-соседей, `ApplyCollision` двух тел, `ApplySoftCollision` двух тел);
- урон (`CDamageManager`, `VehicleDamage`), лопнувшие шины (rand-виляние 0x6D6D34 и
  0x6A4870 учитываются только счётчиком `unportedPaths`), отрыв деталей, взрыв;
- плавучесть (`cBuoyancy` 0x6C3EF0) и утопление, нитро, гидравлика, сирены/сигнал, бомбы,
  «комедийное» управление, `bAudioChangingGear` (толчок при переключении 0x6B24D0 зависит
  от звука двигателя), туннели, `CCarCtrl::ScanForPedDanger`;
- `ApplySoftCollision` тела с `bDisableTurnForce` (0x5435C0) — счётчик `unportedPaths`;
- компиляция коллизии > 80 граней (группы граней) — `tools/vehicle_glb.py` отказывает.

## Интерфейс для хоста

### Загрузка машины из `content/vehicles/<name>.glb`

По `docs/format.md` sa-resource-system (§7 машины, §11 коллизия):

1. Корневой узел с `extras.gtasa.role == "root"`: `legacyId` → `VehicleModelSetup::modelId`;
   `wheels.scaleFront/scaleRear` → `wheelSizeFront/Rear`; `handling.legacyName` — имя строки
   `handling.cfg`; `collisionBounds` (`min`, `max`, `center`, `radius`) — бокс и сфера
   `ColModel`.
2. Коллизия (`ColModel collision`) — как её собирает загрузчик Resource System: узлы ниже
   корня в глубину; `collision.shape == "sphere"` → сфера в позиции узла, радиус × масштаб;
   `"mesh"` (кроме `role == "shadow"`) → треугольники, вершины округлены до 1/128 м и
   слиты по совпадению шага, порядок граней — `faceOrder`; поверхность из `surface`
   (имена surfinfo.dat), освещение из `lighting`, `piece` сфер — номер куска. Оси glTF → GTA:
   `(x, -z, y)`. Линии подвески хост не задаёт: их строит `MakeAutomobile`. Эталон
   разбора — `tools/vehicle_glb.py`.
3. Колёса: узлы `wheel_lf_dummy`, `wheel_lb_dummy`, `wheel_rf_dummy`, `wheel_rb_dummy`
   (`extras.gtasa.side` = `lf`, `lr`, `rf`, `rr`) — их позиции в системе машины →
   `wheelPositions` в порядке FL, RL, FR, RR.
4. Handling: `HandlingDataMgr::LoadHandlingData(handling.cfg)`, затем
   `*GetVehiclePointer(HandlingDataMgr::GetHandlingId(legacyName))` (уже в игровых единицах;
   так же сверяется с exe в тесте сравнения).
5. `VehiclePhysicsState car = MakeAutomobile(setup, handling, position, heading);` —
   конструктор, водитель внутри (`STATUS_PLAYER`), линии подвески. `heading` — поворот
   вокруг z (0 — нос на +y).

### Каждый кадр

```cpp
sa::VehiclePhysicsWorld physics(collisionWorld, surfaceInfos); // один на мир
sa::VehicleFrameInput in;
in.timeStep = CTimer::ms_fTimeStep;     // 1.0 = 1/50 с
in.timeInMilliseconds = ...; in.frameCounter = ...;
in.pad = {steerLeftRight, steerUpDown, accelerate, brake, handbrake}; // как геттеры CPad
in.drivingSkill = 1.0f;                 // CStats::GetFatAndMuscleModifier(DRIVING_SKILL)
in.wetRoads = CWeather::WetRoads;
physics.ProcessFrame(car, in);
```

`ProcessFrame` = `ProcessControl` → проходы столкновений `CWorld::Process` → два сдвига →
физика `PreRender`. Стадии доступны и по отдельности. Ввод: руль −128..128 (влево
отрицательно, как `GetSteeringLeftRight`), газ/тормоз 0..255, ручник bool.
`driverLeaving` включает автоматический ручник и полный тормоз (выход из машины).

### Отрисовка

- Кузов: `car.matrix` (right, forward, up, position) — мировая матрица модели в осях GTA.
- Колесо `i` (FL=0, RL=1, FR=2, RR=3), рецепт `CAutomobile::UpdateWheelMatrix` (0x6AA290):
  позиция — x, y узла-болванки, `z = car.wheelPosition[i]`; поворот `SetRotate(x, 0, z)` с
  `x = side * car.wheelRotation[i]` (side = −1 слева, +1 справа); угол z для передних колёс
  из `car.steerAngle` (флаг handling 0x20 — заднее подруливание `−steerAngle` для задних,
  0x40 — `secondSteerAngle`): у левого переднего `z = steer + π` (при `steer < 0` руль ×0.6),
  у правого `z = steer` (при `steer > 0` ×0.6), у задних условия ×0.6 зеркальны (0x6AA3CB);
  без руля: левые π, правые 0. Масштаб — размер колеса
  модели (`wheelSizeFront/Rear`). Детали (апгрейды колёс, особые модели) — по адресу.
- Сжатие подвески: `wheelsSuspensionCompression[i]` (1 — колесо в воздухе),
  `wheelColPoint[i]` — точка контакта, `wheelStates[i]` (0 норм., 1 пробуксовка, 2 занос,
  3 блок) — для следов и дыма; `wheelSpeed[i]`, `currentGear`, `gasPedal`, `brakePedal`,
  `wheelSpinForAudio` — для звука.
