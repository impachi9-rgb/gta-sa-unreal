# Другие классы транспорта (ветка agent/vehicles-other)

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`); gta-reversed `afbc26d7…` —
карта имён. Ядро работает в осях GTA, на шаге 30 Гц (`docs/notes/fixed-step.ru.md`).
Мотоциклы (CBike/CBmx) — отдельная ветка `agent/bikes`, здесь не трогаются.

## Сделано: лодки (CBoat)

`VehiclePhysicsState::kind` (`VehicleKind::Boat`) выбирает в `VehiclePhysicsWorld` путь
лодки; `MakeBoat` — конструктор (0x6F2940): масса, половина turn mass, упругость 0.1,
сопротивление воздуха как у машины, `bTouchingWater`/`bSubmergedInWater`, флаги лодки 7,
`m_PrevVolume` 7, `m_LockedHeading` −10000 в виде exe (0xC61C3FF6). Линий подвески нет.

| Функция exe | Адрес | Порт |
| --- | --- | --- |
| `CBoat::ProcessControl`, физическая часть | 0x6F1770 | `BoatProcessControl` (BoatPhysics.cpp) |
| `CBoat::ProcessControlInputs` | 0x6F0A10 | клавиатурный руль, газ/тормоз |
| `CVehicle::ProcessBoatControl` | 0x6DBCE0 | без веток Skimmer |
| `CVehicle::ApplyBoatWaterResistance` | 0x6D2740 | |
| `cBuoyancy::ProcessBuoyancyBoat`, `PreCalcSetup`, `FindWaterLevelNorm`, `SimpleSumBuoyancyData` | 0x6C3030, 0x6C2B90, 0x6C28C0, 0x6C2970 | ветка лодок |
| `CPhysical::ProcessEntityCollision` | 0x546D00 | лодка вместо `CAutomobile::ProcessEntityCollision` |
| Трение лодки в отклике на здания | 0x54CB12, 0x54CB5B | нет трения при normal.z ≤ 0.6 и о поверхность 43, втрое на Loose/Sand |

Места, где exe отличается от gta-reversed (порт следует exe):

- точки буя идут не `min + c·i`, а накоплением `x += c` (и `y`), поэтому биты другие;
- самая длинная полуось нормированного смещения записывается ровно 1.0;
- предел аквапланирования — `ts·limit·mass·0.008`, не `/125`;
- силы двигателя и сноса умножаются покомпонентно по цепочке (`depth`, газ, 40,
  ускорение, масса; `depth`, затем `ts`), а не через одно скалярное произведение;
- волна: `(int16)_ftol((immersion − prev)·10000)`; подъём ограничен сравнением
  `lift + v.z > brakeDeceleration`;
- флаг `bIsDrowning` ставится только для перевёрнутой стоящей лодки, иначе снимается
  (у gta-reversed снимается всегда);
- синус/косинус руля — x87 `fsin`/`fcos` (порт: `std::sin` в double → float).

Хосту: `BoatPhysicsState::hitWaveVolume` (звук AE_BOAT_HIT_WAVE), `addWakePoint`
(`CBoat::AddWakePoint`), `driverDrowning` (`HandlePlayerBreath` водителя) — пока
ничего из этого хост не делает.

## Хост

- `SaLoadVehicleModel` читает `vehicleType == "boat"` (колёс нет); `ASaVehicle::Spawn`
  строит `MakeBoat` с `HandlingDataMgr::GetBoatPointer`. Каждый шаг хост даёт миру
  `CWaterLevel` уровня (`Water`) и волны погоды (`wavyness`, `sunGlare`, время шага).
- `-SaVehicle=dinghy -SaVehicleAt=x,y,heading` ставит лодку на воду (`GetWaterLevelNoWaves`
  + 0.5 м), `-SaDrive`/`-SaVehicleRoute` — игрок за рулём, камера — существующая
  `Process_FollowCar_SA` (ветка лодок у неё не перенесена отдельно).
- Проверено offscreen (уровень `/Game/Maps/WorldStream` из пакета ветки стриминга,
  `-SaNoScripts`, маршрут `build/boat.route`: газ 4 с, газ с рулём влево 2 с, газ 3 с,
  стоп): Dinghy у пляжа Санта-Мария держится на воде (z ≈ −0.2, качается на волнах),
  разгоняется, поворачивает влево, после газа дрейфует; на снимке CJ сидит в лодке,
  камера сзади. Тёмное небо на снимке — от чужого пакета, не от лодки.

## Проверки

- `vehicles_other_behavior` (всегда): лодка на синтетической воде всплывает и
  успокаивается, газ разгоняет вперёд, руль поворачивает, вне воды лодка падает.
- `boat_physics_executable_comparison` (CMake `SA_VEHICLES_OTHER_EXE` +
  `SA_VEHICLES_OTHER_CONTENT`): `tools/prepare_boat_oracle.py` гоняет в Unicorn
  исходные `CBoat::ProcessControl`, `ProcessCollision`, `ProcessShift` с водой игрока
  (оригинальный загрузчик `water.dat`; волнам нужна таблица синусов
  `CMaths::InitMathsTables`), десятью лодками и зданиями карты; волны — по часам, сдвигу
  и `wavyness` сцены. Состояние сравнивается побитно после каждого кадра **до первого
  столкновения лодки** (запись столкновения в состоянии exe). Прогон с `--piers`
  (40 сцен × 300 кадров): 7268 кадров совпали, 19 сцен остановлены на столкновении,
  расхождений до столкновения нет.

## Не сделано (осталось)

- **Столкновения лодки со зданиями не побитовые.** После первого контакта скорость
  расходится в младших битах уже в первом проходе `ProcessCollision`: точки контакта,
  принятые точки и трение совпадают, отличается итоговая скорость. Следующий шаг —
  трассировать `ApplyCollisionAlt` (0x544D50) и `SpecialEntityCalcCollisionSteps`
  (0x6D0E90) для `m_nVehicleType` 5 (`SA_VEHICLE_TRACE=scene:frame` и `--trace`
  оракула печатают стадии).
- Skimmer (ветки 0x1CC в `ProcessBoatControl`, `FlyingControl` гидроплана), `bLockedToXY`
  (якорь) вне игрока, урон AI-лодок, огонь/взрыв, следы (`AddWakePoint`), брызги.
- Звук лодки: в портированном `AudioVehicleEntity` нет ветки лодок (тип 3); хост
  вызывает автомобильный путь.
- Посадка/высадка: идёт автомобильный путь (`CarEnterExit` по смещению двери группы 88),
  прыжка в лодку (`ANIM_GROUP` лодок) нет; не проверено в игре.
- **Авиация не начата**: CHeli и CPlane (`CVehicle::FlyingControl` 0x6D85F0, роторы,
  пропеллеры, шасси), а также CMonsterTruck и CQuadBike — `VehicleKind` готов к ним, но
  кода нет.
