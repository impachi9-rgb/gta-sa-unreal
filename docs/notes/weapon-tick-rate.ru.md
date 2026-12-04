# Частота оружия: шаг игрока с оружием подшагами 500 Гц, ходьба с прицелом на 100 Гц

Ветка `claude/weapon-tickrate-0962ff`. Просьба владельца: оружие в руках должно ощущаться как в
SA-MP на 95–100 FPS (стрейф с прицелом влево-вправо: резкие рывки и быстрая смена направления), а
стрельба, прицеливание и перезарядка — как в SA-MP с плагином на ~500 Гц. Отклонение от exe,
явное, включено по умолчанию; ADR `docs/adr/0223-weapon-tick-rate.ru.md`.

## Почему поведение оружия в exe зависит от FPS

`CTimer::UpdateVariables` (0x5618D0): `ms_fTimeStep = мс кадра · 0.05f` (FMUL 0x858C28), в пределах
0.01..3; `m_snTimeInMilliseconds += (uint32)мс`. Кадр в 10, 2 и 1 мс даёт ровно 0.5 (0x3F000000),
0.1f (0x3DCCCCCD) и 0.05f (0x3D4CCCCD) — совпадает с `50/Гц` во float, проверено оракулом.

Ходьба с прицелом (`CTaskSimplePlayerOnFoot::PlayerControlZeldaWeapon` →
`CTaskSimpleUseGun::ControlGunMove` 0x61E0C0, `SetMoveAnim` 0x61E3F0):

- `ControlGunMove` двигает `m_vecMoveCommand` к стику не больше чем на `ms_fTimeStep · 0.07`
  (0x858CA8) за кадр;
- `SetMoveAnim` обнуляет вектор, если `|x| + |y| < 0.1`.

За первый кадр вектор вырастает на `ts · 0.07`; это ≥ 0.1 только при `ts ≥ 1.43`, то есть ниже
~35 FPS. **Чистый exe выше ~35 FPS ходить с прицелом не может** (вектор сбрасывается каждый кадр):
оракул подтверждает это на 60, 100, 500 и 1000 FPS (`maxMove == 0`). На 30 FPS — 0.117 за кадр,
до 1 за 9 кадров (300 мс), разворот 1 → −1 за ~600 мс.

Прочее оружие (таймеры `CWeapon`, `CTaskSimpleUseGun::ProcessPed`, анимации прицела и отдачи,
`m_nLastShotTime`) считает время через `ms_fTimeStep` и `m_snTimeInMilliseconds`, но опрос ввода,
смена команды и проверки «время прошло» выполняются раз в кадр, поэтому их шаг — длительность
кадра: на 30 FPS 33 мс, на 500 FPS 2 мс.

## SA-MP 0.3.7 R1 (`%SA_REFS_DIR%\samp-clients\R1-1\samp.dll`)

- Патчит операнд FLD в `ControlGunMove` (0x61E0C2) на свой float 0x10101758.
- Пишет туда `3 · ts` (0x1009B6A0: FMUL 3.0 из 0x100D3E98).
- Хук вызова 0x561C58 (`CTimer::Update` → `UpdateVariables`) через 0x100A0180 → 0x1009D170: раз
  в 250 мс ставит `ms_fTimeStep = 50 / средний FPS` и пересчитывает `3 · ts`.

Итог на 100 FPS: 0.105 за кадр, 0 → 1 за 10 кадров (100 мс), разворот 1 → −1 за ~200 мс — это и есть
«резкий» стрейф SA-MP. Выше ~105 FPS ходьба с прицелом в SA-MP снова ломается (`3 · ts · 0.07 < 0.1`).

## ModernTick v1.0.5 (`ModernTickBySoftikInquisitor.asi`, только статический анализ)

Не загружался и не запускался; строки, импорты и дизассемблирование Capstone, в репозиторий не
копировался. Имена — gtasa-pc-matching.

- Настройки: `enabled=1`, `sim_hz=500` (200..1000), `render_fps`; текст INI по-русски.
- Каждый подтакт: `CTimer::Update` + `CGame::Process` (вызов из `Idle` 0x53E981) +
  `CAudioEngine::Service`. Хуки: вызов `Idle` из `AppEventHandler` 0x53ECBD, вызов 0x53C077, вызов
  `CTimer::Update` → `UpdateVariables` 0x561C58 (обработчик 0x10003200 цепляет хук SA-MP).
- На подтактах пропускает подготовку кадра в `CGame::Process`: 0x53BFAE `CSprite2d::InitPerFrame`,
  0x53BFB3 `CFont::InitPerFrame`, 0x53BFEC `CSkidmarks::Update`, 0x53C077 `CCranes::UpdateCranes`,
  0x53C136 `CCoronas::DoSunAndMoon`, 0x53C13B `CCoronas::Update`, 0x53C159 `CPlantMgr::Update`,
  0x53C1AB `CStencilShadows::Process`, 0x53C23A `CWaterLevel::PreRenderWater`.
- Проверяет NOP-ы в `CPad::UpdateMouse` 0x53F417 (DInput8_GetMouseState) и `CPad::UpdatePads`
  0x541DF5 (`AffectPadFromKeyBoard`).
- Оборачивает вызовы `CPad::DuckJustDown`, `GetSprint`, `JumpJustDown` в
  `CTaskSimplePlayerOnFoot::PlayerControlDucked` (0x687FFA, 0x688009, 0x688018): «только что
  нажато» не срабатывает на каждом подтакте.
- Проверяет слот vtable `CTaskSimpleDuck::ProcessPed` ([0x870BE0] == 0x694390).
- Условие: игра идёт (`gGameState` 9), не пауза, не катсцена, окно в фокусе, нет затемнения
  (`GetScreenFadeStatus`), игрок жив и пешком (`FindPlayerPed`, `PlayerInFocus` 0xB7CD74).
- После подтактов: у игрока `UpdateRwMatrix`, `UpdateRwFrame`, флаг 0x400 в +0x474,
  `UpdateRpHAnim`, `CPedIntelligence::ProcessAfterPreRender`.
- На время подтактов выключает `CStreaming::ms_bEnableRequestListPurge`; `timeBeginPeriod`,
  ожидающие таймеры.
- Не выяснено: как его хук 0x561C58 кормит усреднение FPS SA-MP (от этого зависит, какой `3 · ts`
  ходьба с прицелом получает на 500 Гц).

То есть ModernTick гоняет весь `CGame::Process` на 500 Гц, пока игрок пешком; ходьба с прицелом
при этом по формуле SA-MP сломалась бы — пользователь помнит её «как на 100 FPS», поэтому
порт отделяет её частоту.

## Что сделано

Ядро, `Source/SaGameCore/Public/WeaponTickRate.h`, `Private/WeaponTickRate.cpp`:

- `ExeFrameTimeStep(мс)` — `UpdateVariables` 0x5618D0 для кадра ровно в `мс`;
  `ExeRateTimeStep(Гц)`.
- `GunMoveTimeStep(ts, samp)` — шаг `ControlGunMove`: свой или SA-MP `3 · ts`.
- `NormalisedWeaponTick` — частоты из делителей 1000 (40, 50, 100, 125, 200, 250, 500, 1000),
  кадр ходьбы — целое число подшагов, ходьба не чаще подшагов.
- `WeaponSubStepClock::Plan` — подшаги фиксированного шага: каждый ровно `1000/Гц` мс, конец не
  позже конца шага (игрок отстаёт от часов мира меньше чем на подшаг), `moveTick` на подшаге,
  закрывающем кадр ходьбы. Доля кадра 30 FPS (`StepRate`, docs/notes/sim-rate.ru.md): `frames =
  30/Гц`, событие кадра 30 FPS — первому подшагу, усечённые мс кадра делятся между подшагами;
  шаг без подшагов передаёт их следующему. Скачок часов оставляет последние 64 подшага, часы назад
  начинают заново.
- `UseGunInputs::moveTick` / `moveTimeStep`: `SetMoveAnim` (вызов из `ProcessPed`) только на
  тиках ходьбы и с их шагом (смешивание `GunMove_*` и стойки), порог 0.1 — как в exe (`rate` в
  подшагах выключен: каждый подшаг — кадр exe).

Хост, `Source/SaUnreal/Private/SaBootstrapWeaponTick.cpp`:

- `StepPlayerOnFoot` вместо `UpdatePed` в шаге: если `WeaponTickWanted` (включено, пешком, не
  в машине и не садится, не повтор трассы, не пауза, масштаб времени 1, не умирает, в руках
  огнестрел или ещё идёт задача оружия), `UpdatePed` выполняется для каждого подшага с
  `CTimer` подшага (`timeInMilliseconds`, `previous`, `timeStep`, `oldTimeStep`) и его `Rate`;
  потом `CTimer` и `Rate` шага возвращаются.
- `PlayerControlZeldaWeapon` (`SaBootstrapGameMode.cpp`) зовёт `ControlGunMove` только на тиках
  ходьбы, с `GunMoveTimeStep(шаг ходьбы, samp)`.
- `ManageDummyPopulation` — на последнем подшаге, вспышка выстрела (`PedGunflashSteps`) считает
  шаги только на первом.
- Интерполяция: `PedPosePrevious` после подшагов — поза конца прошлого шага, не прошлого
  подшага (кадр рисуется между шагами, как раньше); телепорт > 5 м — как в `SnapshotPed`.

## Чего нет (не перенесено, отличия)

- Ввод опрашивается раз в шаг (60 Гц), не на каждом подтакте, как у ModernTick: все подшаги шага
  видят один и тот же пад. Обёртки `JustDown` ModernTick поэтому не нужны; хук vtable
  `CTaskSimpleDuck::ProcessPed` не повторён (его назначение не установлено).
- Подшаги — только шаг игрока (`UpdatePed`), не весь `CGame::Process`: мир, другие педы,
  пули/снаряды мира, камера и HUD идут на частоте шага. ModernTick крутит весь мир.
- Усреднение FPS SA-MP (раз в 250 мс) не повторено: ходьба берёт точный шаг своей частоты.
- `-SaWeaponTickHz` ниже `SimHz` выключает подшаги (иначе шаги без шага педа).

## Проверено

- Оракул `weapon_tick_executable_comparison` (`tools/prepare_weapon_tick_oracle.py`, нужен
  `SA_USE_GUN_EXE` и `SA_GAME_EXE`): `UpdateVariables` и задача оружия exe в Unicorn на
  30/60 Гц без подшагов, 100/500/1000 Гц со стоковым шагом и с патчем SA-MP (хук FLD 0x61E0C0),
  30 и 120 Гц шагов; 20 сцен, 4668 кадров, 23088 вызовов, 0 расхождений. Оракул
  `use_gun_executable_comparison` — 0 расхождений (400 сцен), `zelda_weapon` — проходит.
- `use_gun_behavior`: часы подшагов (ровно `1000/Гц` мс, шаг exe, 100 тиков ходьбы и 30 тиков
  кадра 30 FPS в секунду при 30/60/120 Гц шага), 30 FPS (0.117 за кадр), 500 и 100 FPS без SA-MP
  (вектор сбрасывается), SA-MP на 100 FPS (1 за 100 мс, разворот ≤ 210 мс), подшаги 500 Гц с
  ходьбой 100 Гц дают вектор каждого кадра бит в бит как 100 FPS, смешивание `GunMove_R` в 1e-4.
- Нарочные поломки, все пойманы: без `×3` SA-MP (оракул 10 расхождений, поведение 3), `SetMoveAnim`
  с шагом подшага вместо шага ходьбы (поведение 1; оракул не видит — у него ходьба на каждом
  кадре), план подшагов на 1 мс раньше (3884 / 19), тик ходьбы на `>` вместо `>=` (16 / 11),
  другое округление шага `ms/20.5` (4576 / 10).
- Сборка Unreal `SaUnreal Win64 Development` (`toolsuild_branch.ps1`, a3a1c114) — успешно.
- Сценарий `weapon-tick-strafe` вне экрана (пакет ветки, `-nullrhi`): прошёл; 25 выстрелов, стрейф
  D/A с прицелом, подшаги не выключались. Стоимость шага игрока по `-SaWeaponTickLog`, 60 Гц шага:
  `-SaWeaponTickExe` ~0.04 мс на шаг (~2.5 мс CPU в секунду), 500 Гц ~0.13 мс (~7.7 мс/с),
  1000 Гц ~0.22 мс (~13 мс/с); один подшаг ~0.015 мс. Выбор 500 Гц — ADR.

## Не проверено

- Ощущение в игре руками: только сценарий вне экрана.
- Сетевая игра (SA-MP) отсутствует; совпадение с SA-MP — по формуле из samp.dll, не по кадрам.
