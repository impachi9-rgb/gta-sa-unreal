# Базовые allocator-операции (issue #346)

Источник: gtasa-pc-matching, `ac29aa596db878bc989dfff109052c0ed3f5845b`,
`src/Game/Task/TaskAllocator/taskallocator.cpp/.h` (GPL-3.0), прочитан первым;
дополнительно gta-reversed, `7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/Allocators/TaskAllocator*.cpp`. Проверены инструкции
пользовательского GTA SA 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

Перенесены `0x5F68E0 Abort` (no-op), `0x69BB50 ProcessGroup` (null),
`0x69C3C0 IsFinished` (восемь task slots, независимо от ped pointers),
`0x69C2C0 Attack::GetType` (1), `0x69C3F0 Attack::AllocateTasks`,
`0x69BB80 KillOnFoot constructor`, `0x69BBE0 GetType` (4),
`0x69BBF0 destructor`.

KillOnFootAllocator хранит uint32 handle и полный signed int32 group ID.
Использован существующий PlayerAttackReferences: ненулевой handle
регистрируется по стабильному адресу, очищается при удалении сущности и
снимается в деструкторе только если ещё ненулевой. Копирование/перемещение
запрещены. Реестр живёт дольше объекта и не бросает исключений (ADR 0202).

AllocateAttackTasks сначала запускает TaskTimer(now, 3000), затем создаёт
временный KillOnFootAllocator, вызывает синхронный callback существующего
распределения задач и уничтожает temporary. Callback не бросает исключений
и не сохраняет ссылку на temporary. Само распределение `0x69BCA0` уже
реализовано хостом SaBootstrapPlayerGroup.cpp; здесь оно не дублируется.
Существующий PlayerCommandAttackAllocator не изменён.

Новые API пока не подключены к production: следующий потребитель — тот же
SaBootstrapPlayerGroup.cpp вместо встроенной последовательности управления
allocator. Это дополнение ядра, не завершение новой игровой механики.

Oracle: tools/prepare_task_allocator_basics_oracle.py и
tests/task_allocator_basics_comparison.cpp, общие ExeOracle/OracleFixture,
1280 случаев: 512 base queries, 512 lifetime, 256 AllocateTasks. Настоящие
RegisterReference `0x571B70`, CleanUp `0x571A00`, Resolve `0x571A40`,
KillOnFoot::AllocateTasks `0x69BCA0` и его callees исполняются без подмены.
Для AllocateTasks проверена только пустая группа и null target; непустые
группы и их боевые задачи не входят в новое доказательство. Хук на входе
распределения только наблюдает target/group и уже запущенный timer.
Время берётся из синтетического CTimer, включая uint32 wrap. Реестр имеет
восемь свободных reference slots и не исчерпывается. Padding не сравнивается.
Игровые файлы и fixtures не входят в Git. Unreal, сцены и производительность
не проверялись; нового ADR для существующих сервисных контрактов не требуется.

Результат oracle: 1280 случаев, 0 расхождений. Четыре компилируемые
поломки пойманы: пропущен восьмой slot — 2 расхождения; group ID сужен
до int16 — 767; cleanup только для неотрицательного group — 112;
timer запускается после делегирования — 768. После восстановления — 0.

Полная headless-сборка Release, включая DLL-интерфейс, прошла. Финальный
ctest: 380 тестов, 372 passed, 0 failed, 8 skipped, 91,82 с. Пропущены
timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx:
нет требуемых игровых данных. Python 3.13.14, Unicorn 2.1.4, Capstone 5.0.7,
MSVC 19.44, CMake 4.5.1.
