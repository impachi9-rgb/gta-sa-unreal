# Ответ пешехода на урон и его ближний бой (ветка claude/ped-combat, баг 6)

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`): Ghidra-сервер `sa-exe`
(декомпиляция для структуры) и `tools/exe_disasm.py` (порядок операций и сравнения).
gta-reversed `afbc26d7` — только карта имён; кода из него не взято. Установка `gta sa glb`
только читалась (`data/decision/allowed/*.ped`).

Новые файлы: `Source/SaGameCore/Public/PedCombat.h`, `Private/PedCombat.cpp`,
`Private/PedCombatTasks.cpp`, `Private/PedCombatInternal.h`,
`Source/SaUnreal/Private/SaBootstrapPedCombat.cpp`, `tests/ped_combat_comparison.cpp`,
`tools/prepare_ped_combat_oracle.py`, `tests/data/ped_combat_mutations.json`. Изменены:
`Fight.h/.cpp` (ветка ИИ в `CTaskSimpleFight::ProcessPed`), `PedFall.h`, `PedFallEvents.cpp`
(решение и ответ на `CEventDamage`), `PedReactions.h`, `PedReactionTasks.cpp`, `PedJump.h`, хост
(`SaBootstrapGameMode.h`, `SaBootstrapAmbientPeds.cpp`, `SaBootstrapFight.cpp`,
`SaBootstrapPedReactions.cpp`), `CMakeLists.txt`, `tools/scenarios.json`, `docs/bootstrap.md`.

## Цепочка в exe

1. **Урон.** `CWeapon::GenerateDamageEvent` создаёт `CEventDamage` — это редактируемый ответ, так что
   `CEventGroup::Add` (0x4AB420) сначала зовёт три `ComputeResponseTaskOfType` (сообщить группе,
   уважаемым друзьям, посмотреть на источник), затем `ComputeResponseTaskType`: decision maker педа
   даёт задачу события 9 (`EVENT_DAMAGE`) по отношению к источнику (игрок — столбец «player»).
   Событие урона попадает в группу и без ответа (`m_bAddToEventGroup`, 0x4AB4A0).
2. **`CEventHandler::ComputeDamageResponse` (0x4C0170).** Нефатальный урон от педа с оружием до 46:
   физический ответ (падение `CTaskComplexFallAndGetUp`, реакция на удар), затем с `LAB_004C062D`:
   нет ответа, если текущее событие истории — `CEventDamage` того же источника и того же оружия
   (`FUN_004ADBF0`), если идёт задача 1006 (`CTaskComplexReactToAttack`) или пед — игрок; иначе для
   источника-педа — `ComputePersonalityResponseToDamage` (0x4BF9B0). Задача ответа идёт в
   `TASK_PRIMARY_EVENT_RESPONSE_NONTEMP`, событие записывается в историю только если задача есть
   (`HandleEvents` 0x4C4149).
3. **`ComputePersonalityResponseToDamage`.** По задаче решения: 1000 — `CTaskComplexKillPedOnFoot(src,
   -1, 0, 0, 0, 1)`, если `IsKillTaskAppropriate` (0x4BC3E0: пед миссии всегда; иначе нельзя
   драться голыми руками против огнестрела), иначе бегство (`CTaskComplexSmartFleeEntity(src, 0, 60,
   1000000, 1000, 1)`), разыскиваемому от копа — `FleeAnyMeans`, водителю — бегство на машине;
   911/909/927 — бегство с криком `Say(0xB2)`; 726, 729, 1105, 1028, 415/427, 513, 258/261/262 —
   см. таблицу «Не перенесено»; 200 и 251 — ничего.
4. **Что даёт случайному педу файл установки** (на урон от игрока): `R_Norm` — 60 % драка (1000), 40 %
   бегство (911); `R_Tough` — всегда драка; `R_Weak` — всегда бегство; `GangMbr` — сообщить группе
   (не перенесено), иначе 251; `Cop` — 1105, против игрока — ничего; педы миссий (`m_norm`) — 1000.
5. **Задачи боя.** `CTaskComplexKillPedOnFoot` (CreateFirst 0x62B490, Control 0x626260, CreateNext
   0x62B150, CreateSubTask 0x625E70): оружие ближнего боя — `CTaskComplexKillPedOnFootMelee`, иначе
   `…Armed`; мёртвая цель — конец. `CTaskComplexKillPedOnFootMelee` (0x62BE30, 0x62BC10, 0x626D90,
   0x626AC0, 0x621100): дальше дистанции удара комбо — `CTaskComplexSeekEntity`, в ней —
   `CTaskSimpleFightingControl`, дальше 8 м — снова погоня; цель в воде — поворот и `ShakeFist`; на
   каждом шаге `Say(0x59)`. `CTaskSimpleFightingControl::ProcessPed` (0x62A0A0) ставит педу вторичную
   задачу `CTaskSimpleFight(target, 0, 60000)` и даёт ей команду: атака 11 (12 — своим стилем без
   оружия), когда истёк таймер атаки; иначе блок 2 с вероятностью `rand·100 < 2·rate·0.025` на
   500..2000 мс; при комбо ≤ 1 — `CalcMoveCommand` (0x624B50: вне 15° поворот и сдвиг таймера, шаг
   вперёд 3, удары 7..10 по случаю). Таймер атаки: `(rand/32767 + 0.25) / (rate·1·0.025·0.7 + 0.3) ·
   2000` мс. `rate` — `m_nWeaponShootingRate` (+0x719), а у не-миссии не-копа с rate 40 — ushort
   `CPedStats +0x30`, то есть **флаги pedstats** (так в exe; перенесено как есть).
   `CTaskSimpleFight::ChooseAttackAI` (0x624A40): `rand/32767` > 0.8 и флаг 2 — тяжёлый удар (флаг 0x40
   щадит разыскиваемого игрока со здоровьем > 20), иначе удар по лежачему (флаг 4), > 0.5 и флаг 1 —
   второй, иначе первый. В `ProcessPed` ИИ продолжает комбо следующим ударом (`currentMove + 1`,
   0x629FBC), удар по лежачему не повторяет.

## Что перенесено

| Часть | Адрес | Как сверено |
| --- | --- | --- |
| `IsKillTaskAppropriate` | 0x4BC3E0 | оракул, 2 000 |
| `ComputePersonalityResponseToDamage` | 0x4BF9B0 | оракул, 6 000: конструктор задачи и его аргументы, `Say`, число `rand()` |
| решение для `CEventDamage` в `CEventGroup::Add` | 0x4AB420 | дизассемблер; само `MakeDecision` — оракул ped-reactions |
| хвост `ComputeDamageResponse` (`LAB_004C062D`), запись в историю | 0x4C062D, 0x4C4149 | дизассемблер; поведенческий тест |
| `CTaskSimpleFight::ChooseAttackAI` и ветки ИИ в `ProcessPed` | 0x624A40, 0x629C3D, 0x629FBC | оракул выбора, 6 000; ветки — дизассемблер |
| `CTaskSimpleFightingControl::ProcessPed`, `CalcMoveCommand` | 0x62A0A0, 0x624B50 | оракул, 20 000 шагов: команда, оба таймера, дистанция, число `rand()` |
| `CTaskSimpleFightingControl::MakeAbortable` | 0x61DD00 | декомпиляция |
| `CPed::GiveWeaponAtStartOfFight` (решение) | 0x5E8AB0 | декомпиляция; оружие хост не выдаёт (см. ниже) |
| `CTaskComplexKillPedOnFoot` для цели пешком | 0x620E30, 0x62B490, 0x62B150, 0x626260, 0x625E70, 0x625E40 | дизассемблер; поведенческий тест |
| `CTaskComplexKillPedOnFootMelee` | 0x621000, 0x621100, 0x62BE30, 0x62BC10, 0x626D90, 0x626AC0 | декомпиляция, порядок сумм квадратов — дизассемблер; поведенческий тест |

Оракул `tools/prepare_ped_combat_oracle.py` (CMake `-DSA_PED_COMBAT_EXE=<gta_sa.exe>`, тест
`ped_combat_executable_comparison`; без пути — SKIP): настоящие функции exe в Unicorn на разложенных
объектах, `rand()` — генератор CRT с затравкой случая. Заглушки: конструкторы задач (записываются),
`CWeapon::IsTypeMelee` («тип < 16»), `FindTargetOnGround` и `CPlayerPed::GetWantedLevel` (0x41BE60 —
защищённый код в этом образе) отвечают тем, что задано случаем; слот вторичной задачи — один
указатель, `ControlFight` записывается, `GiveWeaponAtStartOfFight` ничего не делает. Глобалы
0xC18CEC/0xC18CF0 (выставляются при старте игры) оракул ставит в 60 и 1.
**Последний прогон: 34 000 случаев — 0 расхождений.**

Мутации (`tools/mutation_check.py tests/data/ped_combat_mutations.json`, 19 поломок `PedCombat.cpp`):
пойманы 18. Не поймана «сумма квадратов дистанции в другом порядке»: на одинарной точности результат
совпал во всех случаях, включая дистанции на порогах ±1e-6. Оракул ближнего боя игрока
(`fight_executable_comparison`, 2882 операции) после правок `CTaskSimpleFight::ProcessPed` — 0
расхождений.

Поведенческий тест `ped_combat_behavior` (без данных установки): ветки решения, бой с ударом (дерево
1000 → 1001 → 907 → 900, при сближении 1019 и `CTaskSimpleFight`, атака, погоня за 8 м, конец после
смерти цели), повторный удар без нового ответа, бегство от вооружённого игрока, 251 — ничего.

## Хост

- Удар игрока по пешеходу (`SaBootstrapFight.cpp`) добавляет `CEventDamage` с источником-игроком
  (угроза 1 реакций): решение, затем ответ личности.
- Каждому пешеходу — свои `PedWeapons`, `PedCombatProfile` и `PedCombatAttack` (слот вторичной
  атаки). После задач педа хост гоняет его `CTaskSimpleFight::ProcessPed` против игрока (костные сферы
  игрока из его скелета); удар ИИ идёт в `DamagePlayerFromPed`: `DamageAffectsPed`,
  `ComputeDamageResponse`, `ComputeDamageAnim`/`ComputeDeathAnim`, событие в `CPedIntelligence` игрока.
- Движение к цели и поворот — как у реакций (`StepAmbientPedReaction`: задача 1000 добавлена в
  список «реагирует»).
- Лог `LogSaPedCombat`: решение на урон (один раз на педа), начало боя, каждая атака, удар по игроку,
  задачи, которые не перенесены (Warning, один раз на тип). `LogSaPedReactions` пишет ответ и задачу.
- `-SaTestPedDecisionMaker=<n>` — decision maker тестового педа (`-SaTestPedAt`), для проверок.
  Сценарий `ped-fight-back` в `tools/scenarios.json` (не запускался).

## Отклонения от exe (осознанные)

- **`CTaskComplexSeekEntity`** (конструктор 0x46AC10 — защищённый код) сокращена: `CTaskSimpleGoToPoint`
  к позиции цели, обновляемой раз в 1000 мс, бег дальше 2 м и шаг ближе, конец в радиусе 1 м или через
  50 с. В exe — `CTaskComplexGoToPointAndStandStill`/маршрут по узлам с её калькулятором позиции.
- **`CTaskComplexTurnToFaceEntityOrCoord`** перед `ShakeFist` — `CTaskSimpleAchieveHeading` на
  направление к цели в момент создания (0.5, 0.2), без слежения за целью.
- `ChooseAttackAI` при `comboSet < 4` в exe читает флаги до таблицы комбо; порт берёт 0. Сюда
  попадают только команды 3 и 7..10, для которых `StartAnim` удар не начинает, так что совпадают
  `rand()` и вызов проверки «на земле», но не возвращаемое значение.
- `CEventDamage` без источника (приземление, утопание, под машиной) решение decision maker не
  получает, его `rand()` не тратятся (в exe тратятся). Урон игроку от педа тоже идёт без решения
  `m_plyr`.

## Не перенесено

- `CTaskComplexKillPedOnFootArmed` (стрельба вооружённого педа, `CTaskSimpleUseGun`,
  `LineOfSightClearForAttack`, `IsPedInLeaderFiringLine`): пед с огнестрелом, выбравший 1000, логирует
  «task 1002 not ported», дерево кончается.
- `CPed::GiveWeaponAtStartOfFight` в хосте (`GiveDelayedWeapon`): решение считается и логируется,
  оружие не выдаётся. Касается банд, криминала, дилеров.
- Цель в машине: `CTaskComplexDestroyCar` (1003), вытаскивание из машины, ветки 0x2BF/0x2C0.
- Полиция: ветки копа в `KillPedOnFoot` (арест, флаг розыска 4, `Say(0xE)`), `CTaskComplexKillCriminal`
  (1105), `FleeAnyMeans` (927); розыска в порту нет — уровень розыска игрока всегда 0.
- Группы и банды: `InformGroup` / `InformRespectedFriends` (решения принимаются ради `rand()`),
  групповые драки, войны банд, `CEventAcquaintancePed*`, `CTaskComplexKillPedGroupOnFoot`.
- `CTaskComplexKillPedOnFootStealth` (1028), `CTaskSimpleDuck` (415/427, `rand()` берётся),
  аттракторы (258/261/262), задача 513, бегство на машине (726/729), `bSignalAfterKill` (1210).
- `CTaskSimpleBeHit`, `CTaskSimpleChoking`, `CTaskComplexReactToAttack` (1006 только проверяется).
- Ветка машины в `CalcMoveCommand` (`ComputeEntityHitSide`), ИИ против ИИ, удары ИИ по машинам и
  объектам; `CEventAreaCodes`; взгляд на цель (IK); звуки ударов и реплики ИИ (`Say(0x59)`,
  `Say(0xB2)` только отдаются в контекст).
- Пули по пешеходам: хост не доставляет урон от `FireInstantHit` пешеходам (только событие выстрела —
  бегство, как раньше), поэтому ответ на огнестрельный урон в игре не достижим.

## Проверено / не проверено

- Ядро (`SaGameCore`, `/W4 /WX`) собирается; оракул — 0 расхождений; поведенческий тест проходит;
  мутации — см. выше.
- Цель `SaUnreal Win64 Development` собирается. Соседние тесты без данных `ped_reactions_behavior`,
  `ped_fall_behavior`, `ped_damage_behavior`, `car_hits_ped_behavior` проходят.
- **Не проверено:** игра не запускалась (по заданию), сценарий `ped-fight-back` не прогонялся;
  анимации, дистанции и темп боя на экране не смотрелись; полный ctest и оракулы `ped_events`,
  `ped_damage`, `ped_fall` с фикстурами не запускались — общие `HandleEvents`, `RespondToDamage` и
  `CTaskSimpleFight::ProcessPed` изменены.

Повтор оракула:

```powershell
cmake -S . -B build/headless "-DSA_PED_COMBAT_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target ped_combat_comparison
ctest --test-dir build/headless -C Release -R ped_combat --output-on-failure
```

## Удар педа по игроку (баг 269)

`DamagePlayerFromPed` не задавал `PedDamageWorld::sourceInSameGroup`, а по умолчанию оно `true`:
`CEventDamage::AffectsPed` (0x4B383D) считал любого педа членом группы CJ и отбрасывал урон —
удары долетали (сферы костей CJ задеты), но ни урона, ни анимации не было. Теперь это
`CPedGroups::AreInSameGroup` (0x5F7F40): `true` только для педа из банды игрока. Сценарий
`ped-hits-player` (один удар CJ, пед R_Tough отвечает): урон и клип реакции 220 группы 33.
Диагностика: `Ped combat: ... strike touches entity` (удар дошёл), причина отказа урона;
точка удара против сфер CJ — Verbose.
