# Падение и подъём пешего педа (PedFall)

Ветка `agent/fall-getup` (от main `475386a`). Порт падения пешего педа exe: `CTaskSimpleFall`,
`CTaskSimpleGetUp`, событие «в воздухе» (`CEventInAir`), которое запускает падение без прыжка,
обработка этого события `CEventHandler`, два слота задач `CTaskManager`, и события урона при
приземлении из `CPed::ProcessEntityCollision`. Источник истины — gta_sa.exe 1.0 US
(sha256 `237dcd1b…e059`), имена и раскладки — gta-reversed `afbc26d7` (только карта имён).

Новые файлы: `Source/SaGameCore/Public/PedFall.h`, `Private/PedFallTasks.cpp` (Fall, GetUp),
`Private/PedFallEvents.cpp` (`PedIntelligence`: сканер, события, слоты), `Private/PedFallDamage.cpp`
(урон при приземлении), `tests/ped_fall_behavior.cpp`, `tests/ped_fall_comparison.cpp`,
`tools/prepare_ped_fall_oracle.py`.

Изменённые файлы прыжка (их и разрешено было менять): `Public/PedJump.h`,
`Private/PedJumpInternal.h`, `Private/PedJumpSimple.cpp`, `Private/PedJumpTasks.cpp`,
`tests/ped_jump_comparison.cpp` (проверка кадра перехода в `CTaskSimpleFall`: вместо
`FallNotPorted` — лист дерева `SimpleFall`).

Изменённые общие файлы — **только добавление**:

- `Public/PedPhysics.h`: структура `PedFallDamage`, в `PedPhysicsWorld` поля `fallDamage`
  (вектор, как `objectDamage`) и `fallFallAnimation`.
- `Private/PedPhysicsInternal.h`: объявления `LandingDamage`, `GetLocalDirection`.
- `Private/PedPhysicsCollision.cpp`: на месте комментария «0x5E2D06..0x5E3094 не перенесено» —
  один вызов `LandingDamage(...)`. Состояние физики он не меняет (только дописывает события),
  поэтому оракулы ped physics / ped objects / jump те же.
- `CMakeLists.txt`, `THIRD_PARTY_NOTICES.md` — свои цели, опции `SA_FALL_EXE` / `SA_FALL_DATA`
  и раздел в конце. `Source/SaUnreal/**`, `docs/roadmap.ru.md` не менялись.

## Как пед попадает в падение (по exe)

Падение с прыжка: `CTaskComplexInAirAndLand::CreateNextSubTask` (0x67CCB0) после `CTaskSimpleInAir`
с FALL_FALL и `m_fMinZSpeed < -0.4` создаёт `CTaskSimpleFall(KO_SKID_BACK, группа 0, 700 мс)`
(0x67CE1B), после неё — `CTaskSimpleGetUp` (0x67D19B), после GetUp — ничего (дерево кончается,
`CTaskComplexJump` переходит в Finished). Раньше порт здесь останавливался (`FallNotPorted`).

Падение без прыжка (сход с края, обрыв, пед в воздухе с начала) — через событие, по exe:

1. `CPedIntelligence::Process` (0x608260): `ScanForEvents` → `HandleEvents` → `ManageTasks`.
2. `CEventScanner::ScanForEvents` (0x607E30, gta-reversed: не реверснута) идёт, только если
   `CTimer::m_snTimeInMilliseconds > m_nNextScanTime` (0x607E50, беззнаково; конструктор
   0x605300 ставит «время создания + rand()·3000/32768», дальше поле не меняется). Часть «в
   воздухе» 0x607ECE..0x607F5A: если пед **не стоит** (`bIsStanding`) и (`bIsInTheAir` **или**
   `CPedGeometryAnalyser::IsInAir`) — `CEventGroup::Add(CEventInAir)`; иначе, если стоит с
   `bIsInTheAir` и текущее событие истории не `EVENT_IN_AIR` (0x21) — `bIsInTheAir = 0`.
3. `CPedGeometryAnalyser::IsInAir` (0x5F1CB0): в машине — нет; при активной задаче — нет задачи
   плавания/джетпака и простейшая не `CTaskSimpleClimb`; `ProcessVerticalLine` от позиции до
   `z − 1.5` (здания, машины, объекты); если не попала и активная задача не `CTaskComplexJump` —
   `TestSphereAgainstWorld(позиция − (0,0,1), 0.15, только здания)`; в воздухе = ни линия, ни сфера.
4. `CEventGroup::Add` (0x4AB420) → `CEventInAir::AffectsPed` (0x4B0C00): активная задача не
   0x6C/0x201/`CTaskComplexInAirAndLand`, простейшая не `CTaskSimpleFall`, нет `m_pDamageEntity`,
   есть коллизия, не прикреплён, `IsInAir`, жив (`m_nPedState` не 0x36/0x37). Клон в группу, если
   в ней < 16 событий. Тип 0x21, приоритет 61, время жизни 0, `m_bValid = 0`.
5. `CEventHandler::HandleEvents` (0x4C3F10): самое приоритетное событие (последнее подходящее,
   `GetHighestPriorityEvent` снова зовёт `AffectsPed`), `TickEvents`; если текущее событие истории
   того же типа — новое выбрасывается; иначе активная задача `MakeAbortable(URGENT, событие)`;
   если согласилась (или активной нет / `PlayerOnFoot`) — `ComputeEventResponseTask`: для
   `EVENT_IN_AIR` (0x4C3A79) при `!bIsStanding` — `new CTaskComplexInAirAndLand(false, false)`,
   `RecordCurrentEvent` (временное событие истории), `SetEventResponseTask` → слот
   `TASK_PRIMARY_EVENT_RESPONSE_TEMP` (1), событие удаляется из группы; если не согласилась —
   `UnTick`, событие остаётся. В конце `RemoveInvalidEvents` (живут только `m_nTimeActive <= 0`) и
   `Reorganise`.
6. `CTaskManager::ManageTasks` (0x681C10) ведёт первый непустой слот: ответ на событие (1) раньше
   прыжка (3). `CTaskComplexInAirAndLand(false, false)` → `CTaskSimpleInAir` без glide-флагов
   (FALL_GLIDE, затем FALL_FALL) → `CTaskSimpleLand` / FALL_COLLAPSE / `CTaskSimpleFall` →
   `CTaskSimpleGetUp`, как в дереве прыжка, но без «подталкивания вперёд» (оно только под
   `CTaskComplexJump`).

Что из этого видно в оракуле: во время полёта прыжка `AffectsPed` проходит, но
`CTaskSimpleInAir::MakeAbortable(URGENT, EVENT_IN_AIR)` отказывает — событие «откатывается» и
висит в группе; после приземления `AffectsPed` ложен (`CTaskSimpleFall` или пед на земле),
поэтому `GetHighestPriorityEvent` ничего не даёт, а без него `RemoveInvalidEvents` не вызывается:
одно «залежавшееся» `CEventInAir` с растущим `m_nTimeActive` живёт до следующего полёта. Порт
повторяет и это (сравнивается группа целиком).

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CTaskSimpleFall` ctor / dtor / `ProcessPed` / `StartAnim` / `ProcessFall` / `FinishFallAnimCB` / `MakeAbortable` | 0x6782C0 / 0x678310 / 0x67FAF0 / 0x67CA40 / 0x6784C0 / 0x6786B0 / 0x678370 | `MakeAbortable` — ветки IMMEDIATE, URGENT для воды/скрипта 71/STUCK_IN_AIR; урон (тип 9) к задачам не приходит |
| `CTaskSimpleGetUp` ctor / dtor / `ProcessPed` / `StartAnim` / `FinishGetUpAnimCB` / `MakeAbortable` | 0x677F50 / 0x677F80 / 0x67FA80 / 0x67C770 / 0x678110 / 0x677FE0 | `StartAnim` без машин (см. ниже) |
| `CTaskComplexInAirAndLand::CreateNextSubTask` | 0x67CCB0 | Fall → GetUp (0x67D19B), GetUp → конец |
| `MakeAbortable` задач прыжка | `CTaskComplexJump` 0x67A070, `CTaskComplex` 0x4211B0, `CTaskSimpleJump` 0x679B60, `CTaskSimpleHitHead` 0x6530F0, `CTaskSimpleInAir` 0x678DC0, `CTaskSimpleLand` 0x678F40 | для событий порта (только `CEventInAir`) и приоритетов LEISURE/URGENT/IMMEDIATE |
| `CEventScanner::ScanForEvents`, часть «в воздухе» | 0x607E50, 0x607ECE..0x607F5A | |
| `CPedGeometryAnalyser::IsInAir` | 0x5F1CB0 | |
| `CEventInAir::AffectsPed`, `GetEventType`/`GetEventPriority`/`GetLifeTime` | 0x4B0C00, 0x4B0CD0/0x4B0CF0/0x4B0CE0 | 0x21, 61, 0 |
| `CEventGroup::Add` / `GetHighestPriorityEvent` / `TickEvents` / `Remove` / `RemoveInvalidEvents` / `Reorganise` | 0x4AB420 / 0x4AB7C0 / 0x4AB6D0 / 0x4AB5A0 / 0x4AB760 / 0x4AB700 | для группы из одних `CEventInAir` |
| `CEventHandler::HandleEvents`, `CEventHandlerHistory::TakesPriorityOverCurrentEvent` / `RecordCurrentEvent`, `ComputeEventResponseTask` (EVENT_IN_AIR), `SetEventResponseTask` | 0x4C3F10, 0x4BC580 / 0x4BC4B0, 0x4C3A79, 0x4BC600 | история: временное событие и «прерванная задача» |
| `CPedIntelligence::GetActivePrimaryTask` | 0x4B85B0 | слоты 0..2 |
| `CTaskManager::SetTask` (слоты 1 и 3), `ManageTasks` | 0x681AF0, 0x681C10 | |
| `CPed::ProcessEntityCollision`, события урона при приземлении | 0x5E2D06..0x5E3094 | событие для хоста, без `AffectsPed`/расчёта урона |
| `CPed::GetLocalDirection` | 0x5DEF60 | |
| `CPed::SetPedState(PEDSTATE_IDLE)` из GetUp | 0x5E4500 | для 1 — только запись поля |

Типы задач: `CTaskSimpleGetUp` — **0xCD** (0x677F70; в `PedJump.h` было 0xCE — исправлено,
0xCE — другая задача), `CTaskSimpleFall` — 0xCF.

### Подробности по exe

- `CTaskSimpleFall::ProcessPed`: каждый кадр `bSlopePitch` IK и `bFallenDown`; пока клип
  KO_SKID_BACK играет — `StartAnim` (уже играющий клип: `SetCurrentTime(0)`, blend 0, delta 8,
  флаги |= PLAYING|BLEND_AUTO_REMOVE, &= ~FINISH_AUTO_REMOVE; иначе `BlendAnimation(группа, id, 8)`
  с теми же флагами; колбэк окончания) и `ProcessFall`. После клипа, когда пед стоит (или тонет):
  `шаг = _ftol(ts·0.02·1000)` (float, PC24); если `осталось ≤ шаг` — 0 и конец; иначе вычесть, и
  игроку (не арестован, `m_nPedState != 0x3F`, есть пад без `DisablePlayerControls`) при остатке
  > 500 мс (`m_nMaxPlayerDownTime`, 0x8D2EF4) — `500 − шаг`.
- `ProcessFall` — только для `bKnockedUpIntoAir`/`bKnockedOffBike`: в воздухе у игрока — петля
  FALL_BACK/FALL_FRONT с 0.667 с (или их запуск по первому partial-клипу после 0.8 его длины); при
  касании земли (`bIsStanding && !bWasStanding`) — скорость клипа 3 и снятие `bKnockedUpIntoAir`.
- `CTaskSimpleGetUp::StartAnim`: GETUP_FRONT, если на клампе есть клип с флагом 0x800
  (`ANIMATION_IS_FRONT`), иначе GETUP; `BlendAnimation(0, id, 1000)`, колбэк окончания (флаги,
  blend −1000, `m_Anim = 0`), `SetPedState(IDLE)`. `ProcessPed`: `bSlopePitch`; снятие
  `bStuckUnderCar` при клипе; `bFallenDown`, пока клипа нет или `время < длина·0.75`.
- Урон при приземлении (0x5E2D06): пороги 0.33 по горизонтали и −0.25 по z; при
  `m_nPedState == 1` — 0.66 и −0.375. Скорость относительно транспорта/педа/объекта, на которого
  приземлился (типы 2..4 — у порта это объекты). Если пед в прошлом кадре не стоял и
  (`|v.xy| > порог` без `bPushedAlongByCar` или `v.z < порога z`): пороги урона 0.25/−0.25, на
  `IsSoftLanding`-поверхности 0.375/−0.375; урон `max(0, z−v.z)·400 + max(0, |v.xy|−h)·100`, при
  `v.z < −0.6` — 500; направление `GetLocalDirection(−v.xy)` при |v.x| или |v.y| > 0.01, иначе 2;
  `CEventDamage(сущность, время, WEAPON_FALL 54, PED_PIECE_TORSO 3, направление)`. Иначе, если
  играет FALL_FALL и `v.z < ts·−0.016` — событие с уроном 15 и направлением 2. Дальше exe зовёт
  `CEventDamage::AffectsPed`, `CPedDamageResponseCalculator::ComputeDamageResponse` и кладёт
  событие в группу — это хост (урон, смерть, ответные задачи).

## Расхождения с gta-reversed (следую exe)

- `CPedGeometryAnalyser::IsInAir` (0x5F1DCA..0x5F1E15): сфера 0.15 на 1 м **ниже** позиции, и
  касание сферы значит «не в воздухе»; gta-reversed берёт сферу в позиции и возвращает «в
  воздухе», если она касается. Мутация «как в gta-reversed» ловится.
- `CPedIntelligence::GetActivePrimaryTask` (0x4B85B0) смотрит слоты 0, 1, 2; gta-reversed — три
  раза слот 0.
- `CEventHandler::HandleEvents` (0x4C3F86) зовёт `GetHighestPriorityEvent` один раз, до
  `TickEvents`; gta-reversed — дважды.
- `CTaskSimpleFall::StartAnim` (0x67CABA) и `ProcessFall` (0x678600): `SetCurrentTime(0)` и ручной
  флаг PLAYING; gta-reversed пишет `Start(0)`.
- `CEventScanner::ScanForEvents` и события урона `CPed::ProcessEntityCollision` в gta-reversed не
  реверснуты (вызов exe).

## Явные отличия порта от exe

- Событий в порту одно — `CEventInAir`. Остальные сканеры `ScanForEvents` (машины, педы, огонь,
  атракторы…), `CPedIntelligence::ProcessFirst` (в т. ч. `CPedStuckChecker` → EVENT_STUCK_IN_AIR,
  которое умеют прерывать `CTaskSimpleInAir`/`CTaskSimpleFall`), урон, смерть и скриптовые события
  не порождаются. Ветки `MakeAbortable` для них перенесены, где это одна-две проверки, но
  оракулом не исполнялись. Для «застрявшего в воздухе» хост может по-прежнему передавать
  `PedJumpInputs::currentEventType = 0x5D` (только проверка блока прыжка).
- Сам урон, `CEventDamage::AffectsPed`, ответ на событие урона (`CTaskComplexFallAndGetUp`,
  смерть) — хост; порт выдаёт только `PedFallDamage`.
- `CTaskSimpleGetUp::StartAnim`: машин в `CollisionWorld` нет, поэтому
  `CPedPlacement::IsPositionClearOfCars` всегда пуст, `m_pEntityIgnoredCollision` тоже — ветки
  «застрял под машиной» (урон `WEAPON_RUNOVERBYCAR`) нет.
- Звуки (`CPed::Say`, `AddAudioEvent`), `CEventSoundQuiet` в глобальную группу,
  `RecordEventForScript`, `CPlayerRelationshipRecorder`, взгляд — не переносились.
- «Прерванная задача» истории (`m_AbortedTask`) в порту — номер дерева, а не указатель: в exe
  указатель на удалённую задачу мог бы совпасть с новой из того же пула; порт этого не повторяет.
- Слоты 0 (физический ответ), 2 (постоянный ответ), 4 (задача по умолчанию) — не задачи порта:
  задача по умолчанию — `PlayerOnFoot` хоста; её `MakeAbortable(URGENT)` задаёт
  `PedIntelligence::defaultTaskAbortable` (true: нет вторичной задачи атаки).
- `PedJumpTask` без `PedIntelligence` (старый путь хоста) теперь доводит прыжок до падения и
  подъёма, но событий «в воздухе» без `PedIntelligence` нет, и `fallFallAnimation` для урона
  выставляет только `PedIntelligence::ManageTasks`.

## Интерфейс для хоста

Одна `sa::PedIntelligence` на педа вместо `std::optional<sa::PedJumpTask>`; она держит оба слота
(ответ на событие и прыжок) и группу событий. Не копируется; живёт меньше клампа (колбэки
ассоциаций указывают в задачи).

```cpp
#include "PedFall.h"

sa::PedJumpContext ctx{ped, player.State(), &pad /* nullptr у NPC */, clump, anims, physics, {}};
sa::PedIntelligence intelligence;
intelligence.nextScanTime = creationTimeMs + (rand() & 0x7FFF) * 3000 / 32768; // как CEventScanner(), или 0

// Кадр (порядок CWorld::Process: UpdateAnim всех, затем ProcessControl, затем коллизии):
pad.Update(controllerState);
clump.Update(timer.timeStep * 0.02f, onScreen);

sa::PlayerControlInputs in = /* как раньше */;
in.inTheAir = (ped.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0;
in.landing  = (ped.pedFlags[0] & sa::PedFlag::kIsLanding) != 0;
in.activeTaskType = intelligence.ActiveTaskType();        // PlayerOnFoot, 0xD3 прыжок, 0xF0 падение
const bool tasked = intelligence.HasActiveTask();
sa::PlayerControlOutputs out{};
if (!tasked) {                                           // активна задача по умолчанию PlayerOnFoot
    sa::AnimManagerMoveAnims moveAnims(anims, clump, player, stats.headingChangeRate);
    out = player.ProcessFrame(pad, in, moveAnims);
}
ped.currentRotation = player.State().currentRotation;
ped.moveState = static_cast<std::int32_t>(player.State().moveState);

ctx.in.timeStep = timer.timeStep;
ctx.in.timeInMilliseconds = timer.timeInMilliseconds;
ctx.in.statModifier = sa::JumpStatModifier(stats.fat, stats.muscle);
ctx.in.hasPlayerData = isPlayer;                          // + attached, megaJumpCheat, ...
physics.fallDamage.clear();
sa::PedPhysicsFrameInput phys{};
phys.timeStep = timer.timeStep;
phys.timeInMilliseconds = timer.timeInMilliseconds;
physics.ProcessFrame(ped, phys, [&](sa::PedPhysicsState& p, sa::PedPhysicsFrameInput& f) {
    intelligence.Process(ctx);                            // CPedIntelligence::Process: событие, задачи
    if (tasked || intelligence.HasActiveTask()) {         // PlayerOnFoot не шла: поворот и энергия
        sa::PlayerControlInputs turn = in;
        turn.inTheAir = (p.pedFlags[0] & sa::PedFlag::kIsInTheAir) != 0;
        turn.landing = (p.pedFlags[0] & sa::PedFlag::kIsLanding) != 0;
        player.CalculateNewHeading(turn);
        player.UpdateSprintEnergy(turn);
        p.currentRotation = player.State().currentRotation;
    }
    const sa::PedAnimShift s = sa::PedAnimShiftToWorld(clump.movement.x, clump.movement.y,
        p.matrix.right, p.matrix.forward, p.groundNormal);
    f.rootShiftX = s.x;
    f.rootShiftY = s.y;
});
if (out.jumpRequested) {                                  // SetTask в Zelda: ProcessPed — со следующего кадра
    intelligence.StartJump(ctx);
}
for (const sa::PedFallDamage& d : physics.fallDamage) {
    // CEventDamage(d.entity, d.timeInMilliseconds, WEAPON_FALL, PED_PIECE_TORSO, d.direction):
    // AffectsPed, урон d.damage, смерть и ответ на событие — хост.
}
if (ctx.slopePitch) { /* CPedIK bSlopePitch: падение и подъём ставят его каждый кадр */ }
```

Точнее exe (PlayerOnFoot внутри `CPedIntelligence::Process`, после событий): в хуке звать
`intelligence.ProcessEvents(ctx)`, затем `PlayerOnFoot` (Zelda, SetRealMoveAnim), если
`!intelligence.HasActiveTask()`, затем `intelligence.ManageTasks(ctx)` (без дерева он только
обновляет `physics.fallFallAnimation`). С порядком выше (PlayerOnFoot до физики) в кадр, когда
пед сошёл с края, отработает ещё и PlayerOnFoot — так было и раньше с прыжком.

Что меняют задачи падения: `ped.pedFlags` (`bFallenDown` [2] 0x100000 каждый кадр,
`bKnockedUpIntoAir` [1], `bStuckUnderCar` [3] 0x8, `bIsInTheAir` — сканер снимает у стоящего),
`ped.pedState` (GetUp → 1), ассоциации клампа (FALL_GLIDE, FALL_FALL, KO_SKID_BACK, GETUP,
GETUP_FRONT, FALL_BACK/FRONT), `ctx.slopePitch`, `physics.fallFallAnimation`. Читают: позицию,
флаги, `damageEntity`, `entityFlags`, `pedState`, `pedType`, пад игрока (`disablePlayerControls`),
мир коллизий (линия и сфера `IsInAir`), поверхности (`IsSoftLanding`).

## Проверка

- `ped_fall_behavior` (без exe и данных): падение с 30 м (событие → `CTaskComplexInAirAndLand`,
  FALL_FALL, `CTaskSimpleFall`, `CTaskSimpleGetUp`, урон > 50, `bSlopePitch`, PEDSTATE_IDLE, пед
  снова стоит), с 2 м (только `CTaskSimpleLand`), стоящий пед (нет задачи, сканер снимает
  `bIsInTheAir`), `nextScanTime`, прыжок на полу без ответа на событие, `GetLocalDirection`.
- `ped_fall_executable_comparison` (`-DSA_FALL_EXE=<gta_sa.exe> -DSA_FALL_DATA=<content>`, с
  `SA_GTA_REVERSED_ROOT` — проверка ревизии и хешей исходников): `tools/prepare_ped_fall_oracle.py`
  (на базе оракула прыжка) исполняет в Unicorn 2.1.4 настоящий `CPedIntelligence` (конструктор
  0x607140), а вместо `CPedIntelligence::Process` — трамплин: кусок `ScanForEvents`
  0x607ECE..0x607F5A, `CEventHandler::HandleEvents`, `CTaskManager::ManageTasks`; `CEventGroup::Add`
  педа, клоны событий (пул событий — свой заголовок `CPool` на 0xB744AC, чтобы работало inline
  освобождение), `Fall`/`GetUp`, задачи прыжка, `CAnimManager`, физика — без изменений. Заглушки
  сверх оракула прыжка: CRT `rand` (первое время скана), `CEventGroup::Add` глобальной группы,
  `CEventDamage` (конструктор, `AffectsPed` = false — урон не доходит до группы; сами события
  урона записываются в 0x5E2F23/0x5E2FF0). Сцены (160, до 420 кадров, ts 0.33…2): сход с уступа
  0.8–25 м пешком (walk/run/sprint) на пол, пандус вверх/вниз, крутой STEEP_SLIDYGRASS/CLIFF и
  произвольные поверхности; прыжок с уступа; старт в воздухе 1.6–26 м над полом/склоном, в т. ч.
  брошенный с горизонтальной скоростью до 0.8; прыжки на ровном полу (повторные); каждая восьмая
  — на трёх настоящих .col; игрок/NPC, `m_nPedState` 1/0, `DisablePlayerControls`,
  `bKnockedUpIntoAir`. После каждого кадра побитово: события урона (сущность, величина,
  направление), всё состояние физики педа + `m_nPedState`, повороты, бит IK `bSlopePitch`, сдвиг
  анимаций, группа событий (`m_nTimeActive` каждого), история (временное событие, прерванная
  задача), оба слота (все поля каждой задачи, ссылки на ассоциации), весь список ассоциаций с
  колбэками.
  Итог: **160 сцен, 35 613 кадров, 235 742 проверки, 0 расхождений**; 22 047 кадров с ответом
  на событие «в воздухе»; активный лист: 17 953 в полёте, 4 782 приземление, 5 510 лежит
  (`CTaskSimpleFall`), 3 054 подъём, 1 252 разбег, 36 HitHead; 91 событие урона (69 удар —
  направления 0/1/2/3, 22 «FALL_FALL, 15»). Генерация фикстуры ≈ 3–4 мин.
- Мутации (MSVC 19.44 `/fp:precise`, на этой фикстуре, исходники восстановлены и сверены хешем):
  ловятся 20 из 25 — 500 мс игрока, порог 0.75 подъёма, `SetPedState(IDLE)`, blend −1000 в
  колбэке подъёма, граница `≤ шаг`, линия 1.5 м и сфера `IsInAir` (в т. ч. «как в
  gta-reversed» и сфера при прыжке), `UnTick`, время жизни события, «последнее событие»,
  множители урона ×100/×400, порог IDLE по горизонтали и по z (−0.375), мягкая поверхность,
  `bWasStanding`, 500 при `v.z < −0.6`, смещение π/4 направления, Fall → GetUp, порог −0.4. Не
  ловятся 5: delta 8 у уже играющего KO_SKID_BACK (такого клипа к началу падения не бывает),
  `ts·0.02·1000` против `ts·20` (одинаковые целые на данных), исключение
  `CTaskComplexInAirAndLand` в `AffectsPed` и «текущее событие» при снятии `bIsInTheAir`
  (наблюдаемо эквивалентны: новое событие выбрасывается историей / флаг уже снят задачей),
  порог −0.016 FALL_FALL (граничные скорости не встретились).
- CTest: 44/44 зелёные с оракулами fall, jump (те же 200 сцен / 62 551 проверка, 0
  расхождений), ped physics, ped objects, PlayerControl, AnimBlend, AnimManager и др.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_FALL_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_FALL_DATA=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure
```

Отладка: `SA_PED_FALL_VERBOSE=1` печатает обе строки первого расхождения, `SA_PED_FALL_TRACE=1` —
каждую прочитанную строку фикстуры.

## Не проверено

- Ветки, до которых не доходят сцены: `ProcessFall` в воздухе (сбитый машиной игрок в полёте,
  FALL_BACK/FALL_FRONT — у порта нет сбивающих событий), `MakeAbortable` для событий урона,
  смерти, воды, скрипта, EVENT_STUCK_IN_AIR; «прерванная задача» истории (с одними
  `CEventInAir` она не ставится: при активном ответе `AffectsPed` ложен); `StartAnim` падения с
  `ANIM_ID_NO_ANIMATION_SET` (байк); переполнение группы (16 событий).
- Урон при приземлении на объект (скорость опоры) — сцены оракула только со зданиями; на
  поверхности `IsSoftLanding` — только если такой материал попал на реальные .col.
- `nextScanTime` с настоящим `rand()` CRT (оракул сканирует с первого кадра).
- Реальный FPU против Unicorn (`fpatan` в `GetLocalDirection` — через binary64 `atan2`),
  UE-хост, Linux, производительность.
