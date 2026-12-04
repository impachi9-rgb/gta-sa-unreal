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
Сценарий `ped-attractor-use` (полдень, дождь `-SaWeather=16`, место сценария бага 290).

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
