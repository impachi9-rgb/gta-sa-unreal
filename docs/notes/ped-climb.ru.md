# Лазание пешего педа (PedClimb)

Ветка `agent/climb` (от main `475386a`, затем слит main `c11ef32` с падением и подъёмом). Порт
`CTaskSimpleClimb` и веток лазания задач прыжка exe. Источник истины — gta_sa.exe 1.0 US
(sha256 `237dcd1b…e059`), имена — gta-reversed `afbc26d7` (только карта имён; расхождения ниже).

Новые файлы: `Source/SaGameCore/Public/PedClimb.h`, `Private/PedClimbInternal.h`,
`Private/PedClimbMath.h`, `Private/PedClimbScan.cpp` (поиск уступа, модели сфер, модификаторы),
`Private/PedClimbTask.cpp` (задача, хуки камеры, ветки InAir/InAirAndLand, доступ для хоста),
`tests/ped_climb_behavior.cpp`, `tests/ped_climb_comparison.cpp`,
`tools/prepare_ped_climb_oracle.py`.

Изменённые общие файлы (минимально):

- `PedJump.h`: `#include "PedClimb.h"`, поле `PedJumpInputs::climb` (`PedClimbInputs`),
  `friend struct PedClimbAccess` в `PedJumpTask`, комментарий.
- `PedJumpInternal.h`: у `SimpleJump` вместо `bool climbEntity` — поля находки
  (`climbPos/Angle/Surface`, `climbEntity` — индекс CollisionWorld, −1 нет); у `InAir` — те же
  поля и `ClimbTest`; у `Complex` — виртуальный `ControlSubTask` (по умолчанию «оставить») и
  `climbModels` (модели сфер у корня дерева, в экземпляре; глобалов нет); у `InAirAndLand` —
  перекрытие `ControlSubTask`.
- `PedJumpSimple.cpp`: в `SimpleJump::ProcessPed` вызов `TestForClimb`; проверки `climbEntity < 0`
  в `Launch`; все `return false` в `InAir::ProcessPed` идут через `ClimbTest` (0x680A7A).
  **Исправление прыжка**: `Launch` у педа, стоящего на объекте (`m_standingOnEntity`, 0x679CC8),
  всегда задаёт горизонтальную скорость и прибавляет скорость объекта. Раньше в порте не было
  объектов; оракул лазания на ящиках это поймал.
- `PedJumpTasks.cpp`: `ParentsControlChildren` (0x681A80) в каждом проходе `ManageTasks` (перед
  заменой — `MakeAbortable(urgent, без события)` старой подзадачи, как в exe);
  `CreateSubTask(TASK_SIMPLE_CLIMB)`; копирование `m_bInvalidClimb` в новый `InAirAndLand`.
- `PedFallEvents.cpp` (`PedIntelligence::IsInAir`, 0x5F1D09): простейшая задача активного дерева —
  `CTaskSimpleClimb` → «не в воздухе», CEventInAir лезущему не приходит.
- `PedPhysics.h`: поле `PedPhysicsState::climbTaskHeight` (GetTaskClimb: −1 или
  m_nHeightForPos). `PedPhysicsWorld.cpp` (`CheckCollision` 0x54D977) и `PedPhysicsCollision.cpp`
  (`SpecialEntityPreCollisionStuff` 0x5E3E64): bSkipLineCol у лезущего игрока.
- `tests/ped_jump_comparison.cpp`, `tests/ped_fall_comparison.cpp`: по одной строке —
  `in.climb.currArea = 1`. Оракулы прыжка и падения заменяют `TestForClimb` заглушкой «уступа
  нет»; порт без поиска (как в интерьере) ей эквивалентен: заглушка не пишет выходы, как и не
  вызванный поиск.
- `docs/notes/ped-jump.ru.md` — раздел о лазании заменён ссылкой сюда.
- `CMakeLists.txt` — дописаны в конец исходники, тест и опции `SA_CLIMB_EXE`/`SA_CLIMB_DATA`.

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CTaskSimpleClimb` ctor / dtor | 0x67A110 / 0x67A1D0 | раскладка 0x30 байт, `m_nFallAfterVault = −1` |
| `ProcessPed` | 0x680DC0 | полностью, кроме сущностей-машин |
| `MakeAbortable` | 0x67A280 | событие с приоритетом < 71 (CEventInAir — 61) живого педа не прерывает (здоровья в порте нет: пед жив); иначе delta −4, колбэк по умолчанию, v = (0, 0, −0.05) |
| `StartAnim` | 0x67DBE0 | все высоты; `SetMoveAnim` игрока (0x609490) пуст |
| `DeleteAnimCB` | 0x67A380 | `ClimbDeleteCallback` |
| `TestForClimb` / `ScanToGrab` / `ScanToGrabSectorList` | 0x6803A0 / 0x67FD30 / 0x67DE10 | здания и объекты (списки машин пусты) |
| `TestForStandUp` / `TestForVault` | 0x680570 / 0x6804D0 | |
| `CreateColModel` | 0x67A890 | 4 модели сфер, сверены с exe побитово |
| `GetCameraTargetPos` / `GetCameraStickModifier` | 0x67A390 / 0x67A5D0 | `PedClimbCameraHooks` |
| `CTaskSimpleJump::ProcessPed` (ветка лазания) | 0x680C60 | |
| `CTaskSimpleJump::Launch` (стоя на объекте) | 0x679CC8 | |
| `CTaskSimpleInAir::ProcessPed` (тест уступа) | 0x680A7A | |
| `CTaskComplexInAirAndLand::ControlSubTask` | 0x67D230 | |
| `CTaskComplexJump::CreateSubTask` (CLIMB, IN_AIR_AND_LAND) | 0x67DA84, 0x67D9C2 | |
| `CTaskManager::ParentsControlChildren` | 0x681A80 | MakeAbortable(urgent) у InAir — без утопления ничего не делает (0x678DC0) |
| `CPedGeometryAnalyser::IsInAir` (ветка лазания) | 0x5F1D09 | |
| `CStats::GetFatAndMuscleModifier` STAT_MOD_0 / STAT_MOD_1 | 0x559B0A / 0x559B41 | `ClimbFatModifier`, `ClimbSpeedModifier` |
| `CPad::GetJump` / `GetExitVehicle` | 0x540750 / 0x5400D0 | внутри PedClimbTask.cpp |
| `CPlaceable::SetOrientation(0, 0, a)` → `CMatrix::SetRotate` | 0x439A80 → 0x59B120 | со знаковыми нулями (right.z = −0) |
| `CPhysical::CheckCollision`, `CPed::SpecialEntityPreCollisionStuff` (лазание) | 0x54D977, 0x5E3E64 | bSkipLineCol |

## Расхождения с gta-reversed (следую exe)

- 0x67A5D0 (`GetCameraStickModifier`): высота падения после перелезания считается **один раз**
  (пока `m_nFallAfterVault < 0`) и от точки со смещением **vault** (0.5 м), а не at-edge;
  результат `ftol` пишется в int8 (переполнение возможно, как в exe). Для `CLIMB_IDLE` берётся
  направление **переданной сущности** (камера передаёт педа, 0x523E4D), а не уступа; порог
  `β + π/2 + 0.2` — одна константа 1.7707964 (0x8705C0).
- 0x6811CC (`ProcessPed`, точная подстройка): скорость `Δ/ts` **не** ограничивается 0.2 (в
  gta-reversed это NOTSA-исправление); в грубой — ограничение есть.
- 0x681172: при завершении с перелезанием `v = forward · 0.02` (умножение), у gta-reversed
  `forward / 50`.
- 0x67DE10: ранний возврат `(CEntity*)1` для кусков 0–4 и 10 совпадает по результату, но в exe
  проверка кусков 4/10 идёт после проверок «ниже/позади», CanClimb и т. п. (то же множество).
  Сумма квадратов расстояния до центра сущности — `(dx² + dz²) + dy²`.
- 0x6800ED: при `(CEntity*)1` позиция педа, сдвинутая на `pedPosition`, не возвращается
  (в режиме лазания `pedPosition` не задан — недостижимо, но перенесено как есть).
- 0x67D2A4: порог высоты в `InAirAndLand::ControlSubTask` — `1.4f − 0.3f` (вычисляется).

## Явные отличия порта от exe

- Машины (поезда, лодки, `m_pEntityIgnoredCollision`, `TestForVault` у машины) — в мире их
  нет. Задача плавания (`GetTaskSwim`) считается отсутствующей.
- Звуки и события: `StartSpeech` (CJ кряхтит), `CEventSoundQuiet(50)` по окончании — нет.
- NPC, закончивший лазание, в exe вызывает `CPed::SetMoveAnim` (0x5E4A00); порт, как и
  оракул, — пустой `CPlayerPed::SetMoveAnim`. Для игрока это точно.
- Там, где exe разыменовал бы пустой `m_pAnim` (грубая/точная подстройка, StartAnim без клипа),
  порт пропускает действие.
- `CPad::bDisablePlayerEnterCar` (+0x119) — вход `PedClimbInputs::disablePlayerEnterCar`.
- Движущийся уступ: объекты в порте неподвижны; скорость опоры (`GetSpeed`) для нестатичного
  объекта с bDisableCollisionForce считается, но не проверена оракулом.
- Поля `pos/angle/surface` у `CTaskSimpleJump`/`CTaskSimpleInAir` exe не инициализирует (память
  пула задач); порт — нули (так же, как пул оракула).

## Интерфейс для хоста

Всё как в `ped-jump.ru.md` и `ped-fall.ru.md` (`sa::PedIntelligence`), плюс:

```cpp
#include "PedClimb.h"

jumpCtx.in.climb.currArea = currArea;                         // CGame::currArea: 0 — снаружи
jumpCtx.in.climb.fatModifier = sa::ClimbFatModifier(stats.fat);
jumpCtx.in.climb.speedModifier = sa::ClimbSpeedModifier(stats.fat, stats.muscle);
jumpCtx.in.climb.animGroup = playerInputs.animGroup;          // m_nAnimGroup (IDLE в конце)

// Лазание — подзадача дерева прыжка в слоте PRIMARY (PedIntelligence::StartJump), отдельного
// слота не нужно (так в exe: CTaskComplexJump -> CTaskSimpleClimb). Если хост удаляет дерево сам,
// не через Process, — сбросить GetTaskClimb:
ped.climbTaskHeight = -1;

// RpAnimBlendClumpUpdateAnimations пишет сдвиг корня в m_vecAnimMovingShiftLocal, который читает
// тест SkipPhysics в CPed::ProcessControl (стоящий без движения NPC):
ped.animMovingShiftLocalX = clump.movement.x;
ped.animMovingShiftLocalY = clump.movement.y;

// Камера (после CWorld::Process): GetTaskClimb — дерево активного слота (событие, иначе PRIMARY).
const sa::PedJumpTask* active = intel.ResponseTask() ? intel.ResponseTask() : intel.PrimaryTask();
sa::FollowCameraPed camPed = ...;
camPed.climbing = sa::PedClimbActive(active);
sa::PedClimbCameraHooks hooks(active, ped, physics);
camera.ProcessFrame(pad, camPed, camIn, collisionWorld, &hooks);
```

Что меняет лазание: `ped.matrix` (поворот `SetOrientation`, позиция при смене позы),
`moveSpeed`, `pedFlags[0]` (стояние, в воздухе, посадка), `currentRotation`/`aimingRotation` в
`PedPhysicsState` **и** в `PlayerPedState` (хост, копирующий поворот из PlayerControl, получает
поворот уступа), `moveState` = STILL и `moveBlendRatio` = 0 в конце, ассоциации CLIMB_*,
IDLE группы педа, `climbTaskHeight`. Активная задача — по-прежнему 0xD3 (прыжок). Пад: прыжок
(квадрат) держать — подтягивание с виса; `JumpJustDown` — из CLIMB_STAND_FINISH и т. п.;
треугольник (выход из машины) — отпустить уступ.

## Проверка

- `ped_climb_behavior` (без exe и данных): модификаторы STAT_MOD_0/1; модели сфер; игрок прыгает
  к блоку 1.6 м на синтетических клипах — вис/подтягивание до стояния у края, задача кончается,
  пед стоит наверху, `climbTaskHeight == −1`; блок 2.6 м: снаружи залезает, при `currArea = 1`
  поиска нет и пед остаётся внизу; стена 6 м не хватается; хуки камеры без задачи ничего не меняют.
- `ped_climb_executable_comparison` (`-DSA_CLIMB_EXE=<gta_sa.exe> -DSA_CLIMB_DATA=<content>`, с
  `SA_GTA_REVERSED_ROOT` — ревизия и хеши исходников, включая TaskSimpleClimb*):
  `tools/prepare_ped_climb_oracle.py` поверх оракула прыжка исполняет в Unicorn настоящие
  `TestForClimb`/`ScanToGrab`/`ScanToGrabSectorList`, `CreateColModel`, `CTaskSimpleClimb`
  целиком, `GetTaskClimb` (его читает физика педа в `CheckCollision` и
  `SpecialEntityPreCollisionStuff`), `ParentsControlChildren`, `CPad::GetJump/JumpJustDown/
  GetExitVehicle` и хуки камеры; объекты — как в оракуле объектов (`CObjectData::SetObjectData`
  на строках object.dat — неподвижные или с порогом выкорчёвывания — на модели-ящике), второй
  `ProcessControl` отложенного педа. Заглушки сверх оракулов прыжка и объектов: atexit
  статической матрицы `ScanToGrabSectorList` (guard 0xC19630 выставлен заранее),
  `CPed::SetMoveAnim` (пустая, как у игрока). Сцены (240 × до 300 кадров): стены/блоки
  0.4–3.3 м (коробки и треугольники, иногда с потолком над краем), низкие блоки 0.9–1.6 м,
  заборы 0.05–0.3 м с перепадом 0–6 м за ними, край крыши снизу (с парапетом) и с крыши,
  высокие стены 3.4–6 м, неприлезаемые поверхности (CanClimb = 0), наклонный верх, стены под
  углом 30–80°, ящики-объекты, каждая восьмая — настоящая .col здания перед педом;
  игрок/NPC, forceClimb −1/0/1, `currArea` 0/3, fat/muscle (STAT_MOD_0 = 0, 1, 2), пад:
  держать/нажимать/поздно/без прыжка/треугольник, шаг 0.33…2 с джиттером. После каждого кадра
  побитово: состояние физики педа, повороты, сдвиг клампа, дерево задач, поля лазания (находки
  SimpleJump и InAir, все поля CTaskSimpleClimb), все ассоциации с колбэками, а пока пед лезет —
  выходы `GetCameraTargetPos` и `GetCameraStickModifier` для случайных α, β и стиков. Плюс 4
  модели сфер и 309 пар (fat, muscle) модификаторов.
  Итог: **240 сцен (107 с лазанием, 34 с объектами), 22 392 кадра, 7 996 кадров лазания и
  столько же вызовов хуков камеры, 0 расхождений**; позы: GRAB 933 кадра, PULLUP 958,
  STANDUP 4 107, VAULT 1 998; встречаются все клипы CLIMB_JUMP/IDLE/PULL/STAND/STAND_FINISH/
  JUMP_B/JUMP2FALL; неудачные уступы — угол −9999.9 (нет места встать) и `m_bInvalidClimb` у
  InAirAndLand; отпускание треугольником; лазание на объекты (≈ 1 200 кадров).
- Найдено оракулом по пути: тестовые хосты прыжка не задавали `animMovingShiftLocal`
  (SkipPhysics NPC расходился на 0.008 в `lastCollisionPosn`) — в сравнении лазания задаётся,
  в интерфейсе описано; `Launch` на объекте — исправлен.
- Мутации (MSVC 19.44, исходники восстановлены, сверено хешами): ловятся порог точной подстройки
  0.1, четверть шага, предел 0.2, `/50` вместо `·0.02`, порог высоты хвата в воздухе (1.1),
  точка высоты падения после перелезания (vault, не at-edge), знак нуля в `SetRotate`,
  ограничение 0.2 в точной подстройке «как в gta-reversed», скорость клипов STAT_MOD_1, угол
  −9999.9, `ParentsControlChildren`. Не ловятся: пороги 0.05 плоскости и 0.3 обращённости
  стены, порядок суммы квадратов расстояния, куски 17 и 6/12/18 для толстого игрока, угол педа
  для плоской находки (его перекрывает тест края), порог vz −0.2 в воздухе, bSkipLineCol на
  объектах (его сбрасывает следующее касание здания) — значений на этих границах в данных нет.
- CTest: все тесты зелёные с оракулами прыжка, падения, физики педа, объектов и лазания.

## Не проверено

- Уход по счётчику `m_nGetToPosCounter` (не дотянуться до позы > 1000 мс, CLIMB_IDLE > 500 мс) в
  фикстуре не случился; NPC, заканчивающий лазание (`CPed::SetMoveAnim`); подвижные уступы
  (`GetSpeed` объекта); машины.
- CEventInAir во время лазания (`IsInAir` → «нет» по дизассемблеру, оракулом не гонялось);
  здоровье/смерть в `MakeAbortable`.
- UE-хост (не трогал), реальный FPU против Unicorn (fsin/fcos/fpatan через binary64), Linux.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_CLIMB_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_CLIMB_DATA=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure
```

Отладка: `SA_PED_CLIMB_VERBOSE=1` — полные строки первого расхождения, `SA_PED_CLIMB_TRACE=1` —
каждая строка фикстуры.

## Камера на подъёме между шагами (баг 137)

Хуки камеры (`GetCameraTargetPos` 0x67A390) считают цель по состоянию шага: точка у уступа по
времени анимации. Хост рисует кадры между шагами 30 Гц, интерполируя педа, и камера шла за
интерполированной позицией — а во время подъёма за целью последнего шага без интерполяции. Отсюда
ступеньки 30 Гц на высокой частоте кадров и рывок в конце подъёма: в последнем кадре подъёма цель
стоит у края («встал»), в первом после него камера возвращалась к интерполированной позиции
висящего педа. Теперь цель камеры шага (`FPedPose::CameraTarget`: позиция педа или
`GetCameraTargetPos`, как её читает `CCam::Process` 0x527332 после `CWorld::Process`) снимается в
`SnapshotPed`, и кадр между шагами берёт её интерполяцию (`FDrawnClimbHooks`); на границах шагов
цель та же, что у exe. Модификатор стика (`GetCameraStickModifier`) не менялся.

`ped_climb_behavior` (`CameraTargetThroughClimb`, синтетический блок 1.6 м): цель за шаг сдвигается
не больше 0.06 м во время подъёма и на 0.10 м в конце, тогда как прежний кадр в конце уходил на
1.14 м (расстояние от цели до висящего педа). В начале подъёма цель exe прыгает на 0.64 м за
один шаг (сразу к уступу) — это сама `GetCameraTargetPos`; в порте этот прыжок теперь размазан по
шагу, как отрисовка педа. Трассы и кадров оригинала на подъёме нет: записывающий плагин требует
ручной игры, а `capture_original.ps1` снимает статичные кадры. Нужен инструмент: запись трассы
оригинала по заданному вводу (бот ввода в ASI) — тогда цель камеры при подъёме можно сравнить.
В игре не проверялось; сценария подъёма нет (у спавна CJ в IPL не найдено объекта для подъёма).
