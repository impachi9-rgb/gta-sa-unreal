# Прыжок пешего педа (PedJump)

> Дополнение ветки `agent/fall-getup`: `CTaskSimpleFall` и `CTaskSimpleGetUp` перенесены, дерево
> прыжка доходит до подъёма, `FallNotPorted` больше не возвращается; тип `CTaskSimpleGetUp` —
> 0xCD (не 0xCE). Падение без прыжка, события и порядок вызовов — `docs/notes/ped-fall.ru.md`.
> Ниже — состояние на момент порта прыжка.

Ветка `agent/jump` (от main `f441e6e`). Порт в ядро `SaGameCore` задачи прыжка exe:
`CTaskComplexJump` и всего, что она запускает. Источник истины — gta_sa.exe 1.0 US
(sha256 `237dcd1b…e059`), имена и раскладки — gta-reversed `afbc26d7`.

Новые файлы: `Source/SaGameCore/Public/PedJump.h`, `Private/PedJumpInternal.h`,
`Private/PedJumpSimple.cpp` (простые задачи), `Private/PedJumpTasks.cpp` (составные задачи и
логика CTaskManager), `tests/ped_jump_behavior.cpp`, `tests/ped_jump_comparison.cpp`,
`tools/prepare_ped_jump_oracle.py`.

Изменённые общие файлы:

- `CMakeLists.txt`, `THIRD_PARTY_NOTICES.md` — дописаны в конец свои цели/опции и раздел.
- `Source/SaGameCore/Public/PedPhysics.h`, `Private/PedPhysicsControl.cpp`,
  `Private/PedPhysicsWorld.cpp` — **только добавление**: тип `PedIntelligenceHook` и перегрузки
  `PedPhysicsWorld::ProcessFrame/ProcessControl(ped, input, hook)`. Старые перегрузки
  вызывают новые с пустым хуком; в теле `ProcessControl` добавлен один вызов хука в точке
  `CPedIntelligence::Process` (входной кадр копируется, чтобы хук мог записать сдвиг и флаги).
  Без этого нельзя: задача прыжка в exe работает внутри `CPed::ProcessControl` — после
  трения/гравитации/сопротивления воздуха и до `CalculateNewVelocity`/`UpdatePosition`; сила
  отрыва, применённая до или после `ProcessFrame`, даёт другие биты скорости (порядок
  сложений и множитель сопротивления воздуха). Тесты и оракул ped physics зелёные (ниже).

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CTaskComplexJump` ctor / `CreateFirstSubTask` / `CreateNextSubTask` / `CreateSubTask` | 0x67A030 / 0x67FD10 / 0x67FC00 / 0x67D980 | ветка climb — см. ниже |
| `CTaskComplexJump::ControlSubTask` | 0x67A100 | возвращает подзадачу |
| `CTaskSimpleJump` ctor / dtor / `ProcessPed` | 0x679AA0 / 0x679AF0 / 0x680C60 | |
| `CTaskSimpleJump::CheckIfJumpBlocked` | 0x67D590 | сфера 0.25 м (climb jump), `TestCollision` поднятого на 0.75 м педа со сферами 0.3 |
| `CTaskSimpleJump::Launch` | 0x679B80 | без кровавых следов (0x679D63..0x67A00E) |
| `CTaskSimpleJump::StartLaunchAnim`, `JumpAnimFinishCB` | 0x67D7A0, 0x67A020 | |
| `CTaskSimpleHitHead` ctor / dtor / `ProcessPed` / `FinishAnimCB` | 0x653060 / 0x653090 / 0x657A10 / 0x653150 | |
| `CTaskComplexInAirAndLand` ctor / `CreateFirstSubTask` / `CreateNextSubTask` / `ControlSubTask` | 0x678C80 / 0x67CC30 / 0x67CCB0 / 0x67D230 | ControlSubTask запускает climb (ped-climb.ru.md) |
| `CTaskSimpleInAir` ctor / dtor / `ProcessPed` / `DeleteAnimCB` | 0x678CD0 / 0x678D50 / 0x680600 / 0x678E60 | climb-тест 0x680A7A — в ped-climb.ru.md |
| `CTaskSimpleLand` ctor / dtor / `ProcessPed` / `FinishAnimCB` | 0x678E90 / 0x678EE0 / 0x67D380 / 0x678FA0 | |
| `CTaskManager::ManageTasks` (первичная задача), `SetNextSubTask`, `AddSubTasks`, `ParentsControlChildren`, `SetTask`, `CTaskComplex::SetSubTask` | 0x681C10, 0x681920, 0x681A30, 0x681A80, 0x681AF0, 0x61A430 | только для дерева прыжка |
| `CPhysical::TestCollision` | 0x54DEC0 | поверх перенесённого `CheckCollision` |
| `CPhysical::ApplyMoveForce` | 0x5429F0 | |
| `CStats::GetFatAndMuscleModifier(STAT_MOD_2)` | 0x559AF0, case 0x559BB3 | `sa::JumpStatModifier(fat, muscle)` |

Типы задач (GetTaskType из vtable): SimpleJump 0xD2, ComplexJump 0xD3, InAirAndLand 0xF0,
InAir 0xF1, Land 0xF2, HitHead 0x1F4, SimpleFall 0xCF, GetUp 0xCE, Climb 0xFE, FINISHED 0x516.

## Как идёт прыжок (по кадрам exe)

Кадр N: `PlayerControlZelda` (внутри `CPedIntelligence::Process`) вызывает
`SetTask(new CTaskComplexJump(0), TASK_PRIMARY_PRIMARY)`; `AddSubTasks` только создаёт
`CTaskSimpleJump` (с `m_bCanClimb = forceClimb == 1`, `m_bHighJump` при
`m_UsePlayerLaunchForce || IsInPlayersGroup`). Сам прыжок в этом кадре не обрабатывается:
`ManageTasks` уже выбрал активную задачу (PlayerOnFoot). Со следующего кадра активна задача
прыжка, и PlayerOnFoot (Zelda, SetRealMoveAnim) **не выполняется**, пока она жива.

1. **Разбег** (`CTaskSimpleJump`, ещё на земле). Первый `ProcessPed` → `StartLaunchAnim`:
   если на клампе уже есть JUMP_LAUNCH/JUMP_LAUNCH_R — задача сразу кончается (её m_pAnim
   указывает на чужую ассоциацию, деструктор сбросит той колбэк). На крутом склоне
   (`IsSteepSlope(contactSurface)`) лицом вниз по склону (`forward·groundNormal < 0`), или для
   игрока, которому `IsPlayerAllowedToGoInThisDirection` запрещает, — ставит IK bSlopePitch
   (+0x528 |= 8) и задача кончается. Иначе выбирает фазу: из SPRINT/RUN/WALK — первую с весом
   ≥ 0.3; при весе > 0.3 фаза = `t/total + 0.367` (−1 при > 1); фаза < 0.5 → JUMP_LAUNCH, иначе
   JUMP_LAUNCH_R; `BlendAnimation(0, id, 8)`, скорость клипа = модификатор статов (если есть
   CPlayerPedData), колбэк окончания `JumpAnimFinishCB`, `m_fAimingRotation = m_fCurrentRotation`.
   Пока клип играет, пед стоит и движется сдвигом анимаций.
2. **Отрыв**: клип кончился (колбэк в `RpAnimBlendClumpUpdateAnimations`), в том же кадре
   `ProcessPed`: (лазание — см. ниже) → `CheckIfJumpBlocked` → если не заблокирован, `Launch`:
   - горизонтальная скорость `h`: SPRINT есть → `(0.22−0.17)·blend + 0.17`, иначе RUN есть →
     `(0.17−0.1)·blend + 0.1`, иначе 0.1; сила 8.5 (игрок или high jump) или 4.5; оба × модификатор
     статов при CPlayerPedData; чит MEGAJUMP ×10 для игрока;
   - `ApplyMoveForce(0, 0, сила)`: `v += F · (1/m)` (m = 70: +0.1214 для 8.5);
   - climb jump (сфера впереди у головы касается мира): `v.xy = 0`; иначе, если
     `v.x² + v.y² < h²`, `v.xy = (−sin r·h, cos r·h)` по `m_fCurrentRotation`;
   - `bIsStanding = 0`, `bIsInTheAir = 1`; BlendAnimation JUMP_GLIDE (или CLIMB_JUMP с
     FINISH_AUTO_REMOVE), дельта 8.
   Заблокированный прыжок (потолок над головой) → `bIsLanding = 1`, `CTaskSimpleHitHead`
   (HIT_WALL, дельта 8, до конца клипа), затем `bIsLanding = 0`, конец задачи.
3. **Полёт** (`CTaskComplexInAirAndLand(true, false)` → `CTaskSimpleInAir`, создаётся в том же
   кадре и в нём же обрабатывается — `ManageTasks` повторяет дерево до 11 раз): ставит
   `bIsInTheAir`, подхватывает JUMP_GLIDE/CLIMB_JUMP (колбэк удаления); пока `v.z > 0` —
   подталкивает вперёд до 0.05 за шаг (не дольше 1000 мс суммарно); при CLIMB_JUMP — доп.
   подъём `ts·m·0.35·0.008`; при падении: `m_fMinZSpeed`, луч вниз на 4 м
   (`ProcessVerticalLine`, здания+машины+объекты); если земли нет и `v.z < −0.1` — FALL_FALL;
   если земля есть и `pos.z − земля < 1.3` (подошвы в 0.3 м над ней) или стоит/прикреплён —
   `bIsInTheAir = 0`, полёт окончен. Гравитацию, приземление и ступеньки делает PedPhysics.
4. **Приземление** (`CTaskSimpleLand`, в том же кадре): клип по ситуации — после FALL_FALL:
   `minZ < −0.4` → `CTaskSimpleFall` (**не перенесён**, статус `FallNotPorted`), иначе
   FALL_COLLAPSE; игрок с `m_fMoveBlendRatio > 1.5` и отклонённым стиком — JUMP_LAND, иначе
   FALL_LAND (NPC — всегда FALL_LAND; IDLE_TIRED только после IDLE_HBHB_1, у прыжка не бывает).
   `BlendAnimation(0, id, 100)`, колбэк окончания; в первый кадр — сброс поворота
   (`turnSpeed = 0`, `SetRotateZOnly(m_fCurrentRotation)`, если `up.z != 1` или есть вращение),
   `bIsLanding = 1`, у игрока скорость клипа 2 при спринте (moveState 7 + `GetSprint`) и
   × модификатор (кроме IDLE_TIRED). По окончании клипа (JUMP_LAND/IDLE_TIRED получают дельту
   −100) следующий `ProcessPed`: `bIsLanding = 0`, время WALK/RUN/SPRINT = 0, конец задачи;
   `CTaskComplexJump` снимает `bIsInTheAir`, `ManageTasks` удаляет дерево. Со следующего кадра
   снова работает PlayerOnFoot.

### Лазание (climb)

Перенесено отдельно: `docs/notes/ped-climb.ru.md` (ветка `agent/climb`). Поиск уступа идёт при
`PedJumpInputs::climb.currArea == 0`. Оракул прыжка по-прежнему заменяет `TestForClimb`
заглушкой «уступа нет», поэтому `ped_jump_executable_comparison` ставит порту `currArea = 1`
(поиск не вызывается — эквивалентно заглушке); лазание сверяет свой оракул.

## Расхождения с gta-reversed (следую exe)

- 0x679CBB (`Launch`): `v.x² + v.y²` сравнивается с **квадратом** h; gta-reversed — с h.
  Мутация «как в gta-reversed» ловится (31 сцена).
- 0x67D817 (`StartLaunchAnim`): на крутом склоне лицом вверх проверка направления
  (`IsPlayerAllowedToGoInThisDirection`) пропускается; gta-reversed вычисляет её и там.
- 0x542A0D (`ApplyMoveForce`): `F · (1/m)`, а не `F / m` (другие биты; мутация ловится).
- 0x681C81 (`ManageTasks`): до 11 проходов дерева за кадр, в gta-reversed — 10.
- `GetFatAndMuscleModifier` в gta-reversed не реверснута (вызов exe); case 2:
  `max(0.8, (1 − 0.2·max(0, (fat − 200)/800)) + (muscle − 50)·(−0.1)/950)`.

## Явные отличия порта от exe

- Лазание — см. выше. `CTaskSimpleFall`/`CTaskSimpleGetUp` после долгого падения не
  перенесены: `Process` возвращает `PedJumpStatus::FallNotPorted` (дерево стоит на заглушке
  `UnportedFall`, больше ничего не делает). exe в этом кадре уже выполнил бы
  `CTaskSimpleFall::ProcessPed`. Хосту: удалить задачу и снять `bIsInTheAir/bIsLanding`
  (так делает `CTaskComplexJump::MakeAbortable`), это не exe.
- Не перенесены: звуки и события (`CPed::Say` высокого падения, `AddAudioEvent` приземления,
  `CEventSoundQuiet` 45/55/60/70/75 в глобальную группу событий), кровавые следы в `Launch`,
  `MakeAbortable` всех задач (у хоста нет событий, прерывающих прыжок: урон, смерть, скрипт),
  стояние на физическом объекте в PedPhysics (скорость опоры в `Launch` перенесена веткой
  `agent/climb`: 0x679CC8, сверено оракулом лазания на ящиках-объектах).
- Где exe разыменовал бы `nullptr` (клип не найден в группе; `CTaskSimpleLand` игрока без
  анимации), порт пропускает разыменование.
- Указатели задач на ассоциации и колбэки — как в exe (одна задача на педа, состояние в
  экземпляре `PedJumpTask`, глобалов нет). Колбэки — именованные функторы
  (`IdentifyJumpCallback` их различает); деструкторы задач ставят пустой колбэк того же типа,
  как `SetFinishCallback/SetDeleteCallback(DefaultAnimCB)`.

## Интерфейс для хоста

```cpp
#include "PedJump.h"

// На педа (рядом с PedPhysicsState ped, PlayerControl player, AnimBlendClump clump, PadInput pad):
sa::PedJumpContext jumpCtx{ped, player.State(), &pad /* nullptr у NPC */, clump, anims, physics, {}};
std::optional<sa::PedJumpTask> jump;   // одна первичная задача прыжка; не копируется и не двигается

// Кадр (порядок CWorld::Process: UpdateAnim всех, затем ProcessControl, затем коллизии):
pad.Update(controllerState);
clump.Update(timer.timeStep * 0.02f, onScreen);          // CEntity::UpdateAnim; колбэки задач — здесь

const bool jumping = jump.has_value();
sa::PlayerControlOutputs out{};
sa::PlayerControlInputs in = /* как раньше */;
in.inTheAir = (ped.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0;   // bIsInTheAir
in.landing  = (ped.pedFlags[0] & sa::PedFlag::kIsLanding) != 0;    // bIsLanding
in.activeTaskType = jumping ? sa::PedJumpTask::kType : sa::task_type::PlayerOnFoot; // ВАЖНО: не -1
if (!jumping) {                                          // активна PlayerOnFoot
    sa::AnimManagerMoveAnims moveAnims(anims, clump, player, stats.headingChangeRate);
    out = player.ProcessFrame(pad, in, moveAnims);
}
ped.currentRotation = player.State().currentRotation;
ped.moveState = static_cast<std::int32_t>(player.State().moveState);
// Не делать SetRotateZOnly(ped.matrix, ...) самому: UpdatePosition делает это, пока пед стоит,
// а в воздухе exe матрицу не трогает (CTaskSimpleLand проверяет up.z == 1 побитово).

jumpCtx.in.timeStep = timer.timeStep;
jumpCtx.in.timeInMilliseconds = timer.timeInMilliseconds;
jumpCtx.in.statModifier = sa::JumpStatModifier(stats.fat, stats.muscle); // STAT_FAT, STAT_MUSCLE игрока
jumpCtx.in.hasPlayerData = isPlayer;                                     // + megaJumpCheat, attached, ...
sa::PedPhysicsFrameInput phys{};
phys.timeStep = timer.timeStep;
phys.timeInMilliseconds = timer.timeInMilliseconds;
physics.ProcessFrame(ped, phys, [&](sa::PedPhysicsState& p, sa::PedPhysicsFrameInput& f) {
    // CPedIntelligence::Process: ManageTasks активной задачи.
    if (jump && jump->Process(jumpCtx) != sa::PedJumpStatus::Running) {
        jump.reset();                        // Finished (или FallNotPorted — решение хоста, см. выше)
    }
    if (jumping) {                           // PlayerOnFoot не шла: поворот и энергия как в ProcessControl
        sa::PlayerControlInputs turn = in;
        turn.inTheAir = (p.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0;
        turn.landing = (p.pedFlags[0] & sa::PedFlag::kIsLanding) != 0;
        player.CalculateNewHeading(turn);    // в воздухе/при посадке не крутит; aim == current
        player.UpdateSprintEnergy(turn);
        p.currentRotation = player.State().currentRotation;
    }
    // Голова CPed::CalculateNewVelocity: сдвиг анимаций в мир по матрице, какой её оставили задачи.
    const sa::PedAnimShift s = sa::PedAnimShiftToWorld(clump.movement.x, clump.movement.y,
        p.matrix.right, p.matrix.forward, p.groundNormal);
    f.rootShiftX = s.x;
    f.rootShiftY = s.y;
});
if (out.jumpRequested) {                     // SetTask в Zelda: первый ProcessPed — в следующем кадре
    jump.reset();
    jump.emplace(jumpCtx);                   // forceClimb = 0, как PlayerControlZelda
}
if (jumpCtx.slopePitch) { /* CPedIK bSlopePitch для IK хоста */ }
```

Что задача меняет: `ped.moveSpeed` (сила отрыва, горизонталь, подталкивание, climb jump),
`ped.pedFlags[0]` (`kIsStanding` снимается при отрыве, `kIsInTheAir` 0x200, `kIsLanding`
0x400), `ped.turnSpeed` и `ped.matrix` (сброс поворота при посадке), а
`player.aimingRotation` (= текущий heading при старте); ассоциации клампа (JUMP_LAUNCH/_R,
JUMP_GLIDE, CLIMB_JUMP, FALL_FALL, JUMP_LAND/FALL_LAND/FALL_COLLAPSE, HIT_WALL; обнуление
времени WALK/RUN/SPRINT в конце); `jumpCtx.slopePitch`. Читает: матрицу, скорости, флаги,
`contactSurface`, `groundNormal`, `pedType`, `pedState`, `moveState`, `currentRotation` педа,
`player.moveBlendRatio`, стик и спринт пада, мир коллизий и `ms_colModelPed1` из PedPhysicsWorld
(радиусы сфер временно меняются в `CheckIfJumpBlocked` и возвращаются).

Что PlayerControl читает обратно: `inTheAir`/`landing` — из `ped.pedFlags[0]`;
`activeTaskType` — `PedJumpTask::kType` (0xD3), пока задача жива, иначе
`task_type::PlayerOnFoot` (0). Сейчас хост `SaBootstrapGameMode` передаёт значение по
умолчанию −1, и Zelda **никогда не просит прыжок** (0x68879A сравнивает тип активной задачи;
у exe активна всегда есть). Хост (Source/SaUnreal) я не трогал.

Порядок внутри кадра повторяет exe с одной оговоркой хоста (как и раньше): PlayerControl
(Zelda, SetRealMoveAnim, поворот) хост зовёт до `ProcessFrame`, а в exe это тоже внутри
`CPedIntelligence::Process`/`CalculateNewVelocity`; на физику это не влияет, кроме поворота,
который в exe идёт после задач (во время прыжка он и так нулевой).

## Проверка

- `ped_jump_behavior` (без exe и данных): модификатор статов; прыжок на ровном полу на
  синтетических клипах (разбег → JUMP_LAUNCH, aim = heading, колбэк; отрыв вверх с 0.1 вперёд
  по heading; InAir → Land → bIsLanding → конец, флаги сняты, высота ≈ 1 м, пед снова стоит);
  прыжок под низким потолком → HitHead, bIsLanding, без силы; уже играющий JUMP_LAUNCH → задача
  кончается сразу, колбэк чужого клипа сброшен; EVENT_STUCK_IN_AIR пропускает проверку блока.
- `ped_jump_executable_comparison` (`-DSA_JUMP_EXE=<gta_sa.exe> -DSA_JUMP_DATA=<content>`,
  с `SA_GTA_REVERSED_ROOT` — проверка ревизии и хешей исходников):
  `tools/prepare_ped_jump_oracle.py` исполняет в Unicorn 2.1.4 (x87 PC=24, MXCSR 0x1F80,
  `__sse2_available = 1`, нулевая страница, guard-флаги, Hoodlum-стабы исполняются) **вместе**:
  задачи прыжка и `CTaskManager::ManageTasks` (настоящий `CPedIntelligence::Process` заменён
  переходом в ManageTasks своей задачи), `CAnimManager` и `CAnimBlend*` на клипах игрока
  (`content/anims/ped.glb`, `animgrp.dat`, IBM `fam1.glb`; используемые клипы — полностью),
  `RpAnimBlendClumpUpdateAnimations` с колбэками, `CStats::GetFatAndMuscleModifier`,
  `TestSphereAgainstWorld`, `ProcessVerticalLine`, `CPhysical::TestCollision`, всю физику педа
  оракула ped physics (`CPed::ProcessControl`, ProcessCollision, ProcessShift, проходы
  `CWorld::Process`), шаг сдвига `CalculateNewVelocity` с 0x5E4F3D. Прыжок ставится как в
  Zelda: `new CTaskComplexJump(force)` + `SetTask(…, 3)`. Заглушки (сервисы): аудио, события,
  ссылки, пул задач (bump), `GetIsWearingBalaclava`, `IsInPlayersGroup` (вход сцены),
  `TestForClimb` («уступа нет»), поворот и IK-наклон `CalculateNewVelocity`
  (0x5E4C68..0x5E4F3D, 0x5E4F91..0x5E51A5) — их нет и в порте.
  Сцены (200 × до 160 кадров): ровный пол, ступень (бокс-примитив или треугольники,
  0.15–1.3 м), пандус до 3 м (в т. ч. STEEP_SLIDYGRASS), низкий потолок, стена впереди
  (climb jump), уступ вниз 0.8–25 м (FALL_FALL, FALL_COLLAPSE, CTaskSimpleFall), каждая
  восьмая — на трёх настоящих .col игрока; повороты, игрок/NPC, idle/walk/run/sprint и смеси,
  уже играющий JUMP_LAUNCH, стик/спринт/mbr, fat/muscle, MEGAJUMP, forceClimb −1/0/1,
  ts 0.33…2.5 с джиттером, прыжок с 0…18 кадра (в т. ч. ещё в воздухе), повторный прыжок.
  После каждого кадра сравниваются побитово: всё состояние физики педа (как в оракуле ped
  physics), `m_fCurrentRotation`, `m_fAimingRotation`, бит IK bSlopePitch, сдвиг анимаций
  клампа, дерево задач (типы, все поля каждой задачи, ассоциации задач по порядку в списке) и
  весь список ассоциаций (id, группа, флаги, blend, delta, время, скорость, шаг, тип и
  владелец колбэка); на кадре перехода в `CTaskSimpleFall` — что порт вернул `FallNotPorted`.
  Плюс 508 пар (fat, muscle) модификатора.
  Итог: **200 сцен (44 ступень, 33 пандус, 30 уступ, 24 пол, 18 стена, 18 крутой склон,
  8 потолок, 25 на настоящих .col; 28 сцен NPC), 12 972 кадра, 62 551 проверка, 0 расхождений**:
  2 008 кадров разбега, 268 HitHead, 4 843 в полёте, 3 224 приземления (JUMP_LAND 698 кадров
  задачи, FALL_LAND 1 958, FALL_COLLAPSE 568), CLIMB_JUMP в 291 кадре, FALL_FALL в 1 030,
  4 перехода в `CTaskSimpleFall` (порт вернул `FallNotPorted` там же); 508 модификаторов
  побитово. Конфигурация ≈ 100 с.
- Мутации (MSVC 19.44 `/fp:precise`, 25 правок констант, сравнений и порядка): ловятся 20
  (квадрат в `Launch`, фаза 0.367, `1/m` против `/m`, порог 1.3 м, 0.05 подталкивания и лимит
  1000 мс, скорость 2 при спринте, дельта −100, mbr > 1.5, подъём 0.75, сила 8.5, порог
  FALL_FALL −0.1, сброс колбэка в деструкторе, радиус сферы climb jump, fsin в binary64 против
  float, остановка таймера, −0.2 в модификаторе, `total > time` у CLIMB_JUMP, порог Fall −0.4,
  знак склона). Не ловятся 5: четыре — равенства на границе (`фаза < 0.5`, `вес > 0.3` и
  `< 0.3`, `vz < minZ`; таких значений в данных нет) и KO_SKID_BACK ветки fall glide (у
  прыжка недостижима: `CTaskComplexInAirAndLand(true, false)`). Исходники после мутаций
  восстановлены (сверено хешами).
- CTest: 38/38 с оракулами прыжка, ped physics (после добавления хука — те же 18 000 кадров
  побитово), PlayerControl, AnimBlend, AnimManager и upstream-сравнениями; 33/33 в чистой
  конфигурации без опций.

## Не проверено

- Лазание, `CTaskSimpleFall`/`GetUp`, события/звуки, `MakeAbortable` (нет событий у хоста),
  стояние на физическом объекте, вода, кровавые следы.
- Семантика «SetTask в кадре N, первый ProcessPed в N+1» внутри одного `ManageTasks` exe не
  исполнялась (оракул ставит задачу между кадрами; по дизассемблеру `SetTask` → `AddSubTasks`
  только конструирует `CTaskSimpleJump`, поэтому это эквивалентно).
- Влияние IK-ветки `CalculateNewVelocity` (0x5E4F97.., при bSlopePitch) на сдвиг — пропущено и
  в оракуле, и в порте (bSlopePitch выставляется только при неудачном старте).
- Реальный FPU против Unicorn (fsin/fcos в `Launch` и `SetRotateZOnly` — через binary64 libm);
  UE-хост, Linux, производительность.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_JUMP_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_JUMP_DATA=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure
```

Отладка: `SA_PED_JUMP_VERBOSE=1` печатает обе строки первого расхождения,
`SA_PED_JUMP_TRACE=1` — каждую прочитанную строку фикстуры.
