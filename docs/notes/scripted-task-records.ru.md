# CPedScriptedTaskRecord: записи и стадии скриптовых задач

Задача #242: все 12 функций перенесены в `sa::scriptrecords`. Это независимое ядро
учёта записей; прежний упрощённый `ScriptPedTaskState` и его Unreal-host пока не
заменены. Перенос не означает, что GROUP/BRAIN уже исполняются в игре.

## Источники и адреса

Основной источник — `Almamu/gtasa-pc-matching` на ревизии
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Peds/PedTaskRecord.cpp` и `.h`; код адаптирован с сохранением native
порядка вызовов. Вторичный — `gta-reversed/gta-reversed` на ревизии
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/PedScriptedTaskRecord.cpp` и `.h`.
Проверены инструкции EXE 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

| Адрес | Функция | Core |
|---|---|---|
| `0x608330` | Constructor | `Record::Construct` |
| `0x608350` | Flush | `Record::Flush` |
| `0x608390` | Set(event) | `Record::SetEvent` |
| `0x6083E0` | Set(task) | `Record::SetTask` |
| `0x608440` | SetAsAttractorScriptTask | `Record::SetBrainTask` |
| `0x6084A0` | SetAsGroupTask | `Record::SetGroupTask` |
| `0x608500` | AssociateWithEvent | одноимённый метод `Record` |
| `0x608520` | AssociateWithTask | одноимённый метод `Record` |
| `0x608540` | GetVacantSlot | одноимённый метод `Records` |
| `0x608580` | GetRecordAssociatedWithEvent | индекс записи или -1 |
| `0x6085E0` | Process | `Records::Process` |
| `0x608750` | GetStatus(ped) | `Records::GetStatus`, bool присутствия |

`0x608710 GetStatus(ped, opcode)` и lookup по task не входят в этот список и не
объявлены доказанными. `0x608540` в данном EXE переходит через `0x4021D7`, где
загружается адрес массива; oracle исполняет этот переход без подмены.

## Данные и обязательные службы

128 записей содержат int32 command/stage и отдельные uint32 identity педа, события
и задачи; ноль — отсутствие. Identity — ключ host, не упакованный 32-битный
указатель. Native-layout, offsetof и адрес глобального массива нужны только oracle.
Stage: 0 event, 1 active task, 2 dormant primary, 3 vacant, 4 group, 5 brain,
6 secondary. Vacancy определяется только тремя identity, не stage/command.
Конструктор сбрасывает поля без освобождения старой ссылки, Flush освобождает
ссылку при ненулевом ped, затем очищает все поля.

`Services` — обязательная граница host: Clean/RegisterPedReference, наличие события,
brain/group/active/secondary task и пять первичных слотов. Пустых реализаций по
умолчанию нет. Регистрация получает живую запись, чтобы привязать именно её `ped`;
при удалении педа host обнуляет это поле. Нельзя перемещать зарегистрированную
запись/таблицу без обновления ссылок host. Set сначала делает Flush, присваивает
нового ped и вызывает Register, а затем заполняет command/event/task/stage: это
состояние видно callback. AssociateWithEvent не очищает task; AssociateWithTask
очищает event. Нулевые event/task допустимы; Set требует допустимого owner для
регистрации ссылки. Разные контексты не делят глобальный массив.

## Process и поиск

Обход идёт по индексам 0..127. Полностью пустая запись остаётся неизменной, в том
числе с необычным command/stage. Непустая запись без ped очищается; с event сначала
получает stage=0 (это видно HasEvent), затем сохраняется или очищается. Event имеет
приоритет над task. Запись только с ped остаётся в прежней стадии.

Для task в stage=5 проверяется brain task; в stage=4 сначала существование группы,
затем её script task. При совпадении стадия сохраняется. Остальные стадии сначала
сравниваются с active task. Если не совпало, EXE выбирает **первый ненулевой** из
primary[0..2] и сравнивает его с task; также отдельно сравнивает primary[3] и [4].
Таким образом, совпадение в primary[1] скрыто непустым primary[0]. Затем проверяется
secondary task, иначе Flush. Стадии результата — 1/2/6 соответственно.

GetVacantSlot и поиск event возвращают первую подходящую запись. Нулевой event
совпадает с нулевым полем даже занятой записи. GetStatus(ped) возвращает присутствие,
не стадию; null ped также может совпасть с пустой записью. Эти особенности не
заменены более удобной семантикой.

## Oracle и предел доказательства

`tools/prepare_scripted_task_records_oracle.py`,
`tests/scripted_task_records_comparison.cpp`, `cmake/ScriptedTaskRecords.cmake`,
опция `SA_SCRIPTED_TASK_RECORDS_EXE`. 2539 случаев, 0 расхождений: каждый сравнивает
результат, все 128 записей и упорядоченный журнал вызовов служб. Для reference и
event callbacks журнал включает индекс и все поля записи **в момент вызова**.
Проверяется не только конечная стадия, но также порядок cleanup/register и состояние
до заполнения Set/после установки event stage. FPCW=0x7f перед каждым вызовом.

Выполняются все оригинальные инструкции указанных 12 функций, включая вложенные
Flush. Только внешние службы подменены контролируемыми входами:

- `0x571A00 CleanUpOldReference`, `0x571B70 RegisterReference`;
- `0x4AB6A0 HasEvent`;
- `0x6357C0 ScriptedBrainTaskStore::GetTask`;
- `0x5F7E80 GetPedsGroup`, `0x5F8690 GetTaskScriptCommand`;
- `0x681720 GetActiveTask`, `0x681820 HasTaskSecondary`.

Пять primary-слотов прочитаны оригинальным Process из подготовленной памяти.
Oracle не доказывает перечисленные внешние службы, обход подзадач или систему
регистрации ссылок. Случаи с ped=0 после подготовки моделируют уже обнулённую
внешней системой ссылку, не её реализацию.

Набор включает случайные заполненные таблицы, полностью пустую/полную таблицу,
нулевые и дублирующиеся event/ped, последний слот, произвольные стадии и крайние
int32 opcode, все 3^5 сочетания primary[0..4] из {0,1,2} при трёх active task,
group/brain match/mismatch, отсутствующую группу, event/task precedence и осиротевшие
записи. Результаты фикстуры и identity manifest остаются в ignored build-каталоге.

Пойманы 23 из 23 намеренных поломок на исходных 2521 случаях: constructor reset,
cleanup и command Flush, порядок регистрации, четыре Set-стадии, сохранение task
при AssociateWithEvent и очистка event при AssociateWithTask, vacancy по полям,
null event lookup, присутствие независимо от stage, пропуск пустой записи,
стадия перед HasEvent, приоритет event, brain equality, short-circuit группы,
active equality, first-response priority, primary[3], стадии primary/secondary.
После восстановления добавлены 18 направленных проверок lookup/vacancy/presence
на индексах 0/1/63/64/126/127; исправная версия проходит все 2539 случаев.

Полная headless Release сборка, включая DLL-interface check, прошла за 25,35 с
на прогретом build. Весь CTest: 341 тест, 333 passed, 0 failed, 8 skipped, 24,16 с.
Пропущены сравнения timecycle, plane, stencil_shadows, stats, fx, occlusion,
vehicle_fx и weapon_fx: для них в этом quick-path окружении нет подготовленного контента.

Unreal, подключение нового реестра к ScriptPedTaskState, реальные ped/task/event
объекты и игровое исполнение не проверены. Архитектурная граница описана в
[ADR 0206](../adr/0206-scripted-task-record-services.ru.md).

## Подключение к игре (хост)

`0x608710 GetStatus(ped, command)` перенесён в `Records::GetStatus(ped, command)`: стадия
первой записи педа с этой командой (`-1` — любая команда), `-1` без записи. Oracle дополнен
операцией 12: 2671 случай (было 2539), 0 расхождений; 5/5 намеренных поломок пойманы
(нет подстановки `-1`, последнее совпадение вместо первого, присутствие вместо стадии,
пропуск null-педа, 7 вместо -1 в ядре).

Хост — `Source/SaUnreal/Private/SaScriptTaskRecords.cpp` (`FSaScriptTaskRecords`, владелец
`FSaScriptPedHost`). Identity — script-хендлы педов (игрок — `FSaScriptWorld::kPlayerPed`, 1),
события и задачи — два счётчика. Где вызывается, как в EXE:

- `GivePedScriptedTask` (0x465C20), ветка `CEventScriptCommand`: `FSaScriptPedHost::Give`,
  `GivePlayerTask`, `PERFORM_SEQUENCE_TASK` (команда 0x0618) — `Set(event)`, стадия 0;
- `CEventHandler::ComputeScriptCommandResponse` (0x4BA7C0): первый шаг задачи в
  `RunTask` / `StartPlayerTask` — `GetRecordAssociatedWithEvent` + `AssociateWithTask`, стадия 1;
- `CPedScriptedTaskRecord::Process`: в конце шага педов (как в конце `CWorld::Process`,
  0x568A9C) и в `ClearTasks` (как `CPedIntelligence::ClearTasks`, 0x6015CB);
- удаление педа обнуляет `ped` его записей (система ссылок), следующий Process их очищает;
- `GET_SCRIPT_TASK_STATUS` (0x062E) отвечает `GetStatus(ped, command)`, `-1` → 7.

Сервисы: `HasEvent` — событие педа ещё не принято; `ActiveTask`/`PrimaryTasks[3]` — задача,
пока хост её выполняет; задача `TASK_PLAY_ANIM_SECONDARY` — во вторичном слоте (стадия 6).
`ScriptPedTaskState::Status` хостом больше не используется (остался для headless-тестов).

Не подключено (хост так задачи не даёт): групповая ветка `GivePedScriptedTask`
(`CPedGroupIntelligence::SetScriptCommandTask`, стадия 4) и `CScriptedBrainTaskStore`
(стадия 5) — `HasGroup`/`BrainTask` отвечают «нет»; задачи игрока вне `PlayerTasks`
(TASK_PLAY_ANIM игрока, вождение, посадка игрока) записей не получают и отвечают 7, как
до подключения. Если все 128 записей заняты, EXE пишет в `ms_scriptedTasks[-1]`; хост это
не повторяет, пишет предупреждение один раз.

`-SaTaskRecordLog` пишет каждую запись: событие, задачу, смену стадии и очистку.
Сценарий `script-task-records-vending` (автомат с газировкой, последовательность игрока)
добавлен, не запускался. Unreal собирался (`build_branch.ps1`), игра не запускалась.
