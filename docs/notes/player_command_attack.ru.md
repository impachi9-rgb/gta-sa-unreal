# Инициализация player-command attack allocator (issue #258)

Источник: Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Task/TaskAllocator/taskallocator.cpp/.h` (GPL-3.0).
Эталон — GTA SA 1.0 US (`237dcd1b…e0e059`).

`0x69C480 CTaskAllocatorPlayerCommandAttack` получает текущего игрока через
FindPlayerPed(-1) и вызывает `0x69C240 CTaskAllocatorAttack`. Ядро принимает
уже разрешённый player handle явно. Сохраняются target, group ID и originator,
обнуляются start/interval/started/stopped таймера. Сначала регистрируется ссылка
на target, затем отдельная ссылка на originator, если каждый ненулевой. Даже при
одном и том же entity handle нужны две регистрации разных полей. Производный
конструктор сохраняет signed int32 pedType. `0x69C4C0 GetType` возвращает 6.

Для корректного lifetime перенесён зависимый `0x69C2D0 ~CTaskAllocatorAttack`:
Cleanup ссылки target, затем originator, с проверкой на null. Если reference owner
уже обнулил поле после удаления entity, повторной очистки нет. Это обязательный
компаньон к регистрации, а не новый ProcessGroup/AllocateTasks. Виртуальная
таблица и x86-layout не переносятся; handles и адреса C++-полей явные. Объект не
копируется и не перемещается. Services живут дольше объекта и не бросают исключений.
Это тот же подход стабильных reference fields, что в ADR 0202; новый ADR не нужен.

`tools/prepare_player_command_attack_oracle.py`,
`tests/player_command_attack_comparison.cpp`: 256 случаев, 0 расхождений.
Выполняются настоящие constructor/base constructor, GetType, FindPlayerPed и
base destructor. Только RegisterReference/CleanUpOldReference заменены сервисами
reference owner; сравниваются entity identity, идентичность двух field slots,
порядок вызовов и финальные поля конструктора. Проверены оба player-focus slots,
null/совпадающие/разные entities, полные signed int32 group/pedType, четыре
комбинации очищенных owner-ом полей. Unwritten padding и vtable исключены из API.

`tools/player_command_attack_mutations.json`: три риска — усечение group ID,
подмена originator целью и схлопывание двух регистраций при совпадающем handle.
Результаты общей сборки/CTest/audit — в PR.

Consumer существующего attack пути — `SaBootstrapPlayerGroup.cpp`, который
выполняет ProcessGroup/AllocateTasks и описан в `ped-list.ru.md`. Новый core
allocator пока не создаётся этим host: следующий шаг — хранить его lifetime
и адаптировать world reference owner. Это не новое проверенное поведение группы.
ProcessGroup/AllocateTasks этим PR не переписаны. Unreal, сценарии и gameplay
не запускались; полный алгоритм CEntity reference registry не доказывается.
Отклонений от измеренного поведения конструктора/типа/cleanup нет.

## Подключение к игре (2026-12-04)

`SaBootstrapPlayerGroup.cpp` создаёт `sa::PlayerCommandAttackAllocator`
там, где exe делает это в `CGroupEventHandler::ComputeResponsePlayerCommand`
(0x5FB470) на `CEventPlayerCommandToGroupAttack` из `PlayerWantsToAttack`:
target — атакуемый эмбиент-пед, group ID — его собственная группа
(`CPedGroups::GetPedsGroup`, -1 без группы), pedType — его тип, originator —
игрок. Как в `CPedGroupIntelligence::Process` (0x5FC4A0), прежний аллокатор
удаляется до создания нового. Аллокатор хранится в
`FStreamedState::PlayerAttack` (m_pEventResponseTaskAllocator группы игрока);
цели последователей (`FPlayerGroupFollower::AttackTarget`) берутся из его
`target()`, в лог идут `GetType()` (6), group ID и pedType.

Удаление (`StepPlayerGroupAttack`, деструктор 0x69C2D0 очищает обе ссылки):
когда цель исчезла из мира или мертва (`IsCurrentEventValid`) или ни один
последователь её больше не атакует (`IsGroupResponding`; приказы follow/wait
и роспуск группы снимают атаку). Ссылки держит `FSaEntityReferences`
(Public/SaEntityReferences.h, ADR 0202): поле с хэндлом педа, покинувшего мир,
обнуляется в начале `StepPlayerGroup` (`ForgetGoneAmbientPeds`) — в exe это
происходит сразу в `CWorld::Remove`, здесь на следующем шаге группы.

Не перенесено: сам `ProcessGroup`/`AllocateTasks` аллокатора (хост по-прежнему
строит списки `PedList` и раздаёт цели), таймер повторной раздачи, бой против
педа (`CTaskComplexKillPedOnFoot`). Опция проверки `-SaPlayerGroupAttackAt=<s>`
и сценарий `player-group-attack` добавлены, сценарий не запускался.
