# Базовые операции CEntity (issue #207)

Первый источник: gtasa-pc-matching, `ac29aa596db878bc989dfff109052c0ed3f5845b`,
`src/Game/Core/Entity.cpp/.h`, включение inline UpdateRwMatrix из
`src/Game/Control/garages.cpp` (GPL-3.0). Дополнительно gta-reversed,
`7beed6d04dc4a113dcce06e096c1d432882896de`, `source/game_sa/Entity/Entity.cpp`.
Проверены инструкции GTA SA 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

Перенесены `0x403E40 ProcessControl`, `0x403E50 ProcessCollision`,
`0x403E60 ProcessShift`, `0x403E70 TestCollision`, `0x403E80 Teleport`,
`0x403E90 SpecialEntityPreCollisionStuff`, `0x403EA0 SpecialEntityCalcCollisionSteps`,
`0x403EB0 FlagToDestroyWhenNextProcessed`, `0x446F90 UpdateRwMatrix`,
`0x46A2D0 GetModellingMatrix`, `0x4DA030 GetIsTypePhysical`,
`0x532AE0 SetModelIndex`, `0x532B00 UpdateRwFrame`.

Это именно base-CEntity, не переопределения CPhysical/CPed/CVehicle.
Control/Collision/Shift/Teleport/PreCollision/FlagToDestroy не меняют состояние;
TestCollision возвращает false, CalcCollisionSteps — byte 1, оставляя bool
выходы нетронутыми. Неиспользуемые native аргументы опущены в portable API.
Physical проверяет только младшие три бита type/status: true для 2,3,4.

EntityMatrixView заимствует исходную MatrixPayload и моделирующую матрицу
родительского RW-frame; допускается self-update. Null modelling означает
отсутствующий RW object; ненулевой требует живого parent frame. GetModellingMatrix
возвращает именно этот view, не entity matrix. UpdateRwMatrix без RW — no-op;
с entity matrix вызывает существующий UpdateRwMatrix, иначе строит Z-rotation
из placement heading и копирует position. Metadata сохраняются, кроме маски
RW flags `0xFFFDFFFC`, как в исходном RwMatrixUpdate. Использованы существующие
MatrixPayload/UpdateRwMatrix из ADR 0220, нового ADR нет.

SetModelIndex синхронно вызывает virtual SetModelIndexNoCreate(index), затем
virtual CreateRwObject, без сужения аргумента. Они представлены callback
привязки модели/создания renderer-объекта; callback может менять своё состояние
и не бросает исключений. Логика default SetModelIndexNoCreate (model flags,
таблица model info) и CreateRwObject не переносится этим wrapper. UpdateRwFrame
только при RW вызывает renderer UpdateObjects с непрозрачным frame handle.
Это существующая схема host services ADR 0202.

Oracle создан tools/new_oracle.py; общие ExeOracle/OracleFixture в
tools/prepare_entity_base_operations_oracle.py и
tests/entity_base_operations_comparison.cpp. 1024 случая: все byte type/status,
RW present/absent, entity matrix/placement, self-update, raw float vector bits,
metadata, оба знака нуля и конечные principal angles [-pi,pi] с округлёнными
до float границами, полные uint32 model indices, неизменность collision flags,
порядок renderer-вызовов и model metadata в их точках наблюдения.

Обе protected-функции выполняются через оригинальные тела `0x1569BF0` и
`0x1565110` без пропуска инструкций. Реальны CMatrix::UpdateRwMatrix `0x59AD70`,
CSimpleTransform::UpdateRwMatrix `0x54EF40`, RwMatrixUpdate `0x7F18A0`.
Подменены только virtual renderer overrides SetModelIndexNoCreate/CreateRwObject
и RwFrameUpdateObjects `0x7F0910`. Synthetic binding записывает model index как
uint16, проверяя при этом полный аргумент вызова. Это проверка forwarding,
не доказательство внутренностей default model binding. Fixtures/игровые файлы
не входят в Git.

Потребитель: DummyLifecycle/EntityLights уже используются в
SaBootstrapTrafficLights.cpp и SaBootstrapCoronas.cpp. Новые API пока не
подключены: следующие точки — базовые entity adapters и передача их matrix/frame
в этих хостах. Это фундамент ядра, не завершённая игровая механика.
Unreal, визуальные сценарии, игра, performance, нечисловые/огромные angles,
невалидные parent pointers и derived overrides не проверялись.

Oracle: 1024 случая, 0 расхождений. Все четыре компилируемые поломки
обнаружены: потеря type mask — 372 расхождения; копирование metadata вместо
UpdateRwMatrix — 625; неправильный знак sine — 256; CreateRwObject до
SetModelIndexNoCreate — 5120. После восстановления — 0 расхождений.

Полная Release headless-сборка и DLL-interface check прошли. Весь ctest:
380 тестов, 372 passed, 0 failed, 8 skipped, 99,28 с. Пропущены timecycle,
plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx: нет
необходимых игровых данных quick path. Python 3.13.14, Unicorn 2.1.4,
Capstone 5.0.7, MSVC 19.44, CMake 4.5.1.
