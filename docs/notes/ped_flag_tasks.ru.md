# Немедленные задачи флагов педа (issue #263)

Источник: Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`, TaskAttack.h/.cpp и
TaskBasic.h/.cpp (GPL-3.0). Эталон — GTA SA 1.0 US (`237dcd1b…e0e059`).

## Перенесено

- `0x474620` constructor IgnoreWeaponRangeTask: исходный байт сохраняется.
  Oracle следует переходу в `0x156F2E0`; никаких инструкций защиты не пропускает.
  `0x474640` Clone создаёт новую задачу с тем же байтом; `0x4746A0` GetTaskType
  возвращает 1033; `0x4746B0` MakeAbortable всегда false.
- `0x622B50` ProcessPed: только bit 9 weaponFlags получает младший бит настройки;
  остальные биты и behaviorFlags сохраняются. Возвращает true.
- `0x62F610` constructor KindaStayInSamePlaceTask и `0x635C30` Clone сохраняют
  исходный байт. `0x62F630` GetTaskType = 276; `0x62F640` MakeAbortable всегда true.
- `0x62F660` ProcessPed: только bit 22 behaviorFlags получает младший бит настройки;
  weaponFlags и соседние биты сохраняются. Возвращает true.
- `0x4748F0`, `0x62F650`: destructor не имеет собственных ресурсов и не меняет педа.
  Portable классы не воспроизводят vtable/parent-pointer layout базового CTask.

Оба Clone возвращают unique_ptr: обычная nothrow allocation или опциональная host
factory, которая может вернуть null. Клон не разделяет изменяемое состояние с
исходной задачей. Новый host-контракт не вводится: это прежний подход явного
allocator и typed state, без нового ADR.

## Доказательство

`tools/prepare_ped_flag_tasks_oracle.py`, `tests/ped_flag_tasks_comparison.cpp`:
1024 случая, 0 расхождений — оба типа, все 256 значений байта, успех/отказ
allocation и случайные 32-битные слова флагов. Constructor, Clone, GetTaskType,
MakeAbortable, ProcessPed и destructor выполняются в EXE, включая base task bodies.
Заменён только task allocator. Проверены сохранение байта, маски, соседние биты,
неизменность второго слова, разные приоритеты abort, результат/попытка allocation,
параметр/тип клона. Обычный Clone также сверяется с доказанным factory результатом.
Native task-pool размер/layout и vtable не сравниваются с размером C++-объекта.

Мутации — `tools/ped_flag_tasks_mutations.json`: нормализация байта вместо
сохранения, потеря соседних weapon flags, потеря настройки в default Clone.
Полная сборка/CTest/audit — в PR. Raw-byte случаи вне 0/1 проверяют поведение
инструкций bitfield assignment; обычные script bool inputs остаются 0/1.

## Потребитель и границы

Новых production вызовов нет. Будущий потребитель — dispatch задач в
`Source/SaUnreal/Private/SaScriptPlayerTasks.cpp`; команда 0x0816 приходит через
ScriptStory::SetKindaStayInSamePlace, чей base adapter пока Unimplemented.
Эти core задачи не устраняют этот host-пробел и не меняют видимое поведение игры.
Unreal, сценарии, визуальные и performance проверки не запускались. Asset/content
files не требуются; исходная установка не изменялась. Отклонений от измеренного
поведения целевых функций нет.
