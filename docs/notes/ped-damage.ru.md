# Здоровье, урон от падения и смерть пешего педа (PedDamage, PedDeath)

Ветка `agent/p4-leftovers` (от main `7f1f8ef`). Источник истины — gta_sa.exe 1.0 US
(sha256 `237dcd1b…e059`); gta-reversed `afbc26d7` — карта имён и раскладок. Где они расходятся,
порт следует exe (ниже).

## Что перенесено

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| Поля здоровья CPed: `m_fHealth` +0x540, `m_fMaxHealth` +0x544, `m_fArmour` +0x548, `m_nLastWeaponDamage` +0x760, `m_pLastEntityDamage` +0x764, время +0x768, кровотечение +0x72F, `m_nDeathTime` +0x750 | — | `PedPhysicsState` |
| `CEventDamage::AffectsPed` | 0x4B35A0 | `DamageAffectsPed` |
| `CPhysical::CanPhysicalBeDamaged` (таблица 0x544954) | 0x5448B0 | внутри |
| `CPedDamageResponseCalculator` ctor / `ComputeDamageResponse` / `AccountForPedDamageStats` / `AccountForPedArmour` / `ComputeWillForceDeath` / `ComputeWillKillPed` | 0x4AD3F0 / 0x4B5AC0 / 0x4AD430 / 0x4AD550 / 0x4AD610 / 0x4B3210 | `ComputeDamageResponse` |
| Урон при приземлении: `CEventDamage` → `AffectsPed` → `ComputeDamageResponse(speak=1)` калькулятором без речи → `CEventGroup::Add` | 0x5E2F23..0x5E2FAC, 0x5E2FF0..0x5E3071 | `PedIntelligence::ReceiveLandingDamage` |
| `CEventGroup::Add` урона, `CEventHandler::HandleEvents` для групп из `CEventInAir` и `CEventDamage` (приоритеты 61/65, история временного/постоянного события) | 0x4AB420, 0x4C3F10, 0x4BC580 | `PedFallEvents.cpp` |
| `CEventHandler::ComputeDamageResponse` для урона от мира пешему педу | 0x4C0170 (ветки 0x4C0838, 0x4C0987, 0x4C0A1C) | `PedIntelligence::RespondToDamage` |
| `CEventDamage::ComputeDeathAnim` (пешком, падение/утопление) | 0x4B3A60 | там же |
| `SetEventResponseTask` для непостоянного события: временный слот очищается, `CTaskComplexDie` — в `TASK_PRIMARY_EVENT_RESPONSE_NONTEMP` | 0x4BC600 | `PedIntelligence::persistent_` |
| `CTaskComplexDie` (MakeAbortable, CreateFirstSubTask, CreateNextSubTask), `CTaskSimpleDie` (StartAnim, ProcessPed, MakeAbortable, колбэк), `CTaskSimpleDrown` | 0x6300D0 / 0x6302D0 / 0x6301E0, 0x637520 / 0x6397E0 / 0x62FBA0 / 0x62FC10, 0x639900 | `PedDeath.cpp` |
| `CPed::ClearAll`, `CPed::StopNonPartialAnims` | 0x5E5320, 0x5DED10 | `PedDeath.cpp` |
| `MakeAbortable` урона у задач прыжка/падения: `CTaskComplexJump` (смертельное падение), `CTaskSimpleFall` (здоровье < 1), `CTaskSimpleGetUp` (смертельный урон; урон старше трёх кадров не отпускает клип) | 0x67A080, 0x6783E6, 0x678028 | `PedJumpTasks.cpp`, `PedFallTasks.cpp` |

Типы задач: `CTaskComplexDie` — 0xD9, `CTaskSimpleDie` — 0xD4, `CTaskSimpleDrown` — 0xD5 (по
`GetTaskType` из vtable). `CEventDamage`: тип 9, приоритет 65, время жизни 0.

## Как это работает (по exe)

- Урон при приземлении: множитель статов — у игрока ×0.33, у остальных ×`m_fDefendWeakness`.
  Броня падение и утопление не принимает (0x4AD57B). `ComputeWillKillPed`: чит бессмертия
  защищает только от оружия (`weapon < 0x2F`), падение (0x36) и утопление (0x35) им не
  закрыты. Калькулятор из `ProcessEntityCollision` создан с `bSpeak = 0`, поэтому «падение
  оставляет не меньше 5 HP» не действует: остаток меньше 1 — смерть, здоровье 0.
- Порог смерти: при `v.z < −0.6` за шаг урон 500 → у игрока 165 > 100. Гравитация 0.008 за
  шаг: такая скорость набирается примерно за 22 м свободного падения. 15 м — около 31 HP.
- Событие урона ждёт в группе, пока активная задача не согласится прерваться (URGENT):
  `CTaskSimpleInAir` и `CTaskSimpleLand` отказывают, `CTaskSimpleFall` соглашается при
  здоровье < 1. Несмертельный урон от мира ответной задачи не даёт (WEAPON_FALL — не
  оружие, анимация не вычислена, 0x4C06D9).
- Смертельный: `CTaskSimpleFall::MakeAbortable` уже отпустил клип и выставил «закончено»
  к моменту, когда `ComputeDamageResponse` смотрит на задачу, поэтому exe выбирает
  `FLOOR_HIT_F`/`FLOOR_HIT` (blend 4). Затем `CTaskComplexDie` → `CTaskSimpleDie`: `ClearAll`,
  здоровье 0, `StopNonPartialAnims`, `PEDSTATE_DIE` (0x36); по окончании клипа, если пед
  стоит (или в воде / без коллизии), — `CEventDeath` (`PedJumpContext::deathEvent`).

## Расхождения с gta-reversed (следую exe)

- `CEventHandler::ComputeDamageResponse`, ветка `TASK_SIMPLE_FALL` (0x4C0938): при законченном
  падении без «переднего» клипа exe всё равно умирает с `FLOOR_HIT` (0x4C097B → 0x4C0A1C);
  gta-reversed делает `break` и задачи смерти не создаёт.
- Ветка `TASK_SIMPLE_GET_UP` (0x4C0987): exe сначала смотрит клип с прогрессом < 0.5
  (GETUP_FRONT → FLOOR_HIT_F), иначе при `m_bHasPedGotUp` — `ComputeDeathAnim`, иначе
  FLOOR_HIT(_F); gta-reversed проверяет `m_bHasPedGotUp` в другом порядке.
- `CTaskSimpleDie::StartAnim` (0x63756A) снимает у ассоциации только флаг 0x8; gta-reversed
  маскирует набор флагов.
- `CWeaponInfo` для 0x35/0x36 (строк в weapon.dat нет) остаётся `WEAPON_FIRE_MELEE`
  (`CWeaponInfo::Initialise` 0x5BF750), поэтому бронежилет от падения/утопления не защищает.

## Явные отличия порта от exe

- Источник урона — здание/объект, никто, сам пед (утопление игрока) или **другой пед**
  (`DamageSource::Ped` + `PedDamageAttacker`, ветка `agent/weapons`): проверка задачи убийства
  у GANG2 (тип 8) при уроне игроку оружием ≥ 0x10, правила групп (не-игрок из группы жертвы урона
  не наносит, кроме взрыва), «десятая доля, не больше 12.5» для своей группы игрока, члена группы
  игрока (0x601D10) и миссионного педа; `ComputeWillForceDeath` (0x4AD610) — катана добивает
  (ход 11; удар 2 — `rand & 1`, иначе `(rand & 7) == 0`), выстрел в голову (часть 9) убивает
  при прицельном выстреле игрока (`m_nTargetBone == 5` или свободный прицел), снайперской/охотничьей
  винтовкой, в машине, иначе один раз из восьми; взрывчатка сбивает насмерть при
  `damage + 1 > health` и флаге `CLocalisation` (0x56D2C0); хаос +1 за удар игрока больше 3;
  отчёт группе игрока (0x5F6A10). Не перенесены события с `m_bAddToEventGroup = false`
  (проверки глушителя и стелс-убийства в `AffectsPed`), `CWeapon::GenerateDamageEvent`
  (0x73A530) с выбором анимаций попадания/смерти (`CEventDamage::ComputeDamageAnim` 0x4B3FC0,
  `ComputeDeathAnim` 0x4B3A60) и реакция на событие урона.
- Звуки (`CPed::Say` 0x158/0x159/0x165, `SayDeathSample`, хруст), кровь при падении,
  `AnnoyPlayerPed`, `MakeGroupRespondToPlayerTakingDamage`, `CEntity::SetIsStatic(false)` для
  урона, `RecordEventForScript`, `CEventDamage::ComputeAnim` для оружия ближнего боя — хост
  или не перенесено (`PedDamageWorld::said/annoyed/groupResponds` сообщают, что вызвал бы exe).
- Ответ на `CEventDeath` (`PEDSTATE_DEAD`, экран «WASTED», `CGameLogic` и возрождение в
  больнице с потерей оружия/денег) не перенесён: CJ лежит, задача смерти остаётся.
- `GetBonePosition(BONE_HEAD)` в `ComputeDeathAnim` — z головы прошлого отрисованного кадра
  (`PedJumpContext::headZ`; exe тоже берёт матрицы последнего обновления иерархии).
- Максимальное здоровье игрока в exe — `CStats::GetFatAndMuscleModifier(STAT_MOD_MAX_HEALTH)`
  (0x559E05: стат × 0.001 × 176, при 569 — 100.144); хост пока даёт 100 (статов нет).

## Проверка

- `ped_damage_executable_comparison` (`-DSA_DAMAGE_EXE=<gta_sa.exe>`):
  `tools/prepare_ped_damage_oracle.py` исполняет в Unicorn настоящие конструктор
  `CEventDamage`, `AffectsPed`, конструктор калькулятора и `ComputeDamageResponse` со всеми
  вызовами на синтетическом `CPed` (заглушки — ссылки `CEntity`, `AnnoyPlayerPed`, `Say`,
  `GetTaskJetPack`, `AreInSameGroup`, `MakeGroupRespondToPlayerTakingDamage`; все
  записываются). 20 000 случайных сцен: оружие 0x36/0x35/0/1/0x2E, источник здание/объект/
  нет/сам пед, игрок в фокусе/другой/нет, здоровье, броня, флаги неуязвимости и защиты,
  жилет, читы, статы, группы; плюс 20 000 сцен с педом-источником (оружие ближнего боя,
  стрелковое, взрывчатка, части тела, задачи драки и убийства, кость цели, свободный прицел,
  группа игрока, машина, `rand`). Сверяются побитово `AffectsPed`, весь `CPedDamageResponse`,
  здоровье, броня, поля последнего урона, кровотечение, поля `CPlayerInfo` и вызовы:
  **0 расхождений** (на 3000 сценах проверки: 841 урон, 480 смертей).
- `ped_damage_behavior`: треть урона игроку, броня не берёт падение, чит бессмертия не
  спасает, порог 1 HP, «говорящий» калькулятор оставляет 5 HP, защита от столкновений,
  прикреплённый и мёртвый пед, утопление, слабость NPC.
- `ped_fall_behavior`: 15 м — около −31 HP, пед встаёт; 30 м — смерть, событие ждёт
  `CTaskSimpleFall`, `CTaskComplexDie > CTaskSimpleDie`, FLOOR_HIT(_F), `PEDSTATE_DIE`,
  `CEventDeath`. Оракулы прыжка и падения (те же сцены, 0 расхождений) после переделки
  `HandleEvents` под несколько типов событий.
- UE: игровой target собран; упакованная сборка (`build/package-p4`, exe из этой ветки
  поверх свежего cooked-контента main): `-SaPedAt=2495,-1668,0,60` — CJ падает 60 м,
  «health 100 → 0», `CTaskComplexDie` на следующем кадре, `CEventDeath` после клипа;
  снимок `references/fall-death-60m-packaged.png`.

## Интерфейс для хоста

```cpp
sa::PedDamageWorld damage;                 // постоянный: читы, CPlayerInfo
ctx.headZ = headZOfLastPose;               // для ComputeDeathAnim
physics.ProcessWorldFrame(...);            // как раньше
intelligence.ReceiveLandingDamage(ctx, damage); // события урона приземления этого кадра
if (ctx.deathEvent) { /* CEventDeath: экран смерти, возрождение — не перенесены */ }
// HUD: ped.health, ped.maxHealth, ped.armour; intelligence.Dying()
```
