# CTaskSimpleIKLookAt: цель взгляда и управление IK-цепью

Задача #340. Ядро: `IkLookAtTask`, `IkLookAtInfo`, `IkLookAtProgress` и
`IkLookAtServices` в `IkLookAt.h` / `IkLookAt.cpp`. Решение о границах — ADR 0202.

## Источники и адреса

Первым прочитан gtasa-pc-matching, revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Task/TaskBasic.cpp` и
`TaskBasic.h`; структура и выражения адаптированы оттуда с сохранением GPL-3.0.
Дополнительно прочитан gta-reversed, revision
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/TaskTypes/TaskSimpleIKLookAt.cpp` / `.h` и сигнатура
`Ragdoll/IKChain.h::ClampLimits`. Поведение и ширины подтверждены инструкциями
собственного EXE 1.0 US с SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

| Адрес | Функция | Что перенесено |
| --- | --- | --- |
| `0x633E00` | Constructor | Цель, длительность, offset, useTorso, speed, blendDuration; head=5, offset=(0,0.05,0), signed-byte priority и регистрация ссылки |
| `0x633EE0` | GetTaskType | 266 |
| `0x633EF0` | Destructor | Переход к базовому `0x633A90`: сначала RemoveIKChain, затем очистка живой ссылки |
| `0x633F00` | Clone | Новая задача и новая зарегистрированная ссылка; при наличии исходной цепи копируются blend, endTime, targetBlend, targetTime, pivotBone, но не сама цепь и не blendingOut |
| `0x633FC0` | CreateIKChain | slot=0, neck pivot=4, head effector=5, знаковое расширение priority; при успехе ClampLimits(head,false,true,false,true) |
| `0x634050` | UpdateLookAtInfo | Очистка старой и регистрация новой ссылки, параметры цели, таймеры, targetBlend=1, сброс blendingOut, три последовательных обновления цепи |
| `0x634120` | GetLookAtEntity | Текущий handle цели, включая обнуление реестром |
| `0x634130` | GetLookAtOffset | Три float без изменения битов |

`UpdateLookAtInfo` не меняет priority: последний параметр EXE не используется.
`useTorso` сохраняется, но `CreateIKChain` его не читает. Регистрация и очистка
выполняются даже при замене цели на ту же самую. `entityExisted` не сбрасывается
автоматически при исчезновении цели; Clone заново выводит его из текущей ссылки.
Сложение now+duration и now+blendDuration выполняется по модулю 2^32, без signed UB.

Конструктор EXE не задаёт endTime, targetBlend, targetTime и pivotBone. В ядре
они имеют безопасные нулевые значения до записи планировщиком, но oracle не
считает эти значения результатом оригинального конструктора или Clone без цепи.
Для остальных операций планировщик явно задаёт их через `progress()`.

## Сервисы и время жизни

`IkLookAtEntity` — 32-битный handle, 0 означает null; указатели EXE не переносятся.
Реестр регистрирует стабильный адрес handle и обнуляет его при удалении сущности.
Задача не копируется и не перемещается; Clone создаёт новый объект с новой ссылкой.
Сервис и возвращённая им `IkChain` должны жить дольше задачи. Удаляет цепь сервис,
а не задача через delete. `IkLookAtServices` явно принимает создание, удаление,
ограничение и обновления IK-цепи; существующий `IkChain` используется как её тип.

## Oracle

`tools/prepare_ik_look_at_oracle.py` выполняет все восемь функций оригинального
EXE в Unicorn. Базовый конструктор `0x61A390`, callback-free getters, базовый
деструктор `0x633A90` с его исходным patched trampoline `0x40225C` и простой
деструктор `0x61A3A0` выполняются без подмены. x87 control word — `0x7F`.

Границы сервисов: RegisterReference `0x571B70`, CleanUpOldReference `0x571A00`,
AddIKChain `0x618750`, RemoveIKChain `0x618170`, ClampLimits `0x618520`,
UpdateEntity `0x617E00`, UpdateOffset `0x617E20`, UpdateTarget `0x617E50` и
успешное task allocation `0x61A5A0`. Проверяются точные параметры и порядок
вызовов, адрес зарегистрированного поля исходной задачи или клона и receiver
менеджера/цепи. Сами реализации этих сервисов не доказываются этим oracle.

Fixture содержит 2 576 случаев: 576 комбинаций восьми операций, исходной/новой
цели, наличия цепи, её успешного/неуспешного создания и инвалидированной ссылки;
ещё 2 000 детерминированных случайных случаев. Включены отрицательные длительности,
переполнение таймеров, отрицательные/усечённые приоритеты, signed zero, infinity
и NaN float bit patterns. `tests/ik_look_at_comparison.cpp` сравнивает возврат,
22 поля определённого состояния и полную последовательность вызовов сервисов.
Пустой, обрезанный fixture и отсутствие любой из восьми операций — ошибка.

Запуск: заполнить `SA_IK_LOOK_AT_EXE`, собрать и выполнить
`ctest --test-dir build/headless -C Release -R ik_look_at`.
Fixture остаётся в ignored build directory.

Измерено: 2 576 случаев, 0 расхождений по всем восьми функциям и ordered traces.
Сборка ядра, сравнения и DLL-interface check MSVC — 36,16 секунды.
Пойманы 5/5 намеренных ошибок: пропуск очистки старой ссылки — 113 расхождений;
Clone с blend=0 — 155; endTime+1 — 328; unsigned priority в запросе — 161;
отключённое ограничение оси Y — 164. Исходник восстановлен, сравнение повторено
успешно. Полный ctest и его ограничения приводятся в PR.

## Не проверено и вне этой задачи

Unreal, скелетный look-at host и поворот головы на экране, IK solver/manager и
реестр сущностей, исчерпание task pool. Базовый ProcessPed/BlendOut здесь не
переносятся: issue #340 перечисляет только восемь функций look-at. Планировщик
и интеграция с кадром/деревом задач остаются отдельной работой; существующий
путь `IkPointArmTask` не меняется. Сравнения с converted content недоступны на
этом quick path.

## В игре

Хост подключён (ADR 0214, `docs/notes/core-host-usage.ru.md`, раздел «IK взгляда»):
`IkLookAtTask::ProcessPed`/`BlendOut` переносят унаследованный планировщик 0x633C80/0x633C40,
`IkLookAtRequest` — `IKChainManager_c::LookAt` 0x618970; проверены `tests/ik_look_at_behavior.cpp`.
Сервисы, цепь на клампе педа и узлы `BoneNodeManager` — `Source/SaUnreal/Private/SaBootstrapIkLookAt.cpp`.

С 2026-12-04 цепи взгляда берутся из пула `IKChainManager_c` ядра (`IkChainManagerState`:
AddIKChain 0x618750, RemoveIKChain 0x618170), приём — `CanAcceptIk` (0x618800); подробности —
`ik_chain_manager.ru.md`, раздел «Потребитель и границы». Сценарий `ik-chain-pool`.
