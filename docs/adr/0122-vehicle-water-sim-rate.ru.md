# ADR 0122: Машина в воде — оракул car_water и доля кадра при sim-rate

- **Статус:** принято
- **Дата:** 2026-11-25
- **Группа:** инструменты; отклонение от exe (только при sim-rate)

## Контекст

Баги 298–299: машина в воде ехала по дну, водитель не задыхался. В exe это
`CAutomobile::ProcessBuoyancy` (0x6A8C00) с веткой машины `cBuoyancy::ProcessBuoyancy`
(0x6C3EF0). Плавучесть убывает на `m · 8e−6` **за кадр** без шага времени: на 60 FPS машина
тонет и глохнет вдвое быстрее (HighFpsFixes `vehicleSinking`). Прежний оракул `vehicle`
выключал `cBuoyancy` («воды нет»).

## Решение

- Новый оракул `tools/prepare_car_water_oracle.py`: сцены `prepare_vehicle_oracle.py`, но с
  загруженной `water.dat` и работающим `cBuoyancy`; записывает и вызовы дыхания водителя,
  частицы и звук брызг. Сравнение — тот же `vehicle_physics_behavior` (строки `water`, `wet`).
- На 30 Гц — арифметика exe. При sim-rate убывание плавучести — доля кадра 30 FPS
  (`StepRate::PerFrame`), «импульс против четырёх кадров» в `CalcBuoyancyForce` — как у педа
  (HighFpsFixes `waterBuoyancy`, PedBuoyancy.cpp).

## Отвергнутые варианты

- Сверять только `cBuoyancy` отдельной функцией — не видно решения «тонет / не тонет»,
  взаимодействия с подвеской, дном и проходами столкновений.
- Оставить убывание за шаг при sim-rate — на 60 Гц машина глохла бы вдвое быстрее.

## Измеренный результат

24 сцены × 700 кадров совпадают побитово (16435 кадров под водой, 6700 с заглохшим
двигателем, 7612 частиц); 9 из 10 намеренных поломок пойманы. Поведение при sim-rate не
измерялось.

## Как вернуть поведение exe / выключить

Sim-rate выключен на 30 Гц (по умолчанию) — тогда ровно exe.

## Где код

- `Source/SaGameCore/Private/VehicleBuoyancy.cpp`, `Source/SaUnreal/Private/SaBootstrapVehicleWater.cpp`,
  `tools/prepare_car_water_oracle.py`, `tests/vehicle_physics_behavior.cpp`
- Заметка `docs/notes/vehicle-water.ru.md`
