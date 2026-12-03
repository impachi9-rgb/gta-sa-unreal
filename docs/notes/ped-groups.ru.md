# Группы педов (CPedGroups, CPedGroupMembership) и розыск из скриптов

Ветка `agent/mission-systems`. Ядро — `PedGroups.h`, `ScriptWorldMission.h`,
`ScriptCommandsMissionSystems.cpp`; хост — `FSaScriptWorld::FMissions` (`SaScriptWorld.cpp`),
`ASaBootstrapGameMode::ScriptSetWantedLevel` (`SaBootstrapMarkers.cpp`).

## Адреса exe

| Функция | Адрес |
|---|---|
| CPedGroups::AddGroup / RemoveGroup / RemoveAllFollowersFromGroup / GetPedsGroup | 0x5FB800 / 0x5FB870 / 0x5FB8A0 / 0x5F7E80 |
| CPedGroupMembership::SetLeader / AddFollower / AddMember | 0x5FB9C0 / 0x5F8020 / 0x5F6AE0 |
| CPedGroupMembership::RemoveMember(slot) / RemoveMember(ped) / RemoveNFollowers | 0x5F80D0 / 0x5FB210 / 0x5FB1D0 |
| CTheScripts::GetNewUniqueScriptThingIndex / GetActualScriptThingIndex (тип 8) | 0x483720 / 0x4839A0 |
| CWanted::SetWantedLevelNoDrop | 0x562570 |

Команды (case): 062F CREATE_GROUP 0x492258, 0630 SET_GROUP_LEADER 0x4922D8, 0631 SET_GROUP_MEMBER
0x4923BA, 0632 REMOVE_GROUP 0x4926E9, 06C9 REMOVE_CHAR_FROM_GROUP 0x497CFB, 06EE IS_GROUP_MEMBER
0x49873B, 07AF GET_PLAYER_GROUP 0x46C334, 08F4 SET_SCRIPT_LIMIT_TO_GANG_SIZE, 09DD
MAKE_ROOM_IN_PLAYER_GANG_FOR_MISSION_PEDS 0x47AD5A; 010D/010E ALTER_WANTED_LEVEL(_NO_DROP)
0x4699BB/0x4699E8, 0110 CLEAR_WANTED_LEVEL 0x469A52 (SetWantedLevel(0)), 03C7 SET_WANTED_MULTIPLIER
0x485003, 050F GET_MAX_WANTED_LEVEL 0x48CB51; 00BB PRINT 0x4680CF.

## Что перенесено

- Восемь групп, слот 7 — лидер. Хэндл группы — `(id << 16) | индекс`, id — счётчик типа 8
  (1..0xFFFE); группа игрока — индекс 0 с id 0 (хэндл 0). Устаревший id не разрешается.
- AddFollower: не повторяет, не добавляет лидера, первый пустой из 0..6. SetLeader убирает педа
  из его слота и прежнего лидера. RemoveNFollowers оставляет педов миссии (m_nCreatedBy == 2);
  все педы скрипта в порту — миссионные.
- SET_GROUP_MEMBER: при семи последователях у группы игрока сначала один удаляется.
  REMOVE_GROUP у группы игрока убирает только последователей. MAKE_ROOM: удаляет
  `последователи − лимит скрипта − count`, если больше нуля.
- Регистрация после остальных семейств: эти команды перехватывают 0631/06C9/07AF/09DD/08F4/0110,
  раньше уходившие в нейтральные ScriptPeds/ScriptPlayers.
- Розыск: команды идут в CWanted игрока (Wanted.h) через хост; IS_WANTED_LEVEL_GREATER теперь
  читает настоящий уровень.

## Не перенесено

- Банда игрока (вербовка, приказы, `CTaskComplexGangFollower`, места в машине, атака) — в
  `player-group.ru.md`; для педов скриптов в группе по-прежнему:
- Задачи группы: CTaskComplexBeInGroup, CPedGroupIntelligence и аллокаторы (FollowAnyMeans,
  FollowLimited, ...), CTaskComplexFollowLeaderInFormation (0x696940, в gta-reversed не разобрана,
  смещения строя 0xC196E8), атака группы, посадка в машину лидера (групповое событие в 0631).
  Члены группы стоят на месте; хост пишет это в лог один раз. Это следующий крупный шаг для SWEET1B.
- Выдача предмета в руки безоружному, реальный decision maker, bDrownsInWater, блип при смерти.
  Выбор model ID и новые операции membership с явными сервисами педа перенесены отдельно:
  `ped-group-membership.ru.md` (#103); подключение этих сервисов к старым вызовам хоста ещё не сделано.
- CREATE_GROUP при восьми активных группах (в exe — запись до начала массива): хэндл −1, лог.
- Список очистки миссии для групп (тип 5).

## Проверки

- `tests/mission_systems_behavior.cpp`: хэндлы и устаревшие id, предел семи, лидер, RemoveNFollowers
  с миссионными педами, GetPedsGroup, удаление педа, предел восьми групп.
- `script_vm_executable_layouts`: новые команды потребляют столько байт, сколько exe.
- Новые операции состава, порядок host effects и дистанция проверяются отдельным
  EXE-only oracle: `ped-group-membership.ru.md`. Старые проверки скриптов перечислены выше.

## Подключение к хосту

`CPedGroups::Process` (0x5FC800) с `CPedGroupMembership::Process` (0x5FBA60) для всех активных
групп и `SET_CHAR_NEVER_LEAVES_GROUP` (0x087F) подключены в
`Source/SaUnreal/Private/SaBootstrapPedGroupMembership.cpp`; что не перенесено — в
`core-host-usage.ru.md`.
