# Машина в воде: плавучесть, затопление, дыхание водителя (VehicleBuoyancy)

Баги 298 (машина едет под водой) и 299 (в машине под водой не кончается воздух). Источник
истины — gta_sa.exe 1.0 US; gta-reversed — карта имён. Вода (`WaterLevel`), плавучесть лодок
(`BoatPhysics.cpp`) и педа (`PedBuoyancy.cpp`) уже были перенесены.

## Что перенесено

| Функция exe | Адрес | Где в порту | Как сверено |
| --- | --- | --- | --- |
| `CAutomobile::ProcessBuoyancy` | 0x6A8C00 | `vehphys::AutomobileProcessBuoyancy` (VehicleBuoyancy.cpp) | оракул `car_water`, побитово |
| `cBuoyancy::ProcessBuoyancy`, ветка машины | 0x6C3EF0 | `ProcessBuoyancy` там же | оракул |
| `cBuoyancy::PreCalcSetup` (Leviathan, Skimmer, вертолёты) | 0x6C2B90 | `PreCalcSetup` | дизассемблер; оракул — только машины |
| `cBuoyancy::SimpleCalcBuoyancy`, `FindWaterLevel`, `SimpleSumBuoyancyData`, `CalcBuoyancyForce` | 0x6C3B00, 0x6C2810, 0x6C2970, 0x6C2750 | там же | оракул |
| `cBuoyancy::AddSplashParticles` (частицы машины) | 0x6C34E0 | `AddSplashParticles` → `VehiclePhysicsWorld::waterSplashes`; хост — `g_fx.m_WaterSplash` | оракул (позиции и скорости частиц) |
| `CAutomobile::ProcessControl`: «ушла под воду в этом кадре» → `ResetPlayerBreath` | 0x6B21D6 | `VehicleWaterOccupants::resetBreath`, `sa::ResetPlayerBreath` (0x60A8A0) | оракул (вызовы) |
| то же: водитель и пассажиры тонущей машины | 0x6A90CD..0x6A9660 | `VehicleWaterOccupant` (действие на педа), хост `StepVehicleWater` | оракул (вызовы `HandlePlayerBreath` водителя-игрока) |
| `CPlayerPed::ProcessControl`, восполнение дыхания | 0x60EA90 | `sa::RefillPlayerBreath` (и на ногах, и в машине) | дизассемблер |
| `CHud::DrawPlayerInfo`: полоса дыхания в тонущей машине | 0x58F078 | `HudInputs::inDrowningVehicle` | дизассемблер |

## Как это работает (по exe)

- Каждый кадр `CAutomobile::ProcessControl` после `CPhysical::ProcessControl` зовёт
  `ProcessBuoyancy` (у Skimmer — `ProcessBoatControl`). Сначала `rand()`, результат выброшен.
- Вода под центром есть → 3×3 точки коробки столкновений проверяются по уровню воды; погружение
  = сумма глубин / (9 · высота коробки); сила = погружение · `m_fBuoyancyConstant` · ts; если
  импульс вниз `m·vz` больше 4 · силы, сила — `max(0, сила − m·vz)`. Вдоль рёбер, у которых обе
  точки между серединой и верхом коробки, — брызги (по 2 частицы на метр ребра) и
  `ReportWaterSplash`.
- `lift = сила / (max(0.01, ts) · m · 0.008)`; если `m · 0.008 > плавучести`, ещё
  `(m·0.008 / плавучесть) · lift · 1.05`. Скорости гасятся `pow(max(0.5, 1 − lift·0.05), ts)`.
- Тонет: `lift ≥ 1`, или `lift > 0.6` и хоть одно колесо не касается земли. Тогда
  `bIsDrowning`, `bSubmergedInWater`, `vz ≥ −0.1`; плавучесть убывает на `m · 8e−6` за кадр
  до `0.0064 · m`; меньше `0.008 · m` — двигатель глохнет (`bEngineOn = false`), а
  `ProcessControlInputs` при заглохшем и тонущем двигателе обнуляет газ (0x6ADA6C) — машину
  нельзя вести под водой. Из воды — плавучесть сразу возвращается к значению из handling.
- Пед в тонущей машине получает `bTouchingWater`; игрок — `HandlePlayerBreath(true, 1)`
  (воздух убывает на ts за кадр, на нуле урон утопления), не-игрок — `CEventDamage`
  утопления, если машина не `bWaterTight`. Квадроцикл без колёс на земле сбрасывает седоков
  (`CEventKnockOffBike`). Машина впервые ушла под воду → `ResetPlayerBreath` (полные лёгкие).
- Пока `HandlePlayerBreath` зовётся каждый кадр, восполнение в `CPlayerPed::ProcessControl`
  не срабатывает (флаг `m_bRequireHandleBreath`).

## Хост (SaBootstrapVehicleWater.cpp)

`StepVehicleWater` после шага машины игрока (и машин скриптов): восполнение дыхания, сброс
лёгких, `HandlePlayerBreath`, урон утопления в машине (как `PedIntelligence::ReceiveWaterEvents`
на ногах), частицы брызг в `prt_watersplash`, однократные логи неперенесённого. Лог
`VehicleWater: the car goes under at ...`; `-SaVehicleWaterLog` — строка в секунду, пока игрок в
машине (позиция, уровень воды, касание, затопление, двигатель, плавучесть, дыхание, здоровье).
Вода теперь задаётся и машинам скриптов.

Сценарий `car-beach-sink`: greenwoo с пляжа Санта-Марии (300, −1850) едет на юг в море. С пирса
(387.6, −1900 и −1922) машина застревает на его конструкции и до воды не доходит, поэтому старт
перенесён на пляж.

## Не перенесено (логируется один раз)

- `CBike::ProcessBuoyancy` (0x6B5FB0): мотоциклы и BMX воду не замечают.
- Skimmer: `CVehicle::ProcessBoatControl` из `CAutomobile::ProcessControl` (0x6B21AE) — держится
  вне воды (счётчик `unportedPaths`).
- `BlowUpCar` самолёта, упавшего в воду быстрее 1 (`VehicleWaterOccupants::blowUp`).
- Урон утопления пассажиров-NPC и водителей машин без игрока; `CEventKnockOffBike` квадроцикла.
- Смерть игрока в машине (`CTaskComplexDieInCar` игрока): здоровье падает до нуля, дальше лог.
- `AudioEngine.ReportWaterSplash` машины (звук брызг).
- Дым выхлопа под водой и прочие эффекты `CAutomobile::PreRender`, читающие воду.

## Отличия от exe

- При sim-rate (не 30 Гц): убывание плавучести за кадр берётся долей кадра 30 FPS
  (`StepRate::PerFrame`, HighFpsFixes `vehicleSinking`), «импульс против четырёх кадров» — как у
  педа (HighFpsFixes `waterBuoyancy`). На 30 Гц — арифметика exe (ADR 0122).
- `rand()` в брызгах при отсутствии `VehiclePhysicsWorld::random` даёт 0 (как в оракуле).

## Найдено попутно

Управление машиной в воздухе (0x6B4E42, `ProcessAI`) считало момент как `(ts · вес) · руль`,
а exe — `(ts · руль) · вес` (0x6B4FED, 0x6B508D, 0x6B515B): расхождение в 1 ulp. Сцены в воде
(колёса без опоры) его вскрыли; исправлено, прежний оракул `vehicle` проходит.

## Что проверено

- Оракул `tools/prepare_car_water_oracle.py` (CMake `SA_CAR_WATER_EXE`, `SA_CAR_WATER_CONTENT`,
  тест `car_water_executable_comparison`): 24 сцены × 700 кадров у берегов ЛС и СФ, 6 машин,
  с волнами; полная `CAutomobile::ProcessControl` с настоящим `cBuoyancy`, проходы столкновений
  и PreRender. Совпадает побитово: состояние машины каждый кадр, вызовы `HandlePlayerBreath` и
  `ResetPlayerBreath`, частицы брызг (7612) и вызовы `ReportWaterSplash`. 16435 кадров под
  водой, 6700 с заглохшим двигателем.
- Прежний оракул `vehicle` (80 сцен × 200 кадров) проходит после правки управления в воздухе.
- Намеренные поломки: поймано 9 из 10 (пропущена `ratio >= 0.99` вместо `== 1` в «колесо не
  касается»: колёса в сценах либо полностью в воздухе, либо стоят на дне).
- Сборка Unreal (SaUnreal Win64 Development) и пакет ветки; сценарий `car-beach-sink` вне экрана:
  машина уходит под воду у (300, −1904), за ~13 с плавучесть падает с 18.29 до 12.49, двигатель
  глохнет, машина ложится на дно (z ≈ −1.5), дыхание 1150 → 0, затем здоровье 100 → 0 (смерть в
  машине — только лог). Сценарии `drive` и `swim-dive` проходят.
- Не проверено: вид брызг и полоса дыхания в игре (кадры не снимались);
  вертолёты, самолёты, Leviathan, Sea Sparrow, Vortex и чит CARS_ON_WATER — только по
  дизассемблеру, оракул гоняет обычные машины.
