# Квадроцикл (CQuadBike)

Баг 218 (чит Quad, AKJJYGLC / FOURWHEELFUN, строка 85). До этого `vehicleType "quad"` хост не
загружал вовсе: ни чит, ни скрипты, ни трафик квадроцикл не создавали.

Файлы: ядро `Source/SaGameCore/Public/VehiclePhysics.h` (`QuadBikeFields`, `MakeQuadBike`,
`VehicleFrameInput::useMouse3rdPerson/mouseX`), `Private/VehiclePhysicsControl.cpp` (`QuadStabilise`,
`QuadProcessControlInputs`, `QuadProcessAI`); хост `SaVehicleContent.*` (`Quad`), `SaVehicle.cpp`
(строка байка, подтип 2 в физике и повреждениях), подтип 2 для дверей (`SaBootstrapCarJack.cpp`),
камеры (`SaBootstrapVehicle.cpp`) и `InflictDamage`; чит `SaBootstrapCheats.cpp`. Оракул —
`tools/prepare_vehicle_oracle.py --quad-scenes`, сравнение — `tests/vehicle_physics_behavior.cpp`.

## Как в exe

| Что | Адрес |
|---|---|
| `CQuadBike::CQuadBike` | 0x6CE370 |
| `CQuadBike::ProcessControl` | 0x6CDCC0 |
| `CQuadBike::ProcessControlInputs` | 0x6CE020 |
| `CQuadBike::ProcessAI` | 0x6CE460 |
| `CQuadBike::PreRender` | 0x6CEAD0 |
| `CQuadBike::ProcessDrivingAnims`, `GetRideAnimData` | 0x6CE280, 0x6CDC90 |
| vtable | 0x871AE8 |
| строки байков `cHandlingDataMgr` (по id управляемости модели) | 0xC3491C + 0x40 × id |

- **Конструктор**: `CAutomobile`, затем `m_pHandling` (+0x988) — строка байка того же id, что и
  строка машины (у QUAD это 170 = `QUADBIKE`), `m_nVehicleSubType` = 2, `CRideAnimData`
  очищен, группа анимаций 10, +0x9A8 = 1.0, `m_fSteerAngle` = 0, повторный
  `SetupSuspensionLines` (даёт те же линии, в порте не повторяется).
- **ProcessControl** перед `CAutomobile::ProcessControl`, только для `STATUS_PLAYER` (и статика
  0x8D3450 = 1, которую никто не пишет): скорость вращения в осях квадроцикла гасится по осям
  right и forward, как у байка. Обе передние подвески свободны (1.0) — «вилли»: вес 0.995, удержание
  `0.995 − min(|WheelieAng − fwd.z|·0.25, 0.07)` при задних колёсах на земле и носе вверх, иначе
  0.995. `m_fWheelCounts` обоих задних = 1 — «стоппи»: при носе вниз
  `(min(|StoppieAng − fwd.z|·0.3, 0.1) + 0.9)·0.995`. Без этого вес 0.5, удержание 0.995. Тангаж:
  0.995 / (y²·1 + 1). Степени времени шага: первая хранится в float, вторая остаётся на стеке x87
  (как у байка, `MulPow`).
- **ProcessControlInputs**: после автомобильного — наклон седока `+0x99C` идёт к
  `−GetSteeringUpDown/128` на 0.2 разрыва за шаг, в пределах −1..1, 0 при `DisablePlayerControls`.
  Ветка мыши (`m_bEnableMouseSteering` 0xC1CC02, по умолчанию выключено) не перенесена — у машин
  порта управления мышью нет.
- **ProcessAI**, игрок: центр масс из строки машины; если водитель выходит / его вытаскивают /
  арестовывают — ручник, тормоз 1, газ 0 и выход. Иначе `ProcessControlInputs` (виртуальный, т.е.
  квадроцикла), затем толчок седока: наклон назад при `dot(turnSpeed, right) < LeanBakCOM`
  (в воздухе `turnMass·lean·0.0015`, на земле без тормоза и ручника
  `LeanBakForce·turnMass·lean·min(|v|, 0.1)`), наклон вперёд при `dot > −LeanFwdCOM` (на земле —
  только с тормозом, `LeanFwdForce`). Сила `up·−(ts·torque)` в точке `centreOfMass + forward`
  (центр масс в осях модели — как у автомобиля exe). Все четыре подвески свободны — руль крутит
  квадроцикл (с ручником вокруг up, без газа вокруг forward), при мыши-камере и руле < 0.05 —
  движение мыши (0xB73424 × 0.01, в пределах ±1.5). В конце `m_fAnimLean` тянется к
  `FullAnimLean·steerAngle / (SteeringLock·0.0174533)` со степенью `DesLean^ts`,
  `DoDriveByShootings`, при `CARS_ON_WATER` — `DoHoverSuspensionRatios`.
  У `CAutomobile::ProcessAI` для игрока есть то, чего у квадроцикла нет: центр масс PerfectHandling,
  баланс по `m_nCarLess3WheelCounter`, свой контроль в воздухе и `DoSoftGroundResistance`.
- Статус не игрока — `CAutomobile::ProcessAI` (трафик и машины скриптов как у автомобиля).

## Что перенесено

`ProcessControl`, `ProcessControlInputs` (без мыши), `ProcessAI` (кроме названного ниже),
поля конструктора. Хост загружает модели `quad` (QUAD 471 и любые с этим типом), даёт им строку
байка и подтип 2 в физике, дверях (`CarDoorVehicle`), камере и повреждениях
(`CarDamageState::subType`: ветка сброса седока у квадроцикла в `CarDamage.cpp` уже была и
считается непереносом). Чит Quad создаёт квадроцикл, как вертолёт и самолёт, через
`ScriptSpawnCar`.

## Не перенесено

- `ProcessDrivingAnims` / `GetRideAnimData` (наклон седока в анимации) и `PreRender` (поворот
  руля `+0x9A0`, задний мост через `SetTransmissionRotation`): седок сидит позой группы анимаций
  модели, руль не поворачивается. `m_fAnimLean` считается и сверяется, но не рисуется.
- `DoHoverSuspensionRatios` (0x6A45C0) при CarsOnWater: считается в `unportedPaths`.
- Мышь: хост не подаёт `mouseX` (0), поэтому руль в воздухе только с клавиш. С нулевым движением
  мыши результат совпадает с exe при любом `m_bUseMouse3rdPerson`.
- Сброс седока при ударе (`CBike::DamageKnockOffRider` для подтипа 2) — как и раньше.

## Отклонений нет

## Проверено

- Оракул: `prepare_vehicle_oracle.py --scenes 0 --cheat-scenes 0 --fly-scenes 0 --quad-scenes 16`
  — 16 сцен по 200 кадров (8 сцен `lean`: газ, тормоз и наклон ±128 по очереди), exe
  `CQuadBike::ProcessControl` по vtable квадроцикла; сравнивается всё состояние автомобиля плюс
  `m_fAnimLean` и наклон. Совпадение полное: 16 сцен, 3200 кадров (294 в воздухе), 0 расхождений.
  Шесть нарочных поломок, поймано пять: шаг наклона 0.25, толчок вперёд без тормоза, точка
  толчка в повёрнутом центре масс, степень тангажа, округлённая во float, вес «вилли» 0.5.
  **Не поймана** граница «стоппи» 0.1 → 0.11: ветка с `m_fWheelCounts` задних колёс = 1 и
  отклонением больше 0.33 в сценах не встречается — сцены для неё нужны отдельно.
- Тест `vehicle_physics_behavior` (`QuadBehaviour`): шаг наклона 0.2, предел −1, сброс при
  отключённом управлении, наклон назад поднимает нос сильнее, выход водителя, у машины поля
  квадроцикла не меняются.
- Сценарии `cheat-quad-weapons-weather` и `quad-drive` (logic, nogpu) записаны, **не запускались**.
- Unreal: `SaUnreal Win64 Development` собран (`toolsuild_branch.ps1`, 701db7c). Редактор (ядро как
  DLL) не собирался, только `sa_core_dll_interface_check`. Игра не запускалась.
