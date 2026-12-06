# Основная и вторичная задачи участника группы

Quick path для #294: все десять операций `CTaskComplexBeInGroup` перенесены в
`GroupTaskMembership`. Предполагаемый потребитель —
`Source/SaUnreal/Private/SaBootstrapPlayerGroup.cpp::StepPlayerGroupFollower` и
`StepPlayerGroup`, которые сейчас исполняют специализированные задачи спутника игрока.
Host должен предоставлять задачи group intelligence и task manager через сервисы.
В этом изменении production host не подключён: это подготовленное ядро, а не готовая
игровая механика. Unreal не собирался и не запускался.

## Источники

Основной источник: Almamu/gtasa-pc-matching, GPL-3.0, ревизия
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Task/TaskBasic.cpp/.h`.
Дополнительно прочитан gta-reversed, ревизия
`7beed6d04dc4a113dcce06e096c1d432882896de`, `TaskComplexBeInGroup.cpp/.h`.
Состояние, ветвления и порядок вызовов подтверждены инструкциями собственного
`gta_sa.exe` 1.0 US, SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

| Адрес | Операция ядра |
| --- | --- |
| `0x632E50` | InitializeGroupTaskMembership |
| `0x632EA0` | DestroyGroupTaskMembership |
| `0x636BE0` | CloneGroupTaskMembership |
| `0x632E90` | GroupTaskMembershipType |
| `0x632EB0` | AbortGroupTaskMembership |
| `0x632F40` | NextGroupTaskMembership |
| `0x632FB0` | FirstGroupTaskMembership |
| `0x633010` | MonitorGroupMainTask |
| `0x6330B0` | MonitorGroupSecondaryTask |
| `0x638AA0` | ControlGroupTaskMembership |

Oracle также исполняет оригинальные helpers: `0x61A3B0`/`0x61A3D0` complex task,
`0x61A4B0` IsTaskPtr, `0x571B70` RegisterReference, `0x5F85A0` GetTaskMain,
`0x5F8620` GetTaskSecondary, `0x5F8650` GetTaskSecondarySlot, `0x5F86F0`
ReportFinishedTask и `0x5F76C0` его внутренний поиск, `0x681810` GetTaskSecondary,
`0x681B60` AddTaskSecondary и `0x681A30` AddSubTasks. Трамплин `0x4013F5`
исполняется без изменений; пропусков инструкций защиты нет.

## Контракт и особенности оригинала

Указатели представлены явными 32-битными handles, group/type/slot — `int32_t`,
leader — сохранённым байтом (включая ненормализованные значения ABI).
Группа должна быть доступна провайдеру; oracle проверяет все восемь исходных group ids.
Задача должна оставаться по стабильному адресу, пока зарегистрирована ссылка на её ped.
Callbacks могут наблюдать состояние; они не должны менять сам объект membership.
Владение реальными дочерними задачами и их исполнение остаются у host.

First записывает ped и регистрирует именно его поле до поиска main task. Clone
сохраняет только group/leader, сбрасывая child, ped, main/secondary, cached type и slot.
Деструктор удаляет child и обнуляет его, но не выполняет cleanup ссылки на ped:
так ведёт себя оригинал. Служба ссылок host должна учитывать срок жизни хранилища;
автоматическое исправление этого поведения не добавлено.

Immediate abort сначала сообщает о main, затем о secondary, если IsTaskPtr их
признаёт. Оба сохранённых handle обнуляются даже для невалидной задачи. Cached type
и slot здесь не сбрасываются. Это отличается от текущего gta-reversed, где обнуление
попало под проверку IsTaskPtr; первичный matching source и exe подтверждают перенос.
Результатом остаётся ответ child на исходные priority/event.

Next сообщает о завершении child до нового поиска. Main monitor учитывает и handle,
и текущий task type: тот же адрес с новым типом требует urgent abort и clone.
При отказе сохраняются child и cached state; при успешном abort без новой задачи
main сбрасывается в null/TASK_NONE. Неудачное клонирование возвращает null, но уже
обновлённый cached main/type остаётся, как в оригинале.

Secondary monitor сначала читает group secondary, slot и исполняемую задачу.
При смене сначала просит старую задачу о leisure abort, игнорируя ответ, затем
проверяет urgent abort задачи в новом slot. Сохранённые secondary/slot меняются
до Clone/AddTaskSecondary. При null clone вызов AddTaskSecondary всё равно происходит.
Если secondary совпала и уже не исполняется, ReportFinished идёт до сброса полей.
Control выполняет secondary monitor перед main monitor.

Оригинальный GetTaskSecondary(-1) читает последний primary slot. Значение `-1`
передаётся callback без защитного исправления. В oracle и C++-провайдере этот alias
хранится явно рядом с шестью secondary slots, без отрицательной индексации массива.
Другие некорректные slots, несуществующие сущности и произвольные указатели не входят
в проверенный контракт. Getter task type считается чистым запросом.

Явные handles, стабильные reference slots и обязательные сервисы соответствуют
существующему ADR [0202](../adr/0202-ik-look-at-services.ru.md); новой архитектуры
и отклонений от gameplay exe нет, новый ADR не требуется.

## Проверка

Набор создан `tools/new_oracle.py group_task_membership`, использует `ExeOracle`,
`OracleFixture`, x87 control word `0x7F` и модуль CMake с `# sa-feature`.
Ожидаемые данные берутся только из exe; fixture остаётся в Build.
По 512 случаев на каждый из десяти входов: все группы, leader bytes 0/1/2/255,
дублирующиеся ped/type в четырёх таблицах по восемь записей, null/невалидные задачи,
пустые первые совпадения и приоритет таблиц, same-pointer/new-type, все priority,
независимые ответы abort, успешный/null clone, крайние slots -1/0/5 и reference reuse.

Сравниваются все определённые поля membership/clone, все пять полей 32 group records,
семь manager slots, 64 флага пула, наличие ссылки и порядок callbacks с промежуточными
снимками. Тестовые провайдеры реализуют контракт синтетического group store/manager;
они не заменяют helpers внутри exe. Oracle исполняет эти helpers над памятью напрямую.
GetTaskType/GetSubTask/IsSimple — маленькие синтетические virtual getters.
Заменены только allocator membership `0x61A5A0` и virtual Clone/Delete/MakeAbortable
синтетических задач. Delete помечает slot свободным, Clone возвращает простую задачу
либо null. Конкретные классы задач и рекурсивное построение сложных детей не проверяются.

Сравнение: **5 120 случаев, 0 расхождений**. Шесть независимых временных ошибок
скомпилированы и обнаружены; после восстановления снова 5 120 случаев, 0 расхождений:

| Намеренная ошибка | Число несовпавших полей |
| --- | ---: |
| Сохранять невалидный main handle при immediate abort | 111 |
| Сравнивать только handle main, игнорируя смену task type | 978 |
| Запрашивать leisure вместо urgent abort задачи в новом secondary slot | 4 639 |
| Выполнять main monitor перед secondary monitor | 108 362 |
| Копировать всё runtime-состояние в clone | 1 233 |
| Заменить lookup(-1) на null | 33 645 |

Большие числа включают несовпадения промежуточных снимков и порядка callbacks,
а не число отдельных случаев.

Общий Release build, включая `sa_core_dll_interface_check`, успешен за 126,09 с.
Полный ctest: **395 тестов, 387 passed, 0 failed, 8 skipped**, 62,81 с по отчёту ctest.
Пропуски: timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx.
Public audit вернул код 1 с тремя прежними numeric-login false positives в
`EntityLights.cpp` и `converter/tests/data_tests.cpp`: это числовые константы,
а не персональные пути/данные. В изменённых файлах находок нет, правила аудита не менялись.
Визуальный результат, Unreal, production wiring и content-dependent сравнения вне quick path.
