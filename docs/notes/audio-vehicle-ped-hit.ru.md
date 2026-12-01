# Звук удара машины о пешехода (баг 40)

Источник — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), Ghidra-анализ (`sa-exe`) и дизассемблер; gta-reversed —
только карта имён (`AE_PED_CRUNCH` и т. д.). Код gta-reversed не переносился.

## Что звучит в exe

`CPed::KillPedWithCar` (0x5F0360) при `CLocalisation::KnockDownPeds` вызывает
`CAEVehicleAudioEntity::AddAudioEvent` (0x4F6420) **машины** (`vehicle + 0x138`), не педа:

| Событие | Где в KillPedWithCar | Когда |
| --- | --- | --- |
| 0x77 `AE_PED_CRUNCH` | 0x5F0BBA → вызов 0x5F0BC2 | переезд / сильный удар (тяжёлая ветка) |
| 0x7A `AE_PED_BOUNCE` | 0x5F0B5B → тот же вызов | пед брошен на капот |
| 0x79 `AE_PED_KNOCK_DOWN` | 0x5F1104 → вызов 0x5F110C | лёгкий удар |

Выбор события уже был в ядре (`CarHitEffects::vehicleAudio`, `CarHitsPed.cpp`), но хост его не озвучивал — отсюда
баг 40.

`CAEVehicleAudioEntity::AddAudioEvent` для этих событий (ветки 0x4F68CA, 0x4F6B35, 0x4F69C6, 0x4F6C10 по таблицам
0x4F751C / 0x4F74C4):

- общий шлюз функции: банки 138/19 (VEHICLE_GEN), 39/2 (столкновения), 27/3 (попадания пуль) загружены, иначе ничего;
- громкость: байт строки события EventVol.dat (`FILD`, сохранён как float), минус 3.0 (0x858B3C) для типа звука
  машины 1 (мотоцикл) и минус 6.0 (0x858B44) для типа 2 (BMX); тип — `tVehicleAudioSettings` (+0x80);
- банк 39/2 спрашивается ещё раз; нет — ничего;
- все звуки слота 2 (банк столкновений): затухание 1.5, разброс скорости `0x3D75C290` (0.060000002, не 0.06f),
  флаги 0x20 (`START_PERCENTAGE` — позиция старта в процентах), без `RegisterWithPhysicalEntity`, в точке машины;
- 0x77: звук 0x1D; если звук события 0x77 этой сущности ещё играет — скорость 0.8 и старт с 40 %, иначе 0.94 и с 0;
- 0x78 `AE_PED_DRIVE_OVER` (KillPedWithCar его не поднимает): звук `GetRandomNumberInRange(0x2F, 0x31)`, скорость 1,
  событие звука записано как 0x79 (так в exe);
- 0x79 / 0x7A: звук 0x21 / 0x1F на 2.0 дБ (0x858CA0) тише, с начала, затем `GetRandomNumberInRange(0x14, 0x1C)`
  («хруст») со старта 55 % / 25 %; первый `RequestNewSound` (его разброс скорости тянет `rand()`) идёт раньше
  случайного номера второго.

`CPed::Say` в KillPedWithCar (контексты 0x156, 0x158, 0x159) — речь педа, не этот звук; в ядре уже есть
(`CarHitEffects::said`), хост отдаёт её в `PedDamage.said` / `Damage.said` как раньше.

## Файлы

- Ядро: `Source/SaGameCore/Public/AudioVehiclePedHit.h`, `Private/AudioVehiclePedHit.cpp`
  (`AudioPlanVehiclePedHitEvent`, `AudioVehiclePedHitEvent`, `AudioVehiclePedHitEntity`); `AudioVehicleEntity::AddAudioEvent`
  (`AudioVehicle.cpp`) передаёт 0x77..0x7A туда же.
- Оракул: `tools/prepare_vehicle_ped_hit_audio_oracle.py` → `tests/vehicle_ped_hit_audio_comparison.cpp`, CMake
  `SA_VEHICLE_PED_HIT_AUDIO_EXE` (`cmake/Audio.cmake`); порча — `tests/data/vehicle_ped_hit_audio_mutations.json`.
- Хост: `ReportCarHit` (`SaBootstrapCarHitsPed.cpp`) — для каждого события `Effects.vehicleAudio` вызывает
  `FSaAudio::VehiclePedHitAudio` (`SaAudio.h/.cpp`). У машины игрока (у неё есть `AudioVehicleEntity`) — её сущность; у
  машины без сущности (трафик) создаётся `AudioVehiclePedHitEntity` (тип звука модели и позиция), живёт 5 с после
  последнего события.
- Лог (`LogSaAudio`): `Audio: player's|traffic vehicle (model N) event 0x77 (ped crunch): 1 sounds at x, y, z.`
- Сценарий `car-hits-ped-sounds` в `tools/scenarios.json` (пустой Greenwood катится на CJ, как в проверке
  `car-hits-ped.ru.md`).

## Не перенесено / отклонения

- `CTaskSimpleKillPedWithCar::ProcessPed` (0x6564A0) тоже поднимает 0x77 (0x65668E, 0x656895) — задачи в порте нет.
- Машина трафика в exe держит полную `CAEVehicleAudioEntity` с рождения; в порте у трафика нет звука двигателя, и
  для этих событий берётся урезанная сущность. Результат тот же: звуки этих событий не обновляются сущностью
  (без `REQUEST_UPDATES`) и не привязаны к машине; отличие только в том, что «ещё играет ли 0x77» считается для
  урезанной сущности, которая исчезает через 5 с без событий (звук короче).
- Прочие события `AddAudioEvent` машины (шины, гидравлика, сирены, …) по-прежнему не перенесены.
- Мотоцикл/лодка: сам удар педа ими в порте не перенесён (`car-hits-ped.ru.md`), поэтому смещения −3/−6 дБ в игре пока
  не встречаются; в оракуле проверены.

## Проверено

- Оракул (Unicorn, сам exe: `AddAudioEvent` 0x4F6420 и `CAESound::Initialise` 0x4EFE50 выполняются как есть,
  записываются `IsSoundBankLoaded`, `AreSoundsOfThisEventPlayingForThisEntity`, `GetRandomNumberInRange`,
  `RequestNewSound` с полным состоянием звука и порядок случайных чисел и запросов): события 0x76..0x7B, типы звука
  −1..11, все 8 сочетаний банков шлюза, повторный ответ банка столкновений, 0x77 играет / нет, три набора громкостей
  EventVol — 11 232 случая, 702 звука: **0 расхождений** (fixture sha256 `37645c55…7e10`).
- Порча (`tools/mutation_check.py`, 16 правок): поймано 16 из 16 — шлюз банков, повторный вопрос о банке
  столкновений, смещения мотоцикла/BMX, −2 дБ первого звука, затухание 1.5, разброс 0.060000002 против 0.06f,
  скорость и старт повторного хруста, событие 0x78, звук и старт броска на капот, диапазон хруста, флаг процента
  старта, запрос звуков, ветка 0x78.
- Сборка ядра (`build/headless` Release), сборка `SaUnreal Win64 Development`.

## Не проверено

- Игра не запускалась: ни сценарий `car-hits-ped-sounds`, ни звук на слух, ни сравнение с оригиналом.
