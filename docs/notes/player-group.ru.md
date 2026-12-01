# Банда игрока: вербовка, приказы, следование, машина, атака

Ветка `claude/bold-cohen-8102ac`. Ядро — `PlayerGroup.h` / `PlayerGroup.cpp`, флаг
`PopulationPed::playerGroupFollower`; хост — `SaBootstrapPlayerGroup.cpp`, ветка последователя в
`StepAmbientPedPhysics` (`SaBootstrapAmbientPeds.cpp`), `HasGroup`/`InPlayersGroup` цели мыши.
Членство — уже перенесённые `CPedGroups` скриптов (`ped-groups.ru.md`): случайный пед в группе
игрока — хэндл `-2 - id популяции`, пед скрипта — его хэндл.

## Адреса exe

| Функция | Адрес |
|---|---|
| CPlayerPed::ProcessGroupBehaviour | 0x60D350 |
| FUN_00609380 (любой из читов 76–78, флаги 0x96917C..E) | 0x609380 |
| CPlayerPed::MakeThisPedJoinOurGroup | 0x60C840 |
| CPed::GiveWeaponWhenJoiningGang | 0x5E8BE0 |
| CStats::FindMaxNumberOfGroupMembers (уже в `Stats.h`) | 0x559A50 |
| CPlayerPed::DisbandPlayerGroup / TellGroupToStartFollowingPlayer | 0x60A0A0 / 0x60A1D0 |
| CPedGroupMembership::RemoveAllFollowers / CPedGroup::FindDistanceToFurthestMember | 0x5FB190 / 0x5FB010 |
| Таблицы строя (инициализатор, 0xC196E8, 0xC19728, шаг 0xC19768) | 0x694850 (из 0x852F10) |
| CPedGroupDefaultTaskAllocatorRandom::AllocateDefaultTasks | 0x5F6E90 |
| CTaskComplexGangFollower: конструктор, CalculateOffsetPosition, ControlSubTask, CreateNextSubTask, CreateFirstSubTask | 0x65EAA0, 0x65ED40, 0x662A10, 0x665E00, 0x666160 |
| CTaskComplexGoToPointAndStandStill::SelectMoveState | 0x668250 |
| CGroupEventHandler::ComputeResponseLeaderEnteredCar / ComputeResponseGather | 0x5F8900 / 0x5F99F0 |
| CEventLeaderEnteredCarAsDriver::AffectsPedGroup | 0x4B0EF0 |
| CTaskComplexEnterCarAsPassengerWait::CreateFirstSubTask / CreateSubTask | 0x643F00 / 0x6408D0 |
| CPlayerPed::PlayerWantsToAttack / FindPedToAttack / CPedGroup::PlayerGaveCommand_Attack | 0x60CC50 / 0x60C5F0 / 0x5F7CC0 |
| ProcessPlayerWeapon: вызов PlayerHasJustAttackedSomeone | 0x685A52 |
| CPed::CanBeDeleted (последователь не удаляется), CPopulation::ManagePed | 0x5DF100, 0x611FD7 |

## Что перенесено

- **Клавиши.** Счётчики +0x8A (вперёд, G) и +0x88 (назад, H) прибавляют
  `ftol(шаг × 0.02 × 1000)` за шаг (16 бит). Отпускание раньше 1200 мс: без цели или не с
  педом — «за мной» (`TellGroupToStartFollowingPlayer(1,1,0)`), с педом Grove (тип 8) или любым
  педом при читах 76–78 — вербовка. Назад — «стой здесь», с педом Grove — тоже вербовка. Удержание
  вперёд распускает группу только на **ровно** 1200 мс (причуда exe: при шаге 33 мс суммы 1188 →
  1221, роспуска нет), назад — каждый шаг от 1200 мс. В машине счёт не идёт. Каждый 32-й кадр
  (`& 0x1F == 6`) exe ставит или снимает ненависть Grove к копам по розыску — решение в ядре, у
  педов порта нет знакомств по педу (лог).
- **Вступление.** Наркотик — игрок говорит 0x52. Пед в бою (задача 1000), не Grove без чита или
  уже член — ничего. Лимит = min(уважение, лимит скрипта +0x43), 0 при стате 0xB5 = 1 или 2. С
  читом — до семи сверх лимита. Отказ: игрок 0x7F, пед 0x7D через 2,5 с. Вступление: игрок 0x7F,
  пед 0x7E через 2,5 с, выход из старой группы, `AddFollower`, оружие (АК 30 с NoOneCanStopUs,
  ракетница 35 с RocketMayhem, иначе пистолет 22, по 200), `bDrownsInWater = false`, стат 0xEE + 1,
  сообщение `DisplayScriptStatUpdateMessage(1, 0x150, 1)`.
- **Приказы.** Распустить: 0x95/0x96, `RemoveAllFollowers(true)` — педы миссии остаются.
  «За мной/стой»: флаги +0x200/+0x400, `m_bMembersEnterLeadersVehicle`, новый
  `CTaskComplexGangFollower` каждому, реплика по числу членов и дальнему (3 м / 10 м). «За мной»
  даёт событие GATHER: каждый бежит к игроку до 7,5 м (`ComputeResponseGather`).
- **Следование** (`CTaskComplexGangFollower`). Строй 0x694850: стоящий лидер — смещение в осях
  мира, снимок позиции лидера держится, пока он не ушёл дальше 3 м; идущий (4/6/7) — заднее
  смещение в осях лидера (`FromMultiply3x3`). Точка = лидер + смещение; шаг/бег/спринт по 5 м и
  10 м; застрял (>8 кадров) в 8 м от лидера — стоять 500 мс, смещение = лидер − пед. Цикл задач:
  поиск → (лидер стоит) стоять 500 мс → пауза 50 мс (тип 202, конструктор 0x48E750 → 0x1562630)
  или с шансом 1/31 поворот к члену → поиск. В режиме «стой» — стоять. Уход из группы раз в 2001
  кадр (бит 2) у группы игрока не бывает (бит 8).
- **Машина.** Когда игрок сел за руль и не все члены внутри: члены (миссии первыми, затем по
  слотам) до `MaximumPassengers` садятся по цепочке (каждый ждёт предыдущего), одиночный —
  на переднее место, если это не мотоцикл и там не сидит тот, кого нельзя вытащить; остальные
  стоят. Сидящий в машине едет на своём месте (рисуется `InCarLocal`, клип сидения). Игрок вышел —
  пассажиры ставятся у своей двери.
- **Атака.** Огонь с целью мыши (0x685A52) → `PlayerWantsToAttack`: с членами и режимом «за мной»
  цель-пед получает приказ, реплика 0x93/0x94. `FindPedToAttack` (без цели) перенесён и сверен.
- **Популяция.** Последователя группы игрока `ManagePed` не удаляет.

## Не перенесено (логируется один раз)

- `m_pTargetedObject` (захват цели, `FindWeaponLockOnTarget` 0x60DC50) — цель только мышь; и
  мышь считается только при прицеливании огнестрелом (ветка ближнего боя 0x686CE6 в порте нет),
  так что безоружный вербует только с читом через `-SaPlayerGroupRecruit`.
- Бой членов с педом (`CTaskComplexKillPedOnFoot` против педа; бой порта — только против игрока):
  члены бегут к цели и стоят у неё. Ответ группы на урон игроку (`MakeGroupRespondToPlayerTakingDamage`).
- Двери, открывание, посадка и высадка (`CTaskComplexEnterCarAsPassengerWait`, `CTaskComplexLeaveCar`
  с разбросом 500 мс) — как у педов скриптов: в 2,5 м от машины пед ставится на место.
- Блип вербовки, `CEventNewGangMember`, `CEventDontJoinPlayerGroup`, `SetCJMood`,
  `GiveDelayedWeapon` (оружие сразу, без ожидания модели), подгонка скорости клипа под лидера,
  жесты, передача предметов, анимации блока `gangs`, `WillRespond` решения группы (принят «да»).
- `CVehicleModelInfo` номер модели для `MaximumPassengers` (в хост подан 0).
- Включение/выключение вербовки скриптом (+0x34 & 0x100) — поле есть, команды нет.

## Отклонения

- Порядок: хост зовёт `ProcessGroupBehaviour` после `CTheScripts::Process` в шаге, exe — из
  `CPlayerPed::ProcessControl` в `CWorld::Process`, тоже после скриптов.
- `StaticCounter` хоста считает шаги без движения при намерении идти (exe — `CPedIntelligence`
  +0x274 по своему правилу).

## Проверки

- Оракул `tools/prepare_player_group_oracle.py` (`SA_PLAYER_GROUP_EXE`): таблицы строя, 3000
  `CalculateOffsetPosition`, 3000 `FindPedToAttack` (пулы до 13 педов, ничьи), 26276 шагов
  `ProcessGroupBehaviour` в 400 последовательностях (половина — удержание клавиши с постоянным
  шагом), 3000 решений `MakeThisPedJoinOurGroup` (остановка на ветке) — всё бит в бит.
  Мутации (`tools/player_group_mutations.json`, `--oracle-only`): 13 из 13 пойманы.
- `tests/player_group_comparison.cpp` без фикстуры: поведение и края (причуда 1200 мс, лимиты,
  оружие, реплики, строй, цикл задач, места в машине, атака, популяция).
- Сценарии `player-group-recruit`, `player-group-orders`, `player-group-rocket-mayhem` (`kind`
  logic) добавлены, **не запускались**; сборка Unreal не делалась.
