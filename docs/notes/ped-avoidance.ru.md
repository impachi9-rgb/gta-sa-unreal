# Обход машин пешеходами (баг 81)

Ядро: `Source/SaGameCore/Public/PedGeometry.h` + `Private/PedGeometry.cpp` (CPedGeometryAnalyser),
`Public/PedWalkRoundCar.h` + `Private/PedWalkRoundCar.cpp` (сканер, событие, задача). Хост:
`Source/SaUnreal/Private/SaBootstrapPedAvoidance.cpp` (`LogSaPedAvoidance`), вызов из
`SaBootstrapAmbientPeds.cpp`. Оракул: `tools/prepare_ped_avoidance_oracle.py` +
`tests/ped_avoidance_comparison.cpp` (`-DSA_PED_AVOIDANCE_EXE=<gta_sa.exe>`, тест
`ped_avoidance_executable_comparison`; без exe — только поведенческие проверки
`ped_avoidance_behavior`). Мутации: `tools/ped_avoidance_mutations.json`,
`tools/ped_walk_round_car_mutations.json`. Сценарий: `peds-round-car`.

gta-reversed — только карта имён: его `ComputeEntityBoundingBoxCornersUncached`,
`ComputeClosestSurfacePoint` и `ComputeRouteRoundEntityBoundingBox` переписаны (SAT, другие
формулы) и считают не то, что exe; у `ComputeVehiclePotentialPassiveCollisionResponse` условие
`!bInVehicle` у него перевёрнуто (в exe 0x4B96F4 ответ строится, только если пед **не** в машине).

## Цепочка в exe

1. `CVehiclePotentialCollisionScanner::ScanForVehiclePotentialCollisionEvents` (0x603720):
   CTaskTimer на 500 мс; простейшая активная задача — go-to; ближайшая машина сканера машин
   педа (`CPedIntelligence+0x120`). Пед в пределах 0.5 м от верхней и нижней плоскостей
   габарита машины (по её `up`); дальше 5 м (10 м для поезда, подкласс 6) — нет, если не
   `bHasJustLeftCar`. Затем `GetIsLineOfSightClear` (0x5F5A30): если путь к цели go-to задевает
   коробку и длина пути внутри > 0.5 м — `CEventPotentialWalkIntoVehicle(car,
   GetMoveStateFromGoToTask)`.
2. `CEventPotentialWalkIntoVehicle::AffectsPed` (0x4AE420): жив, не в машине, событие не «стоя»,
   ещё не обходит машину (другую — только если это прицеп/тягач, `SetNewVehicle`), не прикреплён,
   подкласс машины не −1/7/8; при `CTaskSimpleGoToPoint` — ближайшая к педу точка коробки и цель
   по разные стороны (`ComputeEntityHitSide`).
3. `CEventHandler::ComputeVehiclePotentialPassiveCollisionResponse` (0x4B96D0):
   `CTaskComplexWalkRoundCar(moveState (6 в группе), цель go-to, машина, IsPedGoingForCarDoor)`.
4. `CTaskComplexWalkRoundCar::CreateFirstSubTask` (0x658200): маршрут `ComputeRouteRoundSmallCar`
   (0x6544F0) или `ComputeRouteRoundBigCar` (0x656BB0, `bIsBig` = флаг handling IS_BIG, бит 3, и
   самолёты); пустой маршрут — задача кончается. Таймер 15 с (20 с шагом), запомнены позиция,
   forward и right машины. Если машина не большая, до первой точки дальше порога (2 м шагом, 4 м
   бегом, 6 м иначе), пед дальше порога от своей стороны коробки и смотрит на точку
   (`dot > 0`) — сразу `CTaskComplexFollowPointRoute`; иначе `CTaskSimpleStandStill` и
   `CTaskSimpleAchieveHeading(курс на первую точку, 1.0, 0.1)`, потом маршрут.
5. `ControlSubTask` (0x654370), не игрок: подзадача прерывается (и задача кончается), если машина
   сдвинулась больше чем на 0.25 м (квадрат 0.0625), повернулась (forward·forward или
   right·right < 0.9) или маршрут дольше таймера.

### Геометрия (`CPedGeometryAnalyser`)

* `ComputeEntityBoundingBoxCornersUncached` (0x5F1FA6, вход через 0x5F1FA0 и SecuROM-переход
  0x403AA0): коробка модели (у объекта выше 6 м — его боксы и сферы в пределах ±1 м от высоты),
  расширенная на `ms_fPedNominalRadius` (0x8D22B0, 0.35); главная ось — та из осей матрицы,
  чей вес `2·half·(x²+y²)` строго больше двух других; четыре угла в плоскости xy на высоте педа.
* Плоскости сторон (0x5F1670), сегментные плоскости через центр (0x5F1750), сторона попадания
  (0x5F1450, по умолчанию 0), ближайшая точка (0x5F2C10: рёбра, потом углы), сфера
  (0x5F3C20: дальний угол ×1.1), `CColSphere::IntersectRay` (0x40FF20) с
  `CGeneral::SolveQuadratic` (0x53CE30).
* `ComputeRouteRoundEntityBoundingBox` (0x5F3DD0): с радиусом 0.175 — если оба конца снаружи
  одной стороны, маршрута нет; если оба в одном сегменте — нет; концы двигаются по полосе ±0.2 у
  каждой плоскости или берутся пересечением со сферой; плоскости выхода и входа; два обхода —
  «левый» (индексы углов вниз) и «правый» (вверх). При `forceDirection` 0 каждый отрезок
  проверяется `CWorld::ProcessLineOfSight` (здания, машины, педы, объекты) по самой линии и по
  линии, сдвинутой на 0.5 м наружу; пед, идущий в ту же сторону (`moveState != 1`,
  `dot ≥ 0`), не мешает. Выбор: свободная сторона; обе свободны — короче; обе заняты — по
  номеру заблокированного отрезка, затем по радиусу bounding sphere помехи (меньше — туда), при
  одной помехе — короче. Первая точка выкидывается, если вторая уже на стороне педа; `to` в
  конце выкидывается всегда (как в exe: в маршруте только углы).

## Хост

* Ближайшая машина — ближайшая по 3D-расстоянию из машин мира педов
  (`PedVehicleEntities`); коробка — `CColModel` машины в `CollisionWorld`.
* Сканер раз в 500 мс у каждого гуляющего педа (`PedWander::Step` вернул «иду»), цель go-to —
  точка его wander.
* Линия видимости маршрута: `CollisionWorld::ProcessLineOfSight` (здания, машины, объекты) и сферы
  `CColModel` педа (`PedPhysicsWorld::PedColModel`) у всех педов мира педов, ближайшее попадание.
* Задача в `FAmbientPedPhysics::WalkRound`; пока она есть, wander стоит (его точка ждёт), пед
  идёт к точкам маршрута со скоростью wander (1.25 м/с), точка достигнута в 0.5 м.

## Отклонения и что не перенесено

* `CEntityScanner` машин (дальность, свой таймер) — нет: каждые 500 мс берётся ближайшая машина
  мира педов.
* Группа событий, приоритеты против других событий и прерывание `CTaskComplexWander` — нет:
  событие обрабатывается сразу, wander просто ждёт.
* `CTaskSimpleAchieveHeading`: пед стоит и поворачивается со скоростью статов, пока курс не в
  допуске (баг 320, `docs/notes/ped-heading.ru.md`); `CTaskSimpleStandStill` перед ним — один шаг.
* `CTaskComplexFollowPointRoute`/`CTaskSimpleGoToPoint` — упрощены до хода со скоростью wander к
  каждой точке (радиус 0.5 м), без анимации бега/шага по `moveState`.
* Прицепы и тягачи (`SetNewVehicle`, длительность таймера через `_ftol`) — нет: прицепов в порте
  нет.
* Объекты — перенесены, см. раздел «Обход объектов» ниже; зданий
  (`CTaskComplexWalkRoundBuildingAttempt`) — не перенесены; обход педов — см. ниже (баг 247). Толпа на снимке 4 упиралась в машину; объекты и другие педы — следующий шаг.
* Игрок (`IsPlayerToQuitCarEnter`, задача посадки) — не трогается: только амбиентные педы.
* Временные здания интерьеров (`InteriorManager_c::GetBoundingBox`) — не нужны: сюда приходят
  только машины.
* x87: у высокого объекта, ни одна часть которого не в пределах ±1 м от высоты, коробка
  ±FLT_MAX; exe держит следующие суммы в регистрах x87 (порядок без переполнения), порт во float
  получает бесконечности. Машины эту ветку не проходят; оракул такие строки считает и не
  сравнивает (987 из 10 500 строк C/H).

## Проверено

* Оракул (Unicorn, x87 PC=24, код exe; `CWorld::ProcessLineOfSight` подменён таблицей ответов,
  порт сверяется по тем же линиям в том же порядке): 1500 машин и объектов (повёрнутые,
  наклонённые, на боку, высокие объекты с боксами и сферами), 4500 углов, 6000 сторон/ближайших
  точек/сфер (в том числе точка ровно в центре), 3000 лучей, 7500 линий видимости (в том числе
  дальние цели под скользящим углом), 6000 маршрутов (`forceDirection` 0/1/2, помехи: пед идёт,
  пед стоит, машина, объект, сама машина, сам пед), 1804 маршрута `WalkRoundCar` (малая и
  большая машина, цель у двери внутри коробки) — 0 расхождений.
* Хостовая ошибка, найденная по пути: педы с отрицательным id не получали тень в реальном времени (см. `frame-time.ru.md`).
* Мутации: 18 поломок, 15 пойманы. Не пойманы, т. к. эквивалентны на реальных входах: граница
  `t <= length` в ближайшей точке и `<= 0.2` в полосе (нужна точная float-равность) и порог
  0.001 скользящего луча в `GetIsLineOfSightClear` (у выпуклой коробки луч с таким углом не
  пересекает полосу до того, как другая плоскость с большим углом перезапишет точку).
  Эквивалентные по построению (z нормалей 0): перестановки слагаемых с `n.z`.
* Поведенческие проверки: машина на пути, обход в стороне, событие сканера, таймер, задача
  кончается, когда машина уехала или вышло время.
* Собраны ядро (`ped_avoidance_comparison`) и цель `SaUnreal Win64 Development`.
* В игре вне экрана (прогоны профиля толпы, `frame-time.ru.md`): за минуту 18 обходов машины в
  толпе из 24 педов, 4 маршрута пройдены, 10 прерваны `ControlSubTask` («машина сдвинулась или
  вышло время») — вероятно, толпа сдвигает стоящую машину больше чем на 0.25 м; не разобрано.
  Сценарий `peds-round-car` добавлен и не запускался; вид обхода на экране не проверен.

# Обход педов педами (баг 247)

Ядро: `Source/SaGameCore/Public/PedAvoidOtherPed.h` + `Private/PedAvoidOtherPed.cpp`. Хост:
`SaBootstrapPedAvoidance.cpp` (`ScanAmbientPedForPeds`, `StepAmbientPedAvoidPed`,
`AmbientPedScanner`), вызов из `SaBootstrapAmbientPeds.cpp`. Оракул:
`tools/prepare_ped_avoid_ped_oracle.py` + `tests/ped_avoid_ped_comparison.cpp`
(`-DSA_PED_AVOID_PED_EXE=<gta_sa.exe>`, тест `ped_avoid_ped_executable_comparison`; без exe —
поведенческие проверки `ped_avoid_ped_behavior`). Сценарий: `peds-round-peds` (не запускался).

Столкновение пед–пед (отталкивание, `CPhysical::ApplyCollision` / `ApplySoftCollision` /
`ApplyFriction` между педами) уже перенесено и сверено (`ambient-ped-physics.ru.md`); не хватало
ИИ, который заранее уводит педа в сторону.

## Цепочка в exe

1. Проверка педов в `CEventScanner::ScanForEvents` (0x606580, вызов 0x607E8A, каждый кадр,
   без своего таймера): если ближайшая сущность сканера педов (`CPedIntelligence+0x170`) есть,
   пед `m_bUsesCollision`, простейшая активная задача — go-to и её moveState ≠ 1. Из 16 педов
   сканера (+0x130): живые, с коллизией, впереди (`(dy·fy + dz·fz) + dx·fx > 0`), сфера 0.7 м
   вокруг них пересекает отрезок от педа до цели go-to (`CColSphere::IntersectEdge` 0x4100E0);
   берётся ближайший по **квадрату** расстояния, начальный порог 2.5 (0x86C8C0) сравнивается с
   квадратом без возведения — т. е. 6.25 м², как в exe. Если найденный тоже идёт (go-to),
   смотрит туда же (`dot ≥ 0.923`), дальше 1 м² и не медленнее (`|v₂|² + 0.25 > |v₁|²`, скорости
   ×50 в xy) — события нет (обгон только быстрым).
2. `CEventPotentialWalkIntoPed::AffectsPed` (0x4AE800): жив, другой пед есть, moveState ≠ 1;
   не одна групповая задача (0x4B2/0x4BF/0x4B3) одного типа; не бьёт этого педа (0x3A8, 1000);
   простейшая задача — go-to.
3. `CEventHandler::ComputePotentialPedCollideResponse` (0x4C2610), решение 917:
   `CTaskComplexAvoidOtherPedWhileWandering(пед, цель, moveState)` (moveState события, если
   активная задача — go-to, иначе 4); у последователя банды — флаг 4 (+0x5C).
4. `CreateFirstSubTask` (0x674610): start = позиция педа; `ComputeDetourTarget` (0x672180) =
   `ComputeAvoidSphere` (0x672080: сфера 1.05 м вокруг педа, затем пока соседи сканера, не из
   группы, задевают её сферами 1.05 м — `NearbyPedsInSphere` 0x671FE0 — сфера пересчитывается
   `ComputeSphere` 0x66A320: центр — среднее, радиус — максимум расстояния в xy **плюс 1.05**;
   gta-reversed эту добавку теряет) + `ComputeRouteRoundSphere` (0x66A7B0: start, цель и центр
   на высоте педа) → `CPedGeometryAnalyser::ComputeRouteRoundSphere` (0x5F1890). Есть обход —
   `CTaskSimpleGoToPoint(moveState, detour, 0.5)`, таймер «не бросать» 2000 мс, флаг
   `bIgnoreHeightCheckOnGotoPointTask`.
5. `ControlSubTask` (0x6721B0): педа нет — конец; таймер 200 мс; SetUpIK; стоящая подзадача
   идёт дальше; `m_AnotherStaticCounter` (+0x274) > 30 — `CTaskSimpleStandStill(500 +
   rand(0..2000))`; |dz| > 3 — конец; другой идёт туда же (go-to, 2 с прошли, dot ≥ 0.923, мы
   не быстрее +0.25, дальше 1 м²) — конец; дальше `2.5² + 1` м² — конец; каждые 200 мс
   обход пересчитывается (`UpdatePoint`), не нашёлся — конец. `CreateNextSubTask` (0x66A2C0):
   после стояния — снова первая подзадача, после go-to — конец.
6. `CPedGeometryAnalyser::ComputeRouteRoundSphere` (0x5F1890): цель внутри сферы — выносится
   по лучу start→цель (дальняя точка); луч от цели в сторону от педа не задевает сферу или
   сфера дальше цели — обхода нет (detour = цель); иначе точка пути, ближайшая к центру,
   выталкивается на сферу. Если последний луч промахнулся, detour остаётся прежним (как в exe).
7. `CPedIntelligence::ProcessStaticCounter` (0x605650): +0x278 растёт без go-to шага/бега
   (беззнаковый, −1 → 4), +0x274 — шаги go-to, на которых пед не отошёл на 0.25 м от точки,
   где отходил последний раз (только если +0x278 ≤ 4, т. е. есть `m_pDamageEntity`).

## Хост

* Сканер педов — 16 ближайших педов мира педов в пределах 15 м, по возрастанию расстояния.
  `CEntityScanner` (его дальность, таймер и порядок) не перенесён.
* У другого педа «простейшая задача — go-to», если он не игрок и `moveState == 4`; живой —
  `pedState` не 54/55; групп у амбиентных педов нет (`AreInSameGroup` = false).
* Проверка идёт каждый шаг 30 Гц у педа, который идёт по wander (после проверки машин; пока
  идёт обход машины, педов не проверяет). Событие обрабатывается сразу, wander ждёт.
* Задача: пед идёт к точке обхода со скоростью wander (1.25 м/с), точка достигнута в 0.5 м (xy).
  Ответ задачи (падение, смерть) сбрасывает обход.
* `ProcessStaticCounter` — каждый шаг у амбиентного педа: go-to = «идёт», `m_pDamageEntity` —
  `State.damageEntity`.

## Отклонения и что не перенесено

* `SetUpIK`/`QuitIK` (взгляд на цель) — не перенесены, хост пишет это в лог один раз.
* Приоритеты событий, группа событий, decision maker для события 13 — нет: ответ всегда 917
  (`TASK_COMPLEX_AVOID_OTHER_PED_WHILE_WANDERING`); `CTaskComplexPartnerShove` (0x4B9) — нет.
* Последователь банды (флаг 4, цель от лидера `CalculateOffsetPosition`) — не подключён: у
  ядра нет обновления цели, хост для последователей задачу не создаёт.
* `m_WantsToQuit` (+0x5C бит 1) — никто его не ставит у амбиентных педов; поле есть.
* Задача обхода не вешается на игрока и на педов со своими задачами.
* `CTaskComplexAvoidEntity` — не перенесён; объекты — см. ниже.

## Проверено

* Оракул (Unicorn, x87 PC=24, код exe; подменены выбор задач, IsAlive, группы, событие,
  operator new, конструкторы подзадач, UpdatePoint, rand, SetUpIK): 4000 случаев примитивов
  сферы, 4000 `ComputeRouteRoundSphere`, 6000 толп (сканер, счётчик застревания, сфера обхода,
  `CreateFirstSubTask`) и 12 030 шагов `ControlSubTask` после них (1005 событий, 4098 обходов,
  все исходы: конец, держать, `UpdatePoint`, стояние) — **32 030 случаев, 0 расхождений**.
* По пути: Ghidra показывает регистровые FSUB/FSUBR в `IntersectEdge` наоборот; какой корень
  в out1, решил оракул (out1 — вход или начало, out2 — выход или конец).
* Мутации: 10 поломок, 8 пойманы. Не пойманы: перестановка слагаемых `along` в
  `ComputeRouteRoundSphere` (у задачи z пути и центра совпадают, слагаемое с z — ноль) и порог
  `near > 1e-3` вместо `> 0` в `IntersectEdge` (корень в (0, 0.001) не встретился).
* Поведенческие проверки (`ped_avoid_ped_behavior`): встречный пед даёт событие, идущий
  впереди так же — нет, обгон быстрым — да, сзади — нет; обход на сфере 1.05 м в сторону от
  смещения; двое рядом — одна большая сфера; таймер 200 мс; стояние при застревании; конец,
  когда пед далеко или пропал.
* Unreal-цель не собиралась, игра не запускалась (по правилу «пишем сейчас, проверяем раз»).

# Обход объектов, ответ на касание машины и объекта, заблокированный узел wander (баг 247, остаток)

Ядро: `Source/SaGameCore/Public/PedWalkRoundObject.h` + `Private/PedWalkRoundObject.cpp`,
`PedWander.h/.cpp` (`ScanForBlockedNode(s)`), `PedGeometry` (у `RouteRoundEntityBoundingBox`
появился радиус). Хост: `SaBootstrapPedAvoidance.cpp` (`NearestPedObject`, `PedObjectTarget`,
`ScanAmbientPedForObjects`, `StartAmbientPedWalkRoundObject`, `StepAmbientPedWalkRoundObject`,
`StartAmbientPedWalkRoundCar`, `QueueAmbientPedCollisionEvent`, `AnswerAmbientPedCollisionEvent`,
`ScanAmbientPedWanderNodes`), вызовы из `SaBootstrapAmbientPeds.cpp` и `PedProcessFirst`
(`SaBootstrapCarHitsPed.cpp`). Оракул: `tools/prepare_ped_walk_round_object_oracle.py` +
`tests/ped_walk_round_object_comparison.cpp` (`-DSA_PED_WALK_ROUND_OBJECT_EXE=<gta_sa.exe>`, тест
`ped_walk_round_object_executable_comparison`; без exe — `ped_walk_round_object_behavior`).
Сценарий: `peds-round-objects` (не запускался). Строка лога: «Peds round objects: …».

Почему педы шли в машины, хотя `CTaskComplexWalkRoundCar` уже был (баг 81): обход запускался только
сканером «машина впереди» раз в 500 мс; пед, который всё-таки упёрся в машину (сканер не успел, машина
подъехала, маршрут обхода кончился у борта), получал `CEventVehicleCollision` только как счётчик —
ответа (`ComputeVehicleCollisionResponse`) не было. Объектов (скамейки, урны, столбы-объекты) никто не
обходил вовсе.

## Цепочка в exe

1. `CObjectPotentialCollisionScanner` (0x606890): тот же CTaskTimer 500 мс, что у машин; не игрок,
   простейшая задача — go-to с moveState ≠ 1. Ближайший объект `CObjectScanner::ScanForObjectsInRange`
   (0x5FFF30 → `CEntityScanner::ScanForEntitiesInRange` 0x5FFA20, свежий сканер на стеке): не
   подбираемый (+0x140 бит 0x1), не сломанный (бит 0x400), `bUsesCollision`; ближе 7.5 м (квадрат
   разности, 0x406DA0); высота педа в ±1 м от сферы (`GetBoundCentre` z ± радиус; NaN проходит, как
   у флагов x87); `GetIsLineOfSightClear` (0x5F5A30) не чист и путь внутри коробки > 0.5 м; и линия
   от точки на 0.75 м ниже педа до цели задевает колмодель объекта (`GetIsLineOfSightClear`
   0x5F2F00 → `CCollision::TestLineOfSight`). Тогда `CEventPotentialWalkIntoObject(объект, moveState)`.
2. `CEventPotentialWalkIntoObject::AffectsPed` (0x4B4950): не игрок, жив, объект есть, moveState ≠ 1,
   пед не прикреплён, объект не прикреплён к педу, у объекта нет `bDisableMoveForce` (+0x40 бит 0x20),
   все стороны коробки модели ≥ 0.01; активная задача не `TASK_COMPLEX_AVOID_ENTITY` (0x3AB, +0xC) и
   не `CTaskComplexWalkRoundObject` (0x1FE, +0x1C) этого же объекта (gta-reversed первую проверку
   теряет).
3. Ответы `ComputeObjectCollisionPassiveResponse` (0x4BBB90; объект, не в машине, moveState ≠ 1,
   простейшая — go-to) и `ComputeObjectCollisionResponse` (0x4B92B0; то же без проверки машины):
   `CTaskComplexWalkRoundObject(moveState, цель go-to, объект)`.
4. Объектная ветка `CCollisionEventScanner::ScanForCollisionEvents` (0x604F70): интенсивность (у
   стоящего педа, если объект не статичный, — уменьшенная на `(n.y·shift.y + n.x·shift.x)·масса`,
   не ниже 0, 0x420800) ≤ 1 (2 у игрока), или объект статичный (`GetIsStatic` 0x4633E0), или пед не
   стоит, или объект — его `m_pContactEntity`, или объект прикреплён к себе → `CEventObjectCollision`
   (0x4ACCF0) с исходной интенсивностью; иначе урон от летящего объекта (0x605036, не перенесён).
   `CEventObjectCollision::AffectsPed` (0x4ACE30): пед не прикреплён, объект есть, без
   `bDisableMoveForce`, не игрок, жив.
5. `CTaskComplexWalkRoundObject` (0x655020, 0x54 байта):
   * `ComputeRouteRoundObject` (0x6551D0): `ms_fPedNominalRadius` = 0.7 на время
     `ComputeRouteRoundEntityBoundingBox` (0x5F6110 → 0x5F3DD0: первая проверка при 0.175, с 0x5F3E8D
     — радиус вызывающего, т. е. 0.7), потом плоскости (0x5F3660) и сторона (0x5F3AC0) при 0.35;
     возвращает расстояние педа от его стороны.
   * `CreateFirstSubTask` (0x657380): нет объекта или маршрута — задачи нет. Таймер 4 с (8 с шагом),
     запомнены позиция, forward, right объекта. Дальше порога (2/4/6 м по moveState) от первой точки,
     от своей стороны и точка впереди (`(z·fz + y·fy) + x·fx > 0`) — сразу
     `CTaskComplexFollowPointRoute`; иначе `CTaskSimpleAchieveHeading(курс, 1.0, 0.2)` (у машины 0.1).
   * `ControlSubTask` (0x6575F0): объекта нет, маршрут дольше таймера, `+0x274 > 30`, объект сдвинут
     больше чем на 0.25 м (квадрат z, y, x) или повернулся (dot < 0.9) → `MakeAbortable(URGENT)` и
     `CTaskSimpleStandStill(500)`; во время стояния движение объекта не проверяется.
   * `CreateNextSubTask` (0x657220): после поворота — маршрут; если он пуст — ближайшие точки коробки
     педа и цели: одна сторона — маршрут из этих двух точек, разные — 
     `CTaskComplexGoToPointAndStandStill(4, точка педа, 0.5, 2.0)`; после него — маршрут (пустой —
     конец); после маршрута и стояния — конец.
6. Касание машины: сканер (0x604ACA, уже в `CarHitsPed`) поднимает у не-игрока
   `CEventVehicleCollision(piece, интенсивность, машина, нормаль, точка, GetMoveStateFromGoToTask, 0)`;
   направление обхода +0x31 — 0. `AffectsPed` (0x4B2EE0): жив; evade ≠ 0 — да; машина есть, пед не в
   машине, не лодка (тип 5); `-(нормаль·forward педа) ≥ 0.35`; при go-to — стороны педа и цели
   разные (иначе нет, если нет прицепа); активный `CTaskComplexWalkRoundCar` или
   `CTaskComplexHitPedWithCar` этой же машины — нет. `ComputeVehicleCollisionResponse` (0x4BD6A0),
   не игрок: evade 1 — шаг в сторону; |скорость машины| (sqrt, не квадрат, как у gta-reversed) > 0.05 —
   `CTaskComplexHitPedWithCar` и `bPushedAlongByCar`, если машина не игнорируемая; без go-to — сбивание
   при > 0.001; стоит на машине — прыжок, если курс почти достигнут (< 0.01) и
   `CanPedJumpObstacle`; moveState события 1 — ничего; иначе `CTaskComplexWalkRoundCar(moveState, или
   бег в группе, цель, машина, IsPedGoingForCarDoor, 0)`. gta-reversed читает moveState не из того
   поля и сравнивает квадрат скорости.
7. `CTaskComplexWander::ScanForBlockedNodes` (0x674560) из `ControlSubTask` (0x674CF4), пока
   подзадача — go-to и у `m_NextNode` area ≠ −1: узел (`TakeWidthIntoAccountForWandering` + 1 по z)
   в 3 м от педа (xy) и ближе `радиус сферы + 1` (xy) к ближайшему педу сканера педов или ближайшей
   машине сканера машин (0x671EF0, 0x66F4C0) → go-to прерывается на досуге (`MakeAbortable(LEISURE)`:
   флаг +0x20 бит 1, go-to кончается на следующем `ProcessPed`, 0x66DAE7); следующий узел за ним
   считается на копиях (члены wander не меняются); если он тоже занят или равен `m_LastNode`
   (сравнение значений, 0x420920; gta-reversed сравнивает адреса) — `m_bAllNodesBlocked`, и вместо
   следующего go-to — `CTaskSimpleScratchHead`, после которого направление +1 и новый узел.
8. `CTaskSimpleGoToPoint` своей проверки препятствий не имеет (`ProcessPed` 0x66D710 зовёт только
   `ScanForEventsNow`): флага вроде `m_bAvoidObstacles` в exe нет; обход делают сканеры выше.

## Хост

* Ближайший объект — ближайший по 3D (порядок y, x, z) объект повторяющихся секторов в 15 м от педа;
  флаги — из `PedPhysicsObject` мира педов, разбитый (`HiddenObjects`) считается `bIsBroken`.
* Сканер объектов — каждые 500 мс у гуляющего педа после сканера машин и до проверки педов; задача
  обхода объекта, как у машины, держит wander; точка маршрута достигнута в 0.5 м, шаг 1.25 м/с,
  курс ставится сразу.
* Касание: `PedProcessFirst` ставит событие в `PendingCollisionEntity` (машина — после
  `ScanVehicleCollisionEvent`, если она насчитала `CEventVehicleCollision`; объект — если касание
  лёгкое), следующий шаг wander отвечает: обход машины (с `forceDirection` события) или объекта.
  Ответ даётся, только пока пед идёт по wander или обходит машину (её обход может замениться обходом
  другой машины); во время обхода педа или объекта событие отбрасывается.
* Заблокированный узел — каждый шаг, пока wander идёт (не ждёт), ближайший пед сканера педов (радиус
  сферы колмодели педа) и ближайшая машина мира педов (радиус её колмодели).

## Отклонения и что не перенесено

* Группа событий и приоритеты: события обрабатываются сразу, в порядке машина → объект → пед.
* `CTaskSimpleScratchHead`: клип не играется, пед стоит 2 с (как заглушка в `PedReactionTasks`).
* `CTaskComplexGoToPointAndStandStill`: стояние в точке (2 с) не играется.
* Ответы на касание машины, кроме обхода: шаг в сторону, `CTaskComplexHitPedWithCar`, прыжок
  (`CanPedJumpObstacle` 0x5F1B00 не перенесён, для амбиентных педов — false), `bPushedAlongByCar` —
  хост пишет в лог один раз. Урон от тяжёлого объекта (0x605036) — тоже лог один раз.
* `ScanForBlockedNodes` прерывает go-to в тот же шаг, в exe go-to кончается на следующем
  `ProcessPed` (разница в один кадр).
* Сканер объектов: дальность `CEntityScanner` (+0xBC/+0xC0) взята 15 м, как у сканера педов.
* Игрок и педы со своими задачами не обходят.

## Проверено

* Оракул (Unicorn, x87 PC=24, код exe; подменены `ProcessLineOfSight` таблицей ответов, operator new,
  конструкторы задач, менеджер задач, IsPlayer/IsAlive, группа событий, сканеры, `GetIsStatic`,
  урон тяжёлого объекта, хвост сканера для игрока, `TakeWidthIntoAccountForWandering`): 1200
  объектов и машин, 2400 маршрутов `ComputeRouteRoundObject`, 2400 `CreateFirstSubTask`, 3600
  `ControlSubTask`, 2400 `CreateNextSubTask`, 3600 сканов объектов (909 событий), 2400
  `AffectsPed`, 2400 касаний объектов, 1161 `CEventVehicleCollision::AffectsPed`, 1161 ответов
  (все пять исходов), 400 ответов на касание объекта, 3000 заблокированных узлов — **0 расхождений**
  (1362 строки высоких объектов вне диапазона float не сравниваются, как в обходе машин).
* По пути: Unicorn кэширует транслированный код, поэтому заглушки подзадачи читают ответ из памяти,
  а не переписываются между вызовами.
* Мутации: 12 поломок, 11 пойманы; не поймана перестановка двух слагаемых в «толчке» педа
  (сумма двух чисел коммутативна — эквивалентна по построению).
* Поведенческие проверки (`ped_walk_round_object_behavior`) и тесты обхода машин, педов, реакций,
  трафика, угона — проходят.
* Unreal-цель не собиралась, игра и сценарий `peds-round-objects` не запускались (пишем сейчас,
  проверяем раз).


## Недостающие запросы PedGeometry (issue #101)

Источник дополнения: Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Peds/PedGeometryAnalyser.cpp` (GPL-3.0). Все ожидаемые значения получены
из проверенного GTA SA 1.0 US (`237dcd1b…e0e059`), а не из matching/C++-порта.

- `0x5F3640 ComputePedHitSide` передаёт physical velocity в тело `0x5F1E70`:
  отрицание, нормализация, направления forward/-right/-forward/right, последний
  максимум при равенстве. API принимает уже разрешённую позу педа и velocity.
  Проверенный контракт — конечные координаты, ортонормальная поза. Случай NaN
  или невалидной позы, где оригинал читает неинициализированный iDir, не обещается.
- `0x5F3650 ComputeEntityBoundingBoxCorners` — прямой переход к ранее доказанному
  BoundingBoxCorners; отдельной копии вычисления нет.
- `0x5F36A0 ComputeEntityBoundingBoxSegmentPlanes` и
  `0x5F3B40 ComputeEntityBoundingBoxCentreUncachedAll` композируют существующие
  corner/centre/plane-функции в том же порядке. Сегментный overload теперь используется
  существующим HitSide(point, entity), вызываемым обходом машин/объектов и CarJack.
- `0x5F3880 LiesInsideBoundingBox`: строгая проверка сферы, затем true при **любой**
  отрицательной плоскости. Это условие оригинала, а не стандартный all-planes inside.
  Плоскости строятся на высоте педа, не проверяемой точки.
- `0x5F3970 IsEntityBlockingTarget`: отсечение высоты строго выше 3 метров;
  сравнение 2D-расстояния с суммой **квадратов** радиусов; затем смещение плоскостей
  на targetRadius × 0.5. Перенесённый фрагмент `0x4096F8` выполняется самим oracle.
  Нестандартные формулы не исправлены. Для незаписанных x87 промежуточных значений
  сохранены PC=24 и расширенный диапазон экспоненты через существующий Round24.
- `0x5F3BC0 ComputeEntityHitSide(ped, entity)` разрешает позицию педа и использует
  существующий HitSide(point, entity); ядро принимает уже разрешённый point.
- `0x5F6110 ComputeRouteRoundEntityBoundingBox` — overload с from=pedPosition,
  делегирующий существующему полному расчёту маршрута.

`tools/prepare_ped_geometry_queries_oracle.py` +
`tests/ped_geometry_queries_comparison.cpp`: 192 синтетических модели, 1536
сравниваемых случаев (192 corners, 192 segment planes/centres, 768 inside/blocking/
entity-hit-side, 192 physical-hit-side, 192 routes), 0 расхождений. Выполняются
настоящие callees геометрии, включая route. Единственная замена — внешний world
ProcessLineOfSight, отвечающий «нет препятствий»; сравниваются и все запрошенные
отрезки. Настройка моделей переиспользует существующий avoidance oracle,
общая машина/fixture — новые ExeOracle/OracleFixture. Проверены обе формы хранения
позиции педа, точная граница сферы, высота 3 метра, ties и нулевая скорость.
Мутации воспроизводятся через `tools/ped_geometry_queries_mutations.json`.

Новых ABI-layout, host-контрактов и отклонений от EXE нет, новый ADR не нужен.
Consumer: production host `SaBootstrapPedAvoidance.cpp` → задачи обхода → HitSide →
новый segment-plane overload. Новые inside/blocking-запросы и overload маршрута пока
не подключены к этому host; игровой ComputeClearTarget из EntitySeekPositions
этим дополнением не заменяется. Большие/tall collision-модели остаются в старом
oracle; новый набор их не расширяет. Unreal не собирался/не запускался, сценарии и
видимое поведение не проверены. Итоговые build/CTest/audit — в PR.
