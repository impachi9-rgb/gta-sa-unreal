# Что из ядра доходит до игры (core-host-usage)

Внешние PR переносят и доказывают оракулом функции exe в `Source/SaGameCore`, но часто не
вызывают их из `Source/SaUnreal`: в игре ничего не меняется. `tools/core_host_usage.py`
показывает этот разрыв по системам; эта заметка держит последний отчёт и то, что из него
подключено.

## Инструмент

```
python tools/core_host_usage.py                  сводка: системы, до которых хост не доходит, первыми
python tools/core_host_usage.py --unused         только неподключённые системы
python tools/core_host_usage.py --markdown       таблица для этой заметки
python tools/core_host_usage.py PedGroups        каждый публичный символ одной системы
python tools/core_host_usage.py --json           для других инструментов
python tools/core_host_usage.py --write docs/wiring.ru.md   локальный список «подключить к игре»
```

Текущий список того, что портировано, но не подключено, — `docs/wiring.ru.md`: его пишет
`--write`, координатор обновляет после каждой пачки слияний. Отдельных задач на GitHub под
подключение нет (их взяли бы внешние контрибьюторы): `tools/sync_backlog.py` пишет в каждую задачу
бэклога, открытую и закрытую, строку **In game** — подключено, частично, через ядро или ещё нет.
Закрытые задачи остаются закрытыми: меняется только текст, метки и состояние — нет.
Отчёт ниже — снимок на дату, список — в `docs/wiring.ru.md`.

Система — один публичный заголовок `Source/SaGameCore/Public/<Система>.h`. Для каждого его
публичного типа и функции инструмент пишет, кто до него доходит:

- **хост** — символ назван в `Source/SaUnreal`;
- **через ядро** — хост его не называет, но называет код ядра системы, до которой хост доходит
  (замыкание по системам);
- **только тесты** — доказан тестом или оракулом, но до игры не доходит;
- **никто** — вне своей системы его не называет никто.

Поиск лексический, без разбора C++: функция-член засчитывается хосту только в файле, который
включает заголовок системы (с учётом заголовков хоста) или называет её отличительный тип
(объявленный только в этом заголовке и не общее слово вроде `Group`, `World`, `Services`).
Поэтому «хост» значит «назван», а не «работает каждый кадр»; имя через макрос или шаблон можно
пропустить, одноимённый символ другой системы в том же файле — засчитать. Описания «что даст в
игре» — из заголовков и заметок систем (словарь `GAMEPLAY` в инструменте); для систем без
записи берётся первый комментарий заголовка. Описания лежат в `tools/core_host_usage.json`.

## Отчёт на 2026-12-04

265 систем: 27 не подключены вовсе, 202 частично, 35 полностью. 6722 публичных символа: 3439
называет хост, 677 доходят через ядро, 1389 есть только в тестах, 1217 больше никто не называет.

Неподключённые системы:

| Система | Состояние | Хост | Через ядро | Только тесты | Никто | Что даст в игре |
|---|---|---|---|---|---|---|
| `ScriptedTaskRecords` | не подключена | 0 | 0 | 25 | 1 | Записи задач скриптов (кто выполняет какую задачу) — GET_SCRIPT_TASK_STATUS в миссиях. |
| `IkLookAt` | не подключена | 0 | 0 | 19 | 1 | Пешеходы поворачивают голову к игроку и к событиям (CTaskSimpleIKLookAt) — живость толпы. |
| `PedList` | не подключена | 0 | 0 | 16 | 3 | Списки пешеходов: члены группы не в машине, с оружием, слушающиеся игрока — команды группе. |
| `ColourOctree` | не подключена | 0 | 0 | 16 | 0 | COctTree — квантование цветов в палитру (в exe им пользуется сборка текстур одежды); отдельно эффекта нет. |
| `VehicleUpgrades` | не подключена | 0 | 0 | 13 | 3 | Тюнинг: TransFender, Loco Low Co, Wheel Arch Angels — детали, колёса, нитро на машинах. |
| `CoreGeometry` | не подключена | 0 | 0 | 12 | 0 | Геометрия ядра (CVector/CMatrix-операции) — служебная, видимого эффекта нет. |
| `MatrixLinkLists` | не подключена | 0 | 0 | 12 | 0 | Пул матриц CMatrixLink (used1/used2/free) — служебный, видимого эффекта нет. |
| `BoneNodeManager` | не подключена | 0 | 0 | 10 | 1 | Пул узлов костей IK (BoneNodeManager_c) — основа для IK взгляда/рук. |
| `Scripted2dEffects` | не подключена | 0 | 0 | 8 | 3 | 2D-эффекты, заданные скриптом (точки притяжения пешеходов, места сидения) — миссии и магазины. |
| `PadSupport` | не подключена | 0 | 0 | 10 | 0 | Опрос геймпада/руля (CPad support) — точность управления с геймпада. |
| `VehicleAnimGroupData` | не подключена | 0 | 0 | 9 | 1 | Анимационные группы машин (как садиться/выходить в разные типы машин) — посадка в машину. |
| `WaitPedOutCar` | не подключена | 0 | 0 | 9 | 1 | Задача «ждать, пока пешеход выйдет из машины» — пешеход стоит у машины, пока водитель выходит. |
| `RoadBlocks` | не подключена | 0 | 0 | 6 | 3 | Полицейские заслоны на дорогах при розыске в машине (выбор места; сами машины строит хост). |
| `ShelterAttractor` | не подключена | 0 | 0 | 9 | 0 | Укрытия от дождя: под дождём пешеходы бегут под навесы и ждут, пока дождь кончится. |
| `InputDeviceState` | не подключена | 0 | 0 | 8 | 0 | CControllerState и состояния мыши/клавиатуры — служебные, для точного ввода. |
| `PedSitDown` | не подключена | 0 | 0 | 8 | 0 | Пешеход садится (на лавку, на ступеньку) — CTaskSimpleSitDown. |
| `PedStandUp` | не подключена | 0 | 0 | 8 | 0 | Пешеход встаёт с места — CTaskSimpleStandUp. |
| `BuildingLifecycle` | не подключена | 0 | 0 | 7 | 0 | Служебные методы CBuilding (PreRender, пустой ProcessControl) — видимого эффекта сами не дают. |
| `DummyLifecycle` | не подключена | 0 | 0 | 7 | 0 | Конструкторы CDummy/CDummyObject (dummy из объекта и обратно) — основа смены dummy на объект у игрока. |
| `FurnitureSubgroups` | не подключена | 0 | 0 | 7 | 0 | Мебель процедурных интерьеров (подгруппы furnitur.dat) — наполнение домов при входе (кражи). |
| `HeliPhysics` | не подключена | 0 | 0 | 7 | 0 | Управление вертолётом (FlyingControl, FLIGHTMODEL_HELI) в форме, общей с AI-вертолётами. |
| `EntitySeekPositions` | не подключена | 0 | 0 | 6 | 0 | Точки, к которым идёт пешеход за целью (позади/сбоку сущности) — следование, сопровождение. |
| `TypedPools` | не подключена | 0 | 0 | 6 | 0 | Пулы сущностей по типам (CPool) — служебные, видимого эффекта нет. |
| `Bridge` | не подключена | 0 | 0 | 5 | 0 | Мост на PC: функции пустые (Init/Update ничего не делают, огни не мигают) — видимого эффекта нет. |
| `PoliceHelis` | не подключена | 0 | 0 | 5 | 0 | Полицейский (и новостной) вертолёт при розыске: когда появляется, улетает, пропадает. |
| `ModelIndices` | не подключена | 0 | 0 | 2 | 1 | Имена индексов моделей — служебные. |
| `PoolSlots` | не подключена | 0 | 0 | 1 | 0 | Флаги слотов пула (свободен/поколение) — служебные. |

Системы, которые хост знает, но где большая часть добавленного (в том числе PR #599–#629)
есть только в тестах:

| Система | Хост | Через ядро | Только тесты | Никто |
|---|---|---|---|---|
| `CarDamage` | 31 | 0 | 23 | 11 |
| `Train` | 14 | 0 | 20 | 10 |
| `Wanted` | 16 | 0 | 19 | 11 |
| `EntryExits` | 24 | 1 | 17 | 10 |
| `Pickups` | 42 | 0 | 16 | 10 |
| `IkChain` | 10 | 4 | 14 | 6 |
| `PedGroups` | 14 | 0 | 14 | 2 |
| `Projectile` | 7 | 0 | 12 | 1 |
| `TagManager` | 12 | 1 | 11 | 0 |
| `GameTimer` | 11 | 0 | 8 | 2 |
| `VehicleCheckTransmission` | 1 | 0 | 7 | 2 |
| `AccidentManager` | 7 | 0 | 1 | 0 |

## Подключено в этой работе

Выбраны системы, которые хост может кормить уже сейчас и которые меняют игру; то, чего порт
ещё не умеет, логируется один раз.

### Членство групп пешеходов (`PedGroups`)

`SaBootstrapPedGroupMembership.cpp`. `CWorld::Process` (0x568AA1) вызывает `CPedGroups::Process`
(0x5FC800): для каждой активной группы `CPedGroup::Process` (0x5FC7E0) →
`CPedGroupMembership::Process` (0x5FBA60, ядро `PedGroups::ProcessMembership`). Мёртвые члены
выходят, без лидера назначается новый (`AppointNewLeader` 0x5FB240), последователь дальше
`maxSeparation` (60 м) от лидера покидает группу, пустая группа удаляется. В игре: завербованный
член банды, оставленный на месте («жди здесь»), уходит из группы, когда игрок отходит дальше
60 м; мёртвые члены миссионных групп больше не числятся в группе.

Хост отвечает за: игрок (handle 1) — по позиции игрока или его машины; скриптовый пед — по
`FSaScriptWorld::ScriptPedGroupView`; член из толпы — по физике пешехода. Handle, который больше
не называет педа, считается мёртвым (в exe ссылку очистил бы `CleanUpOldReference`).
`SET_CHAR_NEVER_LEAVES_GROUP` (0x087F, `CollectParameters(2)`) теперь ставит флаг
`bNeverLeavesGroup` в `ScriptMissionSystems::neverLeavesGroup` — по нему Process не выгоняет
педа за дальность.

Не перенесено (лог один раз): `CPedGroupIntelligence::Process` (распределители задач группы),
decision maker случайных банд во время миссии, педовая часть удаления для скриптовых педов
(метка радара, decision maker, флаг утопления), временный `bNeverLeavesGroup` членов, пока
игрок ведёт машину (`CPlayerPed::ProcessGroupBehaviour`, 0xC0BC08), `CPed::m_nAreaCode` (все
педы считаются в `CGame::currArea`). Порядок: членство обрабатывается в начале
`StepPlayerGroup`, после шага скриптов — как `CPedGroups::Process` после `CTheScripts::Process`.
`-SaNoPedGroupMembership` выключает обработку.

### Аварии (`AccidentManager`)

`SaBootstrapAccidents.cpp`. `CTaskSimpleDead::ProcessPed` (0x630600) на первом шаге вызывает
`GetAccidentManager()->ReportAccident` (0x63079F): теперь мёртвый пешеход толпы (убитый на ногах
или вытащенный мёртвым из машины) записывается в таблицу из 16 аварий; `GetAccidentManager`
(0x56CF20) создаёт её при первом обращении. Удаление педа популяцией освобождает слот (ссылка
`m_pInjuredPed`). `bAllowMedicsToReviveMe` у пешехода толпы всегда установлен (сбрасывают его
только скриптовые команды для своих педов), `m_nCreatedBy` — PED_GAME.

Не перенесено (лог один раз): `CCarCtrl::GenerateEmergencyServicesCar` (0x42F9C0, скорая при
двух свободных авариях: `GetNumberOfFreeAccidents` 0x56CEE0, `GetNearestFreeAccident` 0x56D050)
и `CTaskComplexMedicTreatInjuredPed` (0x65A020). Таблица ведётся, но скорая не приезжает.
`-SaAccidentLog` пишет каждую аварию, число свободных и ближайшую к игроку — то, что прочитала бы
скорая; `-SaNoAccidents` выключает запись. В конце прогона — строка «Accidents: N reported».

### Передача простой машины (`VehicleCheckTransmission`)

`SaBootstrapSimpleCarGear.cpp`. Ветка STATUS_SIMPLE `CAutomobile::ProcessAI` после
`CCarCtrl::UpdateCarOnRails` вызывает `cTransmission::CalculateGearForSimpleCar` (0x6D0530, из
0x6B521F) с `CAutoPilot::m_fActualSpeed / 50` (`AutoPilot::speed`, +0x3C8). Раньше машина
трафика на рельсах всегда оставалась на первой передаче; теперь передача растёт и падает со
скоростью, и звук двигателя трафика (`CAEVehicleAudioEntity` читает `m_nCurrentGear`) переключает
передачи. Как и в exe, функция пишет `velocity` в transmission машины (в exe — в общий
handling модели, в порту — копия машины). `-SaSimpleCarGearLog` пишет первые 40 смен передачи,
`-SaNoSimpleCarGear` оставляет передачу как раньше. Ветки `CBike::ProcessAI` (0x6BCCB6) и
`CBmx::ProcessAI` (0x6C1BC4) не подключены: мотоциклов на рельсах в трафике порта нет.

### Перевёрнутые машины скриптов (`CUpsideDownCarCheck`, ADR 0214)

Ядро: `ScriptVm::upsideDownCars` — `CTheScripts::UpsideDownCars` (шесть слотов).
0x0190 `ADD_UPSIDEDOWN_CAR_CHECK` (`AddCarToCheck` 0x4638D0) и 0x0191 `REMOVE_UPSIDEDOWN_CAR_CHECK`
(`RemoveCarFromCheck` 0x463910) в `ScriptCommandsMap.cpp`, 0x018F `IS_CAR_STUCK_ON_ROOF`
(`HasCarBeenUpsideDownForAWhile` 0x463940, больше 2000 мс). `ScriptVm::Process` первым делом
вызывает `UpdateTimers` (0x4655E0) с `ms_fTimeStep` (0xB7CB5C, не unclipped-шаг скриптовых
таймеров); `ProcessMissionCleanup` очищает слоты, как `CMissionCleanup::Process`. Раньше все три
команды были не перенесены: скрипт на них останавливался.

Хост: `SaBootstrapUpsideDownCars.cpp`. `ScriptVehicles::IsCarUpsideDown` отвечает для машины
скрипта `sa::IsCarUpsideDown` (0x463830): базовый тип (`CBike`/BMX 9, лодка 5, остальное 0 —
квадроцикл, вертолёт, самолёт наследуют `CAutomobile`), `up.z`, колёса на земле,
`CanPedStepOutCar(false)` по скорости и вращению машины. Handle, которого нет у хоста, — «нет
машины», слот освобождается. Лог: каждое изменение ответа `IS_CAR_STUCK_ON_ROOF` и слотов
(`LogSaUpsideDownCars`). `-SaNoUpsideDownCarCheck` — все машины «на колёсах».
`-SaUpsideDownCarAt=ms:x,y,heading` — проверка: миссионный GREENWOO на крыше в проверке.

Отклонения (ADR 0214): отрицательный handle у хоста не спрашивается (exe прочитал бы байт перед
флагами пула; такие слоты пустые); машина скрипта без своего актёра (класс, которого хост не
рисует, или поезд) — «на колёсах», лог один раз. Сохранение слоты не пишет, как и exe.

### IK взгляда (`IkLookAt`, `BoneNodeManager`, ADR 0214)

Ядро: `IkLookAtTask::ProcessPed` и `BlendOut` — планировщик `CTaskSimpleIKChain::ProcessPed`
(0x633C80) и `BlendOut` (0x633C40), который взгляд наследует (те же выражения, что у
`IkPointArmTask::ProcessPed`, доказанного оракулом рук); `IkLookAtRequest` —
`IKChainManager_c::LookAt` (0x618970) после `CanAcceptLookAt`: приоритет, торс, обновление или
новая задача; `AvoidOtherPedWhileWandering::SetUpIk` — 0x66A850 (взгляд на 2 м дальше цели на
высоте головы, если путь уходит от направления педа больше чем на 22,5°, `g_PedIkDiffDot`
0x3F6C835E в 0xC18D48).

Хост: `SaBootstrapIkLookAt.cpp`, `SaIkLookAt.h`. `FSaPedLookAt` — слот LOOK_AT одного педа и
`IkLookAtServices`: цепь `IkChain::Init` по клампу педа (голова 5 под шеей 4, один узел),
узлы из `BoneNodeManager` (128, `g_boneNodeMan`), не больше 32 цепей (`g_ikChainMan`),
`ClampLimits` (0x618520), `UpdateEntity/Offset/Target`. Каждый шаг: задача (до анимации), затем
`IkChain::Update` (0x6186D0) поворачивает голову к цели и вмешивает поворот в кадры клампа до
снимка позы — для игрока перед цепями рук, для пешехода толпы в `StepAmbientPed` и `StepAmbientPedPhysics`. Матрица шеи —
кадры клампа вверх по родителям и матрица педа. Кто просит:

- игрок: `CCam::Process_FollowPed_SA` (0x523DD4, «FollowPedSA», 1500 мс) — CJ смотрит туда,
  куда стик камеры поворачивает вид, пока он стоит; `CTaskSimpleUseGun` (0x61ED10,
  «TaskUseGun», с торсом) — на точку прицела или вперёд от своей руки; `AbortPedGun` удаляет
  задачу, как `CTaskSimpleIKManager::MakeAbortable`;
- пешеход толпы: `CTaskComplexAvoidOtherPedWhileWandering::SetUpIK` («TaskAvoidOthPed», 5000 мс).

`CanAcceptLookAt` (0x6188B0): жив, на экране (у пешехода — сфера 1 м в пирамиде камеры
последнего кадра; игрок всегда), не дальше 20 м от камеры, кроме снайперской. Не читаются
`bDontAcceptIKLookAts`, флаг `CPedIK` 0x10 и анимации «пьёт/курит» банды — этих состояний в
хосте нет (лог один раз). `-SaNoIkLookAt` отклоняет все запросы, `-SaIkLookAtLog` пишет первые
40 запросов и цепей; в конце прогона — число запросов, цепей и наибольший поворот головы
(`LogSaIkLookAt`).

Отклонения (ADR 0214): пустой пул узлов — отказ в цепи с предупреждением (exe упал бы); цепи рук
держат свои узлы и в пуле не считаются. Не подключены остальные просящие (события
`CEventEditableResponse::TriggerLookAt`, столкновения с игроком, `CTaskSimpleGoTo::SetUpIK`,
`CPedIntelligence::LookAtInterestingEntities` и др.) и взгляд на сущность (кроме самого игрока):
реестра ссылок на сущности у хоста нет. `CTaskComplexAvoidOtherPedWhileWandering::QuitIK` при
прерывании задачи не перенесён: взгляд доживает свои 5 с.

## Следующие кандидаты

- `CUpsideDownCarCheck` (`VehicleCheckTransmission`): команды 0x018F `IS_CAR_STUCK_ON_ROOF`,
  0x0190/0x0191 `ADD/REMOVE_UPSIDEDOWN_CAR_CHECK` и `UpdateTimers` в начале
  `CTheScripts::Process` (0x46A000). Нужен запрос к хосту «перевёрнута ли машина скрипта» —
  `IsCarUpsideDown` (0x463830) с числом колёс на земле и `CanPedStepOutCar`.
- `RoadBlocks` подключены (`SaBootstrapRoadBlocks.cpp`, police.ru.md, «Блокпосты в игре»).
  `PoliceHelis` подключены (`SaBootstrapPoliceHelis.cpp`, police.ru.md, «ИИ полицейского вертолёта»).
- `IkLookAt` + `BoneNodeManager`: поворот головы педов к игроку; нужен IK-хост скелета.
- Остальные источники взгляда: `CEventEditableResponse::TriggerLookAt` (0x4AC5A0),
  `CEventHandler::ComputePedCollisionWithPlayerResponse` (0x4B8CE0) и др. — нужен реестр ссылок
  на сущности для взгляда на игрока и машины.
- `RoadBlocks` и `PoliceHelis`: выбор места заслона и решение о вертолёте готовы; не хватает
  `CRoadBlocks::CreateRoadBlockBetween2Points` (0x4619C0) и `CHeli::GenerateHeli` (0x6C6520) с
  ИИ вертолёта — это перенос, не только подключение.
- `PedSitDown`/`PedStandUp`, `ShelterAttractor`, `EntitySeekPositions` подключены частично
  ([ped-attractor-use](ped-attractor-use.ru.md)): лавки, ступеньки и навесы у созданных там педов;
  SitDown ждёт `CAttractorScanner`, калькуляторы со смещением — `0x5F5D80` (ADR 0183).
  `Scripted2dEffects`: только скриптовые команды аттракторов и `CTaskComplexUsePairedAttractor`.
  `WaitPedOutCar`: задача педов, которой нужна система событий педов.

## Проверено

- Ядро: headless-сборка и весь `ctest` (292 из 292, сравнения с exe, которым нужны свои
  `SA_<FEATURE>_EXE`, пропущены); новая проверка 0x087F в `script_vm_behavior`.
- Unreal: `tools\build_branch.ps1` (SaUnreal Win64 Development) собрался. Офскрин-прогоны на
  пакете ветки (`tools\branch_package.ps1`, exe ветки поверх пака main; слоту на время прогонов
  дан junction `Plugins\Vendor` на плагины main, потом снят):
  - `ped-group-separation`: пед −1000 вступил в группу, после `-SaPedWarpAt` игрока на Грув-стрит
    «group 0 slot 0: ped … leaves (too far, 458.3 m from the leader)» и «leaves the group»;
  - `accident-report`: «ambient ped −200000 reported; 1 free accidents, the nearest … is ped
    −200000», в конце «1 reported»;
  - `simple-car-gear`: 40 смен передач трафика за прогон, например «car 2 (model 400) gear 2 -> 3
    at actual speed 19.00».
  Все ожидания сценариев совпали. Каждый прогон, и контрольный нетронутый `traffic` на том же
  паке, завершается кодом 777003 уже после `LogExit` — это сборка exe ветки с чужим паком, не
  эти изменения; на паке координатора не проверялось.
- Не проверено: звук переключения передач на слух; поведение членства в миссиях со скриптовыми
  педами в группе (сценарий только с членом из толпы); `-SaNoScripts` выключает членство вместе
  со скриптами.

Проверка перевёрнутых машин и IK взгляда (ADR 0214):

- Ядро: headless-сборка; `script_vm_behavior` (с `SA_GAME_EXE`), `ik_look_at_behavior`,
  `ped_avoid_ped_behavior`, `core_dll_interface` проходят. Намеренные поломки, пойманные
  `script_vm_behavior`: шаг таймера ×0,5 и пропущенная очистка слотов в `ProcessMissionCleanup`
  (2 из 2). `tools/core_host_usage.py`: `IkLookAt`, `BoneNodeManager`,
  `VehicleCheckTransmission` теперь «partly» (хост называет ядро).
- Unreal: `tools\build_branch.ps1` (SaUnreal Win64 Development) собрался. Слот ветки, как и
  слот выше, не содержит `Plugins` (DLSS вне Git): exe без `DLSSUtility` закрывался на старте
  («Plugin 'DLSS' failed to load»); слоту дан junction `Plugins` на плагины main. Офскрин на
  пакете ветки (`tools\branch_package.ps1`, `-nullrhi`):
  - `upsidedown-car-check`: «car 514 on its roof … added to the check», «slot 0 checks car 514»,
    «car 514 is stuck on its roof (2013 ms on its roof)», при очистке «left the check»;
  - `ik-look-at-aim` (Colt 45: у Desert Eagle нет `AimWithArm`, ветка взгляда `TaskUseGun` не
    вызывается): цепь игрока «1 bone(s) from bone 5 under bone 4», голова до 10,3°;
    `TaskUseGun` просит взгляд каждый шаг (1178 запросов за 20 с, ветка точки прицела не ставит
    `m_bLookIK`, как в exe);
  - `ik-look-at-crowd`: 30 запросов `TaskAvoidOthPed`, 30 цепей, 30 завершены, до 18 цепей
    одновременно, голова до 73,9°, все 128 узлов вернулись.
  Все ожидания совпали; каждый прогон завершается кодом 777003 после `LogExit`, как и выше.
- Не проверено: поворот головы на кадре (только числа лога), сравнение угла с оригиналом;
  `0x018F` из настоящей миссии; `FollowPedSA` (нужен ввод стика камеры).
