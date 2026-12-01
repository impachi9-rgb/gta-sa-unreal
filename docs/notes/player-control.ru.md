# Управление пешим игроком (PlayerControl)

Ветка `agent/player-control` (от main `8ce9cd8`). Порт в ядро `SaGameCore` того,
что превращает состояние джойстика/клавиатуры и камеры в желаемое движение CJ.
Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), имена — gta-reversed
`afbc26d7`.

Файлы: `Source/SaGameCore/Public/PlayerControl.h`,
`Private/PlayerControl.cpp` (CPad, углы, Zelda, спринт, выносливость, поворот),
`Private/PlayerControlMoveAnim.cpp` (`CPlayerPed::SetRealMoveAnim`),
`tests/player_control_behavior.cpp`, `tools/prepare_player_control_oracle.py`.
Общие файлы: в конец `CMakeLists.txt` дописаны цели и опция
`SA_PLAYER_CONTROL_EXE`, в конец `THIRD_PARTY_NOTICES.md` — свой раздел.

## Что перенесено (адреса exe)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CPad::GetPedWalkLeftRight/UpDown` | 0x53FC90, 0x53FD30 | левый стик, режимы 0–3 |
| `CPad::GetSprint`, `SprintJustDown` | 0x5407A0, 0x5407F0 | крест; режим 2 — круг |
| `CPad::DuckJustDown`, `JumpJustDown` | 0x540720, 0x540770 | флаги запрета +0x11A / +0x11E |
| `CPad::GetTarget`, `GetForceCameraBehindPlayer` | 0x540670, 0x540AE0 | |
| `CPad::AimWeaponLeftRight(nullptr)` | 0x541040 | правый стик X |
| `CGeneral::LimitRadianAngle` | 0x53CB50 | клэмп ±25, затем свёртка |
| `CGeneral::GetRadianAngleBetweenPoints` | 0x53CBE0 | FPATAN без округления PC |
| `CTaskSimplePlayerOnFoot::PlayerControlZelda` | 0x6883D0 | целиком, кроме PlayIdleAnimations |
| `CPlayerPed::SetRealMoveAnim` | 0x60A9C0..0x60B45B (+ стаб Hoodlum 0x409B28) | целиком |
| `CPlayerPed::ControlButtonSprint` | 0x60A610 | таблица PLAYER_SPRINT_SET 0x8D2460 |
| `CPlayerPed::GetButtonSprintResults` | 0x60A820 | скорость клипа SPRINT |
| `CPlayerPed::HandleSprintEnergy` | 0x60A550 | |
| `CPed::CalculateNewVelocity`, часть поворота | 0x5E4C50..0x5E4F3D | ветка игрока (тип педа 0/1) |
| энергия в `CPlayerPed::ProcessControl` | 0x60F17C..0x60F1F5 | восстановление шагом/бегом |
| `CPed::RestoreHeadingRate(CB)` | 0x5DFD60 / 0x5DFD70 | |
| `CStats::GetFatAndMuscleModifier(TIME_CAN_RUN)` | 0x559AF0, case 7 | `TimeCanRunModifier(stamina)` |

Порядок кадра в `PlayerControl::ProcessFrame` повторяет exe:
`ProcessPed` (0x688810) ставит `PEDMOVE_STILL` → `PlayerControlZelda` (внутри
`ControlButtonSprint` и `SetRealMoveAnim`) → в `CPed::ProcessControl` (0x5E8CD0)
после `CPedIntelligence::Process` (0x608260) — поворот (`CalculateNewVelocity`,
пропускается при `PEDSTATE_DEAD`, 0x5E92E2) → в `CPlayerPed::ProcessControl`
после `CPed::ProcessControl` — шаг выносливости (0x60F17C).
`ProcessFrame` — ветка по умолчанию `ProcessPed`: не присев, не драка, нет
прицела «не рукой» (иначе exe зовёт PlayerControlDucked / Fighter / ZeldaWeapon,
они не перенесены).

### Как это работает (кратко)

- Ratio стика: `sqrt(ud² + lr²) / 60` (полный стик 128/60 ≈ 2.133); клавиша
  шага (`pedWalk`) режет до 1. `m_fMoveBlendRatio` идёт к нему не быстрее
  `0.07 × timeStep` за кадр; отпущенный стик сразу даёт 0.
- Желаемый heading = `GetRadianAngleBetweenPoints(0,0,-lr,ud) − m_fOrientation`,
  `LimitRadianAngle` → `m_fAimingRotation`. Heading GTA: 0 — лицом к +Y, вперёд
  `(−sin h, cos h)`. `m_fOrientation = atan2(front.x, front.y)` камеры в осях GTA
  (0x515186, FPATAN).
- Поворот: шаг `m_fHeadingChangeRate × (π/180) × timeStep` (у игрока множитель
  +0x564 всегда 1), короткой дугой через ±π; в воздухе/при приземлении и в
  состояниях DIE/DEAD (0x36/0x37/0x3F) не поворачивает.
- Состояние движения выбирает `SetRealMoveAnim`: mbr < 1 — WALK (walk 1),
  1 ≤ mbr < 2 — RUN с весами walk = 2 − mbr, run = mbr − 1, ≥ 2 — RUN (run 1).
  Выход из IDLE через WALK_START; SPRINT — только когда Zelda поставила
  `PEDMOVE_SPRINT` и RUN уже на полном весе (blend 2.0); остановка спринта при
  mbr < 0.4 — RUN_STOP / RUN_STOPR (по фазе спринта 0.5), на это время
  `m_fHeadingChangeRate = 0` (педа не крутит), восстановление — колбэком удаления.
  IDLE_TIRED при `m_fTimeCanRun < 0` (группа 0x4C у толстого CJ). TURN_L/R на месте
  при «камера за спину» + правый стик в MODE_FOLLOWPED.
- Спринт: нажатие +4 к счётчику `m_fMoveSpeed` (максимум 10); удержание —
  убывание 0.7/шаг, но не ниже 1; отпускание — 0.2/шаг до 0. Спринт идёт, пока
  `ControlButtonSprint ≥ 1`; скорость клипа SPRINT = `max(1, 1 + 0.3·(счётчик/5 − 1))`,
  в MODE_FIXED (15) — 0.7. Энергия: спринт тратит `timeStep × 1` (до порога) или
  `× 0.5` (выше), ниже −150 спринт срывается и счётчик обнуляется; стоя/шагом
  восстанавливается `0.5 × timeStep`, бегом `0.15 × timeStep` до
  `TimeCanRunModifier(stamina) = stamina × 3 + 150`.
- Адреналин: скорости WALK_START/WALK/RUN/SPRINT = 2, `CTimer::ms_fTimeScale`
  = 1/3 (выход `timeScale`), по окончании — 1.

## Интерфейс для хоста

Всё состояние — в экземплярах; статических и глобальных переменных в модуле нет
(только константные таблицы). Это требование N0: SA-MP держит несколько
`CPlayerPed`, у каждого свой ввод, и вызывает `ProcessPed` 0x688810 для удалённых
игроков, подменяя статы вокруг вызова. Поэтому на каждого педа хост держит:

- `sa::PadInput` — свой «CPad» (NewState/OldState, Mode, запреты). Хост раз в
  кадр вызывает `pad.Update(ControllerState)` с уже сведённым состоянием
  контроллера (что делает `CPad::Update` + `CControllerConfigManager`:
  клавиши направления дают ±128 на левом стике, вперёд — `leftStickY = −128`;
  спринт — `buttonCross`, прыжок — `buttonSquare`, присесть — `shockButtonL`,
  шаг — `pedWalk`, прицел — `rightShoulder1`).
- `sa::PlayerControl` — `PlayerPedState`: move state, `m_fCurrentRotation`,
  `m_fAimingRotation`, `m_fHeadingChangeRate`, mbr, `m_fTimeCanRun`, счётчик
  спринта `m_fMoveSpeed` (в exe он в `CPlayerPedData`, не в CPad), адреналин,
  запрет спринта, `bResetWalkAnims`.
- Статы и прочие данные мира — явным входом `PlayerControlInputs` за кадр:
  `timeStep`, `timeInMilliseconds` (из `sa::GameTimer`), ориентация и режим
  камеры, `statsHeadingChangeRate` (`PedStat::headingChangeRate`; хост берёт его у
  `STAT_PLAYER`, модели 0, как `CPed::SetModelIndex` 0x5E4880 — 9°/шаг; до 2026-11-15
  хост оставлял умолчание 15, и CJ поворачивал в 1.67 раза быстрее оригинала,
  `docs/notes/trace-parity.ru.md`),
  `timeCanRunMax` (`TimeCanRunModifier(stamina)` — стамина своего игрока),
  `doesNotGetTired`, группы анимаций, флаги задач/оружия/поверхности
  (`SurfaceInfos::CantSprintOn`), проверка сферы 0.5 м против зданий и т. д.
- `sa::PlayerMoveAnims` — реализует анимационная система хоста (CAnimBlend*
  порт другого агента): Get/Add/Blend/SetCurrentTime/SetRestoreHeadingRateOnDelete/
  Delete над `AnimAssociationState` (blendAmount, blendDelta, currentTime, speed,
  timeStep, flags, totalTime). Удаляя ассоциацию с колбэком (в т. ч. при
  авто-удалении в своём апдейте), хост вызывает
  `player.RestoreHeadingRate(statsHeadingChangeRate)`.

Кадр (по gta-reversed `CWorld::Process` анимации обновляются до ProcessControl;
в exe это не сверялось):

```cpp
pad.Update(controllerFromDevices);           // per ped
animSystem.Update(timeStep);                  // CAnimBlend*: blend, time, auto-remove
sa::PlayerControlInputs in{...};              // timer, camera, stats, world queries
const auto out = player.ProcessFrame(pad, in, anims);
const auto& s = player.State();
// s.aimingRotation  — желаемый heading;  s.currentRotation — heading педа после поворота
// s.moveState (Still/Walk/Run/Sprint), s.moveBlendRatio
// веса клипов WALK/RUN/SPRINT/IDLE/... — в ассоциациях anims (их blendAmount/speed)
// out.jumpRequested / duckRequested — запустить CTaskComplexJump / присед
// out.timeScaleSet → GameTimer::SetTimeScale(out.timeScale)
```

## Проверка

- `player_control_behavior` (без exe): ожидания по дизассемблеру — CPad,
  углы, разгон mbr, WALK_START → walk/run веса, клавиша шага, поворот через ±π,
  спринт (нажатия, удержание, истощение), RUN_STOP и восстановление скорости
  поворота, выносливость, IDLE_TIRED, прыжок.
- `player_control_executable_comparison` (с `-DSA_PLAYER_CONTROL_EXE=<gta_sa.exe>`):
  Unicorn исполняет код exe (Zelda с SetRealMoveAnim, ControlButtonSprint,
  HandleSprintEnergy, CPad, GetFatAndMuscleModifier, RestoreHeadingRate,
  SetDeleteCallback — оригинальным кодом; x87 PC=24, fs:[0] на нулевой странице,
  guard-флаги, Hoodlum-стабы исполняются), затем поворот и шаг энергии.
  4000 случайных состояний + 40 последовательностей по 120 кадров = 8800 кадров;
  **все поля и все ассоциации совпали побитово**. Подсчёт покрытия: достигнуты все
  ветви SetRealMoveAnim/ControlButtonSprint/HandleSprintEnergy/поворота/Zelda,
  кроме недостижимого клэмпа 0x60A7C2. Мутации (порог фазы RUN_STOP, формула
  угла, граница поворота через π, коэффициент восстановления) тесты ловят;
  граница `mbr == 0.4` в данных не встречается.
- CTest 26/26 (Release x64, MSVC, `/fp:precise`), с оракулом. Unicorn 2.1.4,
  capstone 5.0.7. Фикстура — `build/headless/player_control_oracle/fixture.txt`
  (не коммитится); данных игры оракул не читает, поэтому опции DATA нет.

Заглушки оракула (Python, вход случая): GetWeaponInfo, GetTaskHold, CantSprintOn,
GetAnimation группы, задачи (Fighting/UseGun/Duck/Throw/JetPack, активная),
TestSphereAgainstWorld, GetDefaultPlayerMotionGroup, CanPedDuck, CStats-апдейты,
SetTaskDuckSecondary, ClearWeaponTarget, new/ctor/SetTask прыжка,
PlayIdleAnimations и менеджер анимаций (по тем же правилам, что `FakeAnims` в
тесте: Add создаёт с весом 1, Blend — с весом 0 и ставит delta, без влияния на
другие ассоциации). Колбэк RestoreHeadingRateCB при удалении выполняется в Python
(3 инструкции, сверены по 0x5DFD70).

## Расхождения с gta-reversed и упрощения

- `JumpJustDown`/`GetJump` проверяют байт +0x11E, а не флаг присяда (+0x11A).
- `GetRadianAngleBetweenPoints`: exe считает `π − a` как `(π/2 − a) + π/2` (два
  округления), FPATAN не округляется PC; порт так же (double atan2).
- `ControlButtonSprint`, `SetRealMoveAnim`, `CalculateNewVelocity` в gta-reversed
  не реверснуты — порт целиком по exe.
- `CGameLogic::IsPlayerAllowedToGoInThisDirection` (0x441E10) не вызывается:
  без второго игрока (кооп 2P) она всегда true. Для SA-MP это не ограничение.
- Не перенесено: `PlayIdleAnimations` (0x6872C0, случайные idle-жесты),
  флаг IK `bSlopePitch`, обнуление `m_vecFightMovement`, запись CPed +0x524 и
  множителя +0x564 (для игрока не наблюдаемы), ветки не-игрока в
  `CalculateNewVelocity` (TURN_L/R state для NPC), PlayerControlDucked/Fighter/
  ZeldaWeapon, ProcessPlayerWeapon, ветка in-vehicle шага энергии, само
  проигрывание анимаций (CAnimBlend*).
- `CTimer::ms_fTimeScale` при адреналине — только выход `timeScale`, хост применяет сам.

## Не проверено

Реальное поведение `CAnimManager::BlendAnimation/AddAnimation` (тест и оракул
используют упрощённую модель — её заменит порт CAnimBlend*); порядок
UpdateAnim/ProcessControl в exe; сведение клавиатуры в ControllerState
(CControllerConfigManager); UE-сборка и рантайм, Linux, производительность.
