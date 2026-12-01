# Простреленные шины (баг 45) и водитель в машине (баг 42)

Ветка `claude/seat-tyres-a33692`. Ядро — `Source/SaGameCore/Public/CarTyres.h`,
`Private/CarTyres.cpp`; хост — `Source/SaUnreal/Private/SaVehicleTyres.cpp` и правки в
`SaBootstrapShotDamage.cpp`, `SaBootstrapWeapons.cpp`, `SaVehicleDamage.cpp`,
`SaBootstrapCarHitsPed.cpp`, `SaVehicleContent.cpp`. Оракул — `tools/prepare_car_tyres_oracle.py`,
сравнение — `tests/car_tyres_comparison.cpp` (CMake: `SA_CAR_TYRES_EXE`), мутации —
`tests/mutations/car_tyres.json`.

## Что было

`CWeapon::DoBulletImpact` (BulletImpact.cpp) уже знал ветку колеса (`IsWheel(pieceB)` →
`BurstTyre`, `g_fx.AddTyreBurst`, события водителю), но до неё не доходило ничего: линия выстрела
проверяла только тело машины (`CColModel` без колёс), а `world.burstTyre` хоста возвращал false.
Физика (`ProcessWheel`, `DoBurstAndSoftGroundRatios`) лопнутую шину знала по `wheelStatus == 1`,
но её ветки со случайностью были пропущены (счётчик `unportedPaths`).

## Адреса и что перенесено

- `CAutomobile::SetUpWheelColModel` 0x6A3060 → `sa::SetUpWheelColModel`: бокс и сфера машины,
  сферы колёс радиусом `размер/2` (front +0x40, rear +0x44 у `CVehicleModelInfo`), материал 0x43,
  кусок 13 LF, 15 LB, 14 RF, 16 RB; средние колёса (LM → 15, RM → 16) — только если есть оба
  кадра. Трактор, комбайн и карт (0x213, 0x214, 0x23B) — false. Центры — позиции кадров колёс,
  как их оставил `PreRender` (`UpdateWheelMatrix`: x, y думми, z = `wheelPosition`; средние — по
  заднему колесу своей стороны, таблица 0x6AAB34).
- Ветка шин `CWorld::ProcessLineOfSightSectorList` 0x566EE0 (0x567000..0x567477) →
  `sa::ProcessVehicleLineOfSight`. По exe, а не по gta-reversed:
  - машина без `bUsesCollision` пропускается целиком, колёса тоже (у gta-reversed колёса
    проверяются всегда);
  - колёса проверяются от касания, которое список имел **до** этой машины (0x567049 копирует его
    до теста тела), а не после тела, как в gta-reversed. Поэтому колесо дальше точки попадания в
    кузов может победить: если линия пересекает машину с другой стороны (знаки
    `dir·right` и `(точка − центр)·right` разные) и идёт не дальше 60° от оси right
    (`|dir·right| / |dir| > 0.5`); порядок сумм: `(dy·ry + dz·rz) + dx·rx`, длина
    `sqrt((dx² + dy²) + dz²)`;
  - колёса без проверки «видно насквозь» (0), с проверкой «простреливается» как у тела.
- `CVehicle::FindTyreNearestPoint` 0x6D7BC0 → `sa::FindTyreNearestPoint`. Результат — кусок − 13
  (0 LF, 1 RF, 2 RL, 3 RR), не `CAR_WHEEL_*`; «мотоцикл» — только `m_nVehicleType` 9 (BMX идёт
  веткой машины).
- `CAutomobile::BurstTyre` 0x6A32B0 → `sa::BurstTyre`: не для носорога (0x1B0), `bTyresDontBurst`
  (+0x42B бит 7), `bRenderScorched` (+0x40 бит 29); кусок → колесо (13→0, 14→2, 15→1, 16→3); уже
  не целая шина — false. Иначе статус 1, `CStats::IncrementStat(0x81, 1)`, `AddAudioEvent(0x5A)`,
  `STATUS_SIMPLE` → `SwitchVehicleToRealPhysics`; с физическим эффектом —
  `ApplyMoveForce(right · (rand(−0.03, 0.03) · mass))`,
  `ApplyTurnForce(right · (rand(−0.03, 0.03) · turnMass), forward)`, `m_nFakePhysics = 0`.
- `CAutomobile::DoBurstAndSoftGroundRatios` 0x6A485F..0x6A48E2 → `sa::BurstTyreCompression`:
  `(rand() & 0xFFFF) · (1/32768) · ((uint16)(int)(|v·fwd| · 40) + 98)`, обрезка; при < 100 сжатие
  += `(line − spring)/line · 0.25`, не больше 1. Вызывается из `VehiclePhysicsWheels.cpp`.
- `CVehicle::ProcessWheel` 0x6D6D15..0x6D6DA7 → `sa::BurstTyreSideForce`: к боковой силе
  `right` прибавляется `min(fwdSpeed, 0.3) · rand(−0.13, 0.13)` (min со знаком, не по модулю).
- `CAutomobile::UpdateWheelMatrix` 0x6AA689..0x6AA6C0 → `sa::BurstTyreWheelAngle`: z-угол
  лопнутого колеса = `steer + sin(x) · 0.3`, `x = side · wheelRotation` (рисование,
  `VehicleWheelMatrix`).
- rand: `VehiclePhysicsWorld::random` (новое поле) — игровой `CrtRandom` хоста
  (`SyncVehiclePed`). Без него ветки не выполняются и считаются в `unportedPaths`, как раньше.

Хост:
- `ShotHitsVehiclesAndPeds(..., bIncludeCarTyres)`: `FShotWorld` передаёт флаг
  `FireInstantHit` (`CWorld::bIncludeCarTyres`); каждая машина — `ASaVehicle::WheelColModel` +
  `sa::ProcessVehicleLineOfSight`.
- `World.burstTyre` в `BulletImpactOfShot` → `ASaVehicle::BurstTyre(piece, true, Random)` + стат
  0x81. Машина на рельсах получает `status = 0`; шаг трафика (`Entry.Pilot.onRails && status != 2`)
  делает `SwitchVehicleToRealPhysics`, как при ударе.
- `ASaVehicle::InflictDamage`: `nearestTyre` — `FindTyreNearestPoint` (было `0`), а
  `Events.tyreBursts` (пули чужих педов, 0x6D7D8F) теперь лопают шину.
- `FSaVehicleModel::bMiddleWheels`, `WheelLeftMiddle/RightMiddle` из кадров `lm`/`rm` GLB.

## Не перенесено (логируется один раз)

- Звук `AE_TYRE_BURST` (0x5A) в `CAEVehicleAudioEntity::AddAudioEvent`: аудио-порт знает только
  двери (`AudioVehicleEntity::AddAudioEvent` возвращает −1) — предупреждение
  `Weapons: a tyre burst; ... no sound`.
- `g_fx.AddTyreBurst` — предупреждение `Weapons: g_fx.AddTyreBurst ... not ported`.
- `CBike::BurstTyre`, `CBike::SetUpWheelColModel` (шины мотоциклов), `CBmx`, вертолёты, самолёты;
  `CMonsterTruck` в exe не лопается вовсе (0x6C7D20/0x6C7D30 возвращают 0), хост его и не грузит.
- Ветки `IncludeBikers` у списка педов.
- Кусок не 13..16 в `BurstTyre`: exe читает `CDamageManager` за пределами четырёх колёс; здесь
  ничего не лопается (DoBulletImpact и InflictDamage дают только 13..16).

## Отклонения

Нет. Отличия от gta-reversed (порядок касаний колёс, пропуск машины без коллизии) — по exe.

## Проверено

- Оракул (Unicorn 2.1.4, x87 PC=24, исходные инструкции exe; заглушки: rand — LCG MSVC с
  сидом на случай, `IncrementStat`, `AddAudioEvent`, `SwitchVehicleToRealPhysics` записываются):
  - L 12000: `ProcessLineOfSightSectorList` над списком из одного `CAutomobile` с настоящим
    vtable 0x871120 и `SetUpWheelColModel`, тело из сфер и боксов, кадры колёс (в т.ч. средние),
    модели трактора/комбайна/карта; 1146 попаданий в колесо, 23 — колесо за точкой кузова
    (ветка пересечения), 1930 — кузов. Сравниваются результат, касание, точка, нормаль,
    поверхности и куски; `lightingA` и `depth` нет (их линия не пишет, а у exe точка колеса —
    неинициализированный стековый `CColPoint`).
  - B 3000 `BurstTyre` (с настоящими `ApplyMoveForce`/`ApplyTurnForce`), N 2000
    `FindTyreNearestPoint` (в т.ч. точки ровно на оси), D 2000 `DoBurstAndSoftGroundRatios`
    (в т.ч. скорость > 1638, где диапазон переполняет uint16), W 3000 кусок `ProcessWheel`,
    A 2000 кусок `UpdateWheelMatrix`.
  - Все 26000 совпали бит в бит.
- Мутации (`tools/mutation_check.py`): 32 из 33 пойманы. Не пойман множитель 1/32767 вместо
  1/32768 в броске `DoBurstAndSoftGroundRatios` — он меняет результат только на границе 100.
  Убраны как эквивалентные: «колесо при равном касании», «колёса с see-through» (у материала
  0x43 нет такого флага), «без `matrix.z · 0`».
- `fsin` в оракуле — Unicorn (sin хоста в double), не железный x87.
- Не проверено оракулом: подключение `BurstTyreCompression`/`BurstTyreSideForce` внутри
  `DoBurstAndSoftGroundRatios`/`ProcessWheel` порта (сравнивается функция, а не вызов в цикле
  физики) и `BurstTyreWheelAngle` внутри `VehicleWheelMatrix`.
- Сборки: ядро (`cmake --build build/headless --config Release`, цель `car_tyres_comparison`) и
  `SaUnreal Win64 Development` (`tools/build-game.ps1`) собраны без ошибок.
- Не проверено в игре: запуск пакета за кадром в этой сессии запрещён правами, поэтому сценарии
  `drive-seat` (баг 42, `-SaSeatLog`: водитель должен стоять на зеркальном переднем сиденье при
  любой скорости) и `shoot-tyre` (баг 45) не запускались. У `shoot-tyre` наклон камеры
  `-SaPedCameraPitch=14` подобран расчётом, не проверен: если строка `Tyres: greenwoo piece ...`
  не появится, подобрать наклон. Пакет для прогона на своём бинарнике готовит
  `tools\stage_worktree_package.ps1`.
