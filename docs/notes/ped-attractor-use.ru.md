# Использование лавок, ступенек и навесов пешеходами

Подключение перенесённых и доказанных оракулами систем `PedSitDown`, `PedStandUp`,
`ShelterAttractor` (и `CTaskComplexWaitForDryWeather` из `PedWaitingTasks`) к игре, а также
калькулятора `EntitySeekPositions` (Standard). Ядро: `PedAttractorUse.h/.cpp`; изменения в
`Population` (`LeaveAttractor`, размещение у аттрактора); хост: `SaBootstrapPedAttractorUse.cpp`.

Источник — gtasa-pc-matching (ADR 0181), ревизия `ac29aa596db878bc989dfff109052c0ed3f5845b`:
`src/Game/Task/TaskBasic.cpp`, `TaskGoTo.cpp`, `src/Game/Peds/PedAttractor.cpp`; номера анимаций и
константы проверены по декомпиляции EXE 1.0 US (`0x631260`: 0x96 / 0x136, группа 0x35,
delta 256.0, скорость `rand * (1/32767) * 0.6 + 0.9`).

## Как это в EXE

Пешеход, созданный `CPopulation::AddPedAtAttractor` (0x614210), получает `bUseAttractorInstantly`
и `CEventAttractor`. Ответ регистрирует его: `CPedAttractor::RegisterPed` (0x5EEE30) — слот
`ComputeFreeSlot` (число дошедших), `ComputeAttractPos`/`ComputeAttractHeading` и
`CTaskComplexGoToAttractor`. Её `CreateFirstSubTask` (0x670420) при мгновенном использовании
ставит педа в точку (`FindZCoorForPed`) с курсом и даёт `StandStill(0)`; затем `BroadcastArrival`,
голова очереди (у навеса — всегда, 0x5E9680) получает `CTaskComplexUseAttractor`, а её
`CreateFirstSubTask` (0x6385D0):

- лавка (seat) и ступенька (step): `CTaskComplexSitDownThenIdleThenStandUp(время, step, instantly)`;
  время — бросок 0..99 > 40 → 9 999 999 мс («навсегда»), иначе 15 000..59 999 мс;
- навес (shelter): `CTaskComplexWaitForDryWeather` — `StandStill(1000)`, пока `Rain >= 0.2`.

Последовательность сидения (0x631460..0x637DB0): `StandStill(100)`; для ступеньки ждёт блок
«attractors» (`ControlSubTask` 0x631730 запрашивает его и повторяет `StandStill(100)`, пока блок не
загружен); с `doInstantly` сразу `SitIdle`, иначе `SitDown` → `SitIdle` → `StandUp` → конец.
Когда задача использования кончается, `CreateNextSubTask` (0x632730) вызывает
`CPedAttractorManager::BroadcastDeparture` (0x5EC980/0x5EC660): у навеса —
`CPedShelterAttractor::BroadcastDeparture` (0x5EF570, `ShelterBroadcastDeparture`), педа снимают
с аттрактора, пустой аттрактор удаляется. Пед продолжает блуждание.

## Что перенесено и подключено

- `InstantAttractorArrival`: RegisterPed + мгновенная GoToAttractor для seat/step (слот 0:
  позиция эффекта через матрицу, курс `GetRadianAngleBetweenPoints(use)` без LimitRadianAngle) и
  shelter (`ShelterAttractPosition` — смещение пула по слоту, `ShelterAttractHeading`).
  Вызывается из `Population::GeneratePedsAtAttractors` (`addPedAtAttractor`): у педа
  `usingAttractor`, тип и `m_vPos` аттрактора. Пул смещений — `Population::ShelterPool()`
  (вместо статического `ms_displacements`).
- `PedSitSequence`: `CTaskComplexSitDownThenIdleThenStandUp` с `CTaskSimpleStandStill`,
  `PedSitDownTask`, `CTaskSimpleSitIdle` (0x631160..0x637A60) и `PedStandUpTask`.
- `PedDryWeatherWait`: `CTaskComplexWaitForDryWeather` через перенесённые
  `FirstDryWeatherWait`/`NextDryWeatherWait`/`ControlDryWeatherWait`, `StandStill(1000)`.
- `Population::LeaveAttractor`: BroadcastDeparture (навес — `ShelterBroadcastDeparture`).
- Хост: `StepAmbientPedAttractorUse` из `StepAmbientPedPhysics` (вместо блуждания и поворота) и в
  цикле без мира педов; анимации — `AnimManager::BlendAnimation` на clump педа, idle стоя —
  `move_anim::Idle` его группы, блок «attractors» — `LoadVehicleEntryAnimations(53)`
  (синхронное чтение; занятость видна на следующем проходе, как запрос со STRFLAG_FORCE_LOAD),
  дождь — `GameWeather.State().rain`, время — `CTimer::m_snTimeInMilliseconds`.
- `EntitySeekPositions`: `StandardEntitySeekPosition` (0x46AF20) теперь считает точку
  `CTaskComplexSeekEntity<Standard>::ComputeSeekPos` (0x46FEE0) в `PedCombatTasks.cpp` (SeekEntity
  драки). Результат тот же (копия позиции), но вызов идёт через калькулятор, как в EXE.

Опция `-SaNoAttractorUse` — поведение порта до подключения (пед стоит у аттрактора и уходит
блуждать). Журнал `LogSaPedAttractorUse`, итог в статистике конца запуска:
`Attractor use: N sat (at most M at once), K sheltered (...), F finished, A aborted.`
Сценарий `ped-attractor-use` (полдень, сухо, место сценария бага 290). Первая версия шла под
дождём `-SaWeather=16`: `CPopCycle::GetCurrentPercOtherPeds` умножает долю «прочих» педов на
`1 - sqrt(rain) * 0.8`, как exe, и за 120 с появился один пед, у аттракторов — ни одного (сухо
на том же месте — 5 педов у аттракторов). Навесы (`K sheltered`) в игре этим сценарием не
доказаны: для них нужен дождь, а в дождь педов почти нет; это остаётся непроверенным.
Второй прогон (сухо) нашёл ошибку хоста: пед, созданный у аттрактора, получает кламп
(`AmbientPeds`) в конце `UpdatePopulation`, после цикла шагов, и в первом же шаге читался как
«has no clump» — все 14 педов уходили с аттрактора. Теперь пед, созданный в этом обновлении,
ждёт свой кламп (`SaBootstrapGameModeStreaming.cpp`).

## Не подключено и почему

- `CTaskSimpleSitDown` (`PedSitDown`) в игре не запускается: у созданного у лавки педа
  `bUseAttractorInstantly`, и последовательность сразу идёт в `SitIdle`. Садится (SitDown) только
  пед, которого к лавке привёл `CAttractorScanner` при блуждании, или скрипт
  (`CRunningScript::ProcessCommands1700To1799`, 0x4973FF/0x49741C). Ни сканер, ни эти команды не
  перенесены. Ядро готово: тот же `PedSitSequence` с `doInstantly = false` (покрыто тестом).
- Под дождём к навесу сбегаются блуждающие пешеходы только через `CAttractorScanner` и
  `CTaskComplexGoToAttractor` с ходьбой/бегом (`PEDMOVE_RUN` для навеса) — не перенесены. Сейчас
  ждут только пешеходы, созданные у навеса (`GeneratePedsAtAttractors` создаёт их в любую погоду;
  в сухую погоду пед стоит 1 с и уходит). Перераспределение «идущих» к навесу в
  `ShelterBroadcastDeparture` поэтому пусто; если бы кто-то шёл, `Population` ставит бит
  `kUnportedAttractorUse` (журнал один раз).
- `CTaskSimpleSitIdle`: взгляды по сторонам (`g_ikChainMan.LookAt`, 5 % за кадр) не перенесены,
  их броски `rand()` не делаются.
- `Scripted2dEffects` не подключён: его используют только скриптовые команды ADD_ATTRACTOR,
  CLEAR_ATTRACTOR, CREATE_CHAR_AT_ATTRACTOR, TASK_USE_ATTRACTOR (`script8.cpp`, `script10.cpp`),
  `CTheScripts::Init` (0x468D50), `CAttractorScanner` и `CTaskComplexUsePairedAttractor`. Нужен
  менеджер скриптовых эффектов в мире команд VM и пара задач — отдельный перенос.
- `EntitySeekPositions`: Fixed/XYOffset/RadiusAngleOffset требуют общей корректировки
  `0x5F5D80` (ADR 0183, без identity-fallback), она не перенесена; их задачи
  (`CTaskComplexSeekEntity<XYOffset>` следования банды, скриптовые TASK_GOTO_CHAR_*) хост считает
  своими упрощениями (`GangFollowerSeekStep` складывает смещение сам).
- Другие типы аттракторов (ATM, остановка, пицца, скрипт, look-at, парк): как раньше, журнал
  `CTaskComplexUseAttractor of the ATM, stop, pizza, script, look-at and park attractors ... is not ported`.

## Отличия от EXE

- Размещение у аттрактора делается сразу при создании педа, а не при обработке его события в том
  же кадре: броски `rand()` (у навеса — смещение и курс) идут раньше остальных бросков кадра.
- Задача-ответ (падение, смерть), переход в группу игрока прерывают использование
  (`MakeAbortable` немедленно) и снимают педа с аттрактора; в EXE основная задача
  `CTaskComplexUseAttractor` может пережить временный ответ. После ответа пед блуждает.
- Пед без clump (модель не прочитана) сразу уходит с аттрактора (журнал один раз).
- На ассоциации `SitIdle` ставится delete callback, который лишь забывает указатель (в EXE —
  callback по умолчанию, ничего не делает); при смене подзадачи возвращается callback по умолчанию.
  Поведение анимации не меняется, исчезает висячий указатель при прерывании.

## Проверка

- `tests/ped_attractor_use_behavior.cpp` (`ctest -R ped_attractor_use`): GetRandomNumberInRange,
  оба исхода времени сидения и число бросков; размещение seat/step/shelter (позиция, курс,
  пул из пяти, порядок бросков, FindZ), отказ для слота 1 и ATM; последовательность с
  `doInstantly` (100 мс стояния, idle 0/150 delta 256, скорость, длительность, StandUp 0/149,
  конец по callback); ступенька (ожидание блока, SitDown 53/308, idle 53/310, немедленное
  прерывание delta -1000); ожидание сухой погоды (порог 0.2, StandStill 1000, число стояний);
  уход из навеса (второй пед остаётся, повторный уход — false, бросков нет).
- Оракулы PedSitDown, PedStandUp, ShelterAttractor, PedWaitingTasks, EntitySeekPositions не
  менялись. Новые функции ядра повторяют matching-код; отдельного оракула для
  `CTaskComplexSitDownThenIdleThenStandUp`, `CTaskSimpleSitIdle` и
  `CTaskComplexGoToAttractor::CreateFirstSubTask` нет — это открытая работа.
- Не проверено: игра (сценарий добавлен, не запускался), вид сидящего педа на лавке (высота
  `FindZCoorForPed`, совпадение клипа с геометрией), количество навесов у точки сценария.


## Clone/type/destructor сидячей последовательности (issue #325)

Дополнение по Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`, TaskBasic.cpp/.h (GPL-3.0),
с доказательством на GTA SA 1.0 US (`237dcd1b…e0e059`).

- `0x631490 GetTaskType` возвращает 223.
- `0x636390 Clone` переносит duration, sitOnStep, doInstantly, но не runtime
  subtask/reference state. Core Clone возвращает unique_ptr; обычный путь —
  nothrow allocation, опциональная host factory может вернуть null. Новая задача
  начинает с адаптированного StandStill stage без активных animation associations.
- `0x6314A0 Destructor` снимает полученную ссылку на attractors и сбрасывает флаг
  до уничтожения подзадач. `0x631730 ControlSubTask` получает её только один раз.
  PedSitServices.retainAttractorsBlock возвращает сохраняемую release closure;
  per-frame Services целиком не сохраняется. Контракт и permanent-resident fallback
  описаны в ADR `0221-sit-sequence-animation-lease.ru.md`.

`tools/prepare_sit_sequence_lifecycle_oracle.py`,
`tests/sit_sequence_lifecycle_comparison.cpp`: 128 случаев, 0 расхождений.
Проверены signed duration включая INT_MIN/INT_MAX, оба флага, loaded/unloaded block,
повторные control passes, успешный/null clone, свежие clone reference state и тип,
порядок Add/Remove относительно изменения animsReferenced. Обычный Clone также
сравнивается с доказанным результатом host-factory пути.

Oracle выполняет настоящие constructor, Clone, GetTaskType, ControlSubTask,
деструктор и CTaskComplex constructor/destructor; заменены только allocation и
animation streaming/refcount services. Native cases имеют null subtask, поэтому
уничтожение активной анимационной подзадачи этим набором не доказывается.
Не сравниваются native task-pool byte layout/size и raw vtable. Проверяется
allocation attempt/result; механизм нехватки памяти host factory инъецирован.

`tools/sit_sequence_lifecycle_mutations.json`: три риска — потеря doInstantly при
Clone, пропуск release, повторное получение ссылки на каждом control pass.
Полные build/CTest/audit — в PR. Production consumer — прежний PedSitSequence
из SaBootstrapPedAttractorUse.cpp; shared Process/destructor уже вызываются host.
Новые Clone/GetTaskType пока нужны только core callers/tests. Реальная выгрузка
анимаций, Unreal, игровые сценарии и визуальное поведение не проверены.

Подключение (2026-12-04): хост задаёт `retainAttractorsBlock` — счётчик ссылок на блок
`attractors` (`FPedAttractorUseStats::AttractorsBlock`, общий с closure освобождения, чтобы он
пережил задачу). Ссылка берётся при первом `ControlSubTask` ступеньки с загруженным блоком и
снимается деструктором последовательности, как AddAnimBlockRef/RemoveAnimBlockRef; блоки хоста
резидентны, поэтому снятие последней ссылки ничего не выгружает (журнал один раз). Конец прогона
пишет «the attractors block was referenced N times … at most M at once, K still held».
`GetTaskType` (0x631490) выводится в журнале смены стадий. `Clone` (0x636390) EXE зовёт только
через vtable при копировании дерева задач (последовательности, ответы на события); у хоста нет
дерева задач пешехода, вызова нет.

## Ожидание автобуса (CTaskComplexWaitForBus) — не подключено

`CTaskComplexUseAttractor::CreateFirstSubTask` (0x6385D0) даёт педу у остановки (`QT_BUS_STOP`,
тип 2) `CTaskComplexWaitForBus`; ядро `PedWaitingTasks` (First 0x638940, Next 0x632940 с платой
игроку +5, если он пассажир или водитель автобуса) готово. Запуска нет, потому что не перенесены:

- постановка у остановки: `InstantAttractorArrival` знает только лавку, ступеньку и навес;
  для остановки нужны очередь `ComputeAttractPos` (0x5EA110) со слотами > 0 (`m_fSpacing`,
  `ComputeDeltaPos`) и `ComputeAttractHeading` со смещением; `Population` по-прежнему ставит бит
  `kUnportedAttractorUse` (журнал один раз);
- `CTaskSimpleWaitForBus::ProcessPed` (0x632AA0): поиск среди ближних машин (`CEntityScanner`)
  автобуса (`bIsBus`) почти стоящего (`ms_fBoardBusThresholdSpeed`) со свободным местом;
- `CTaskComplexEnterCarAsPassenger` для пешехода толпы (подход к двери, посадка, место) и
  `bRemoveFromWorld` после посадки.

Это отдельный перенос (код ядра с oracle для 0x632AA0 и очереди остановки, затем хост).

Связь сидения с IK: `CTaskSimpleSitIdle::ProcessPed` (0x637A60) 5 % кадров просит
`g_ikChainMan.LookAt("TaskSitIdle", …)` — на ближнего педа впереди (dot > 0.2, 25 %) или на точку
перед собой, 3000–8000 мс, скорость 0.25, blend 750, приоритет 3; по окончании —
`AbortLookAt(750)`. Не перенесено (нужен oracle: броски `rand()` идут через x87 `ftol`), поэтому
сидящие пешеходы не крутят головой и их `rand()` не делается.
