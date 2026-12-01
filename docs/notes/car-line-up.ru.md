# Пед у двери машины: выравнивание, путь к двери, выход из перевёрнутой (баги 35, 107, 193)

Источник — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), Ghidra (`sa-exe`) и дизассемблер; gta-reversed —
только карта имён.

## Файлы

- Ядро: `Source/SaGameCore/Public/CarLineUp.h`, `Private/CarLineUp.cpp` (выравнивание, перевёрнутая машина);
  `ComputeRouteToDoor` и константы маршрута в `CarJack.h` / `CarJack.cpp`; `RtQuatSetupSlerpCache` и
  `RtQuatSlerp` вынесены из `IkBlendKeyframe` в `IkChain.h` (поведение IK не изменилось, оракул `use_gun` проходит).
- Оракулы: `tools/prepare_car_line_up_oracle.py` → `tests/car_line_up_comparison.cpp` (CMake
  `SA_CAR_LINE_UP_EXE`, `cmake/CarLineUp.cmake`); строки `D` в `tools/prepare_ped_avoidance_oracle.py` →
  `tests/ped_avoidance_comparison.cpp` (`SA_PED_AVOIDANCE_EXE`). Поведение — `tests/car_line_up_behavior.cpp`.
  Порча — `tests/data/car_line_up_mutations.json`, `tests/data/car_door_route_mutations.json`.
- Хост: `SaBootstrapVehicle.cpp` (`LineUpPed`, `MakeDoorRoute`, `SetPedOut`, шаги `GoToDoor`, `Align`,
  `OpenDoor`, `PullOut`, `GetIn`, `CloseDoor`, `GetOut`, `CloseOutside`), `SaBootstrapPedAvoidance.cpp`
  (`PedLineOfSight` — линия видимости, общая с обходом машин пешеходами), `SaVehicleSession.h`.
- Сценарии `car-door-route`, `car-crawl-out` (не запускались), `car-enter-seat` покрывает и `CarLineUp`.

## Выравнивание (CTaskUtilityLineUpPedWithCar, баг 107)

| Функция exe | Адрес | Что в порте |
| --- | --- | --- |
| конструктор | 0x64FBB0 | смещение, z = −1000, конец = сейчас + длительность, режим, дверь |
| CTaskComplexEnterCar::CreateTaskUtilityLineUpPedWithCar | 0x63ACC0 | у двери: смещение = дверь (`CCarEnterExit::GetPositionToOpenCarDoor`) − пед, 600 мс, режим 0 |
| CTaskComplexLeaveCar (0x63BAE0) | 0x63BAE0 | без смещения, 0 мс, режим 0; после `CTaskSimpleCarGetOut` — режим 2 (0x641D5D) |
| GetLocalPositionToOpenCarDoor | 0x64FC10 | сиденье (переднее; у модели лодки — +0), доля `m_fSeatOffsetDistance` (у фургона задние двери — 0), смещение двери анимационной группы по двери; порядок округлений по инструкциям (двери 8/9 — сумма сохраняется во float, 10/11 — нет) |
| GetPositionToOpenCarDoor | 0x650A80 | матрица машины × локальная точка + позиция |
| ProcessPed | 0x6513A0 | всё для автомобиля, лодки, квадроцикла: курс (машина на крыше, up.z ≤ −0.8: двери 8/9 — курс − π; дверь 18 — + π; режим 2 курс не трогает), доли места и высоты по анимации и `ComputeCriticalBlendTime` (0x6E3C80; выравнивание кодирует время как 11 + x, посадка — как есть, выход — 1 − …), высота: `FindZCoorForPed` у двери при полной доле места, если не ниже «линии земли» машины − 0.5, у погружённой в воду машины — нет (у перевёрнутой лодки + 1), падение в режимах 1/2 (vz − timeStep · 0.008), смещение, гаснущее за время, поворот текущего курса на (1 − доля) пути, ориентация: slerp педа → машины на CAR_getin (0x167..0x16A), машины → курса на CAR_getout (0x175..0x178), при доле места ≤ 0.2 — матрица машины в точке двери с долей 0, иначе курс без наклона (`CPlaceable::SetOrientation(0, 0, r)` через `CMatrix::SetRotate`) |

В хосте каждая подзадача посадки и выхода зовёт `ProcessLineUpPedWithCar` со своей анимацией, как их
`SetPedPosition` (0x645C70, 0x645F80, 0x6480E0, 0x6467A0, 0x6463F0, 0x6472F0, 0x6465E0). Раньше хост
сам вёл педа к двери линейно по прогрессу CAR_align, ставил в точку двери на открытии и брал только долю
смещения сиденья (без высоты, без slerp, без гаснущего смещения) — отсюда рывки бага 107.

### Не перенесено / отклонения

- Байки: место двери через `CBike::GetCorrectedWorldDoorPosition` и своя доля высоты (0x651AFA) — у байков
  остаётся прежняя ветка хоста (ae0d571).
- CAR_jumpin_LHS (0x16B, матрица машины, повёрнутая на π), анимации, чей индекс смещения двери exe берёт из
  указателя (0x179, 0x180..0x182 и прочие), и 0x185/0x186 с флагом группы (смешение со смещением группы 0) —
  `LineUpAnimPorted` = false, лог один раз.
- Поворот текущего курса exe делает раз в кадр; хост — раз в кадр 30 FPS (`Rate.Tick()`), как у байков.
- Квадроцикл хост не отличает (подтип 2 не ставится) — у него будет матрица машины при доле ≤ 0.2.
- `x87 FILD` хранит счёт миллисекунд целиком, порт — во float: разница только при концах дальше 2^24 мс
  (нереально: конец не дальше 600 мс); оракул генерирует только реальные концы.
- `CCarEnterExit::CarHasDoorToClose` в хосте — «доля открытия двери не 0» (повреждённые/оторванные двери не
  ведутся).

## Выход из перевёрнутой машины (баг 193)

| Функция exe | Адрес | Что в порте |
| --- | --- | --- |
| CUpsideDownCarCheck::IsCarUpsideDown | 0x463830 | (up.z < 0.3 и колёс на земле < 4 — колёса только у автомобиля/байка) или up.z < 0, **и** `CanPedStepOutCar(false)`; в gta-reversed последняя проверка перевёрнута — взято из exe |
| CTaskSimpleCarGetOut::ComputeAnimID | 0x647330 | автомобиль: флаг = перевёрнута; машина на боку двери (right.z < −0.5 у дверей 10/11, > 0.5 у 8/9) — флаг снимается; с флагом — CAR_crawloutRHS (0x6C, двери 10/11) / CAR_crawloutRHS2 (0x6D, 8/9) группы 0, иначе CAR_getout_* группы машины (`GetGroup` возвращает байт со знаком) |
| CTaskSimpleCarGetOut::ProcessPed | 0x64DC70 | с флагом дверь не открывается |
| CVehicle::IsUpsideDown | 0x6D1D90 | up.z < −0.9 |
| CTaskComplexLeaveCar::CreateNextSubTask | 0x6419F0 | после выхода: дверь открыта — закрыть снаружи, иначе сразу `CTaskSimpleCarSetPedOut` (у ползущего дверь закрыта) |

В хосте: `-SaVehicleUpsideDown` кладёт машину `-SaVehicle` на крышу (для проверок).

## Путь к двери вокруг машины (баг 35)

| Функция exe | Адрес | Что в порте |
| --- | --- | --- |
| CTaskComplexGoToCarDoorAndStandStill::ComputeRouteToDoor | 0x645910 | пед и дверь проецируются на плоскость своей стороны коробки машины (`ComputeEntityHitSide` 0x5F3AC0, `ComputeEntityBoundingBoxPlanes` 0x5F3660 на высоте педа), между ними углы `ComputeRouteRoundEntityBoundingBox` (0x5F3DD0, без принудительной стороны); до 8 точек |
| CreateFirstSubTask | 0x64D440 | путь перекрыт сферами машины (`IsPathToDoorBlockedByVehicleCollisionModel`) — маршрут (0x389), иначе прямо (900) |
| CreateSubTask | 0x64A76D | `CTaskComplexFollowPointRoute(moveState, route, 0, 0.5, 5.0, …)` |
| ControlSubTask для 0x389 | 0x64A9F6 | вне 50 м — конец; путь свободен — прямо к двери; дверь сдвинулась больше 0.01 — маршрут заново |
| CreateNextSubTask для 0x389 | 0x64D3F8 | маршрут пройден — прямо к двери |

Не перенесено: собственные подзадачи `CTaskComplexFollowPointRoute` (CreateTask 0x669090,
CalcGoToTaskType, CalcBlendRatio, замедление 5 м) — каждая точка проходится `CTaskSimpleGoToPoint` бегом с
радиусом 0.5 (лог один раз). Пассажирские двери (`GetNearestCarPassengerDoor`) — как и раньше, не ведутся.

## Проверки

- Оракул выравнивания (Unicorn; RenderWare vector module открыт, как в `use_gun`): 9000 случаев
  (6000 `ProcessPed`, 1500 `IsCarUpsideDown`, 1500 `ComputeAnimID`), seed 20261124, 0 расхождений.
  Порча: 20 из 20 поймано.
- Оракул маршрута: 1804 случая `ComputeRouteToDoor` (с ответами линии видимости), 0 расхождений; порча
  3 из 3. Порча «плоскости на высоте двери» не ловится — для машины (вертикальные стороны) она эквивалентна.
- `car_line_up_behavior`, `ped_avoidance_behavior`, `carjack_behavior`, `leave_car_behavior`, `use_gun`
  (с оракулом) — проходят.
- Не проверено: сборка Unreal, сценарии `car-door-route`, `car-crawl-out`, `car-enter-seat`, вид в игре
  (рывки, ползание), сравнение с кадрами оригинала.

## Посадка: открытая дверь и переход на сиденье (баги 272, 271)

| Функция exe | Адрес | Что в порте |
| --- | --- | --- |
| CTaskComplexEnterCar::CreateNextSubTask_AfterSimpleCarAlign | 0x63F970 | после `CAR_align` дверь открывается, только если `CCarEnterExit::CarHasDoorToOpen`; иначе сразу вытаскивание / посадка, а при «выйти после открытия» — конец задачи |
| CCarEnterExit::CarHasDoorToOpen | 0x64EDD0 | `sa::CarHasDoorToOpen`: дверь не снята (IsDoorMissing 0x6A6500) и не открыта полностью (IsDoorFullyOpen 0x6A22D0 → CDoor::IsFullyOpen 0x6F4820: \|угол\| ≥ \|угол открытия\| − 0.5, double) |
| CTaskSimpleCarSetPedInAsDriver::ProcessPed | 0x64B950 | `RemoveGetInAnims` (0x64F6E0: частичные анимации — дельта −1000, удалить), `AddInCarAnim`, задача вождения; матрицу педа не трогает |
| CTaskSimpleCarShuffle::SetPedPosition | 0x646920 | `SetPedPositionInCar` только у педа с bInVehicle (его ставит SetPedInAsDriver) и весом анимации ≤ 0.9; до этого — линейка с `CAR_shuffle` |

Причины 271 (замерено `-SaEnterCarLog`, корневая кость в системе нарисованной машины, машина через
правую дверь с пересадкой): (1) при пересадке хост ставил CJ на пассажирское сиденье, а корень
`CAR_shuffle` отсчитан от места у двери — в начале пересадки тело прыгало на 0.95 м к водителю;
(2) после пересадки `CAR_shuffle` гас с дельтой −4: CJ, уже поставленный на место водителя, ещё
четверть секунды нёс смещение анимации — корень уходил на 0.8 м наружу через левую дверь и
возвращался; (3) в шаге `SetPedInAsDriver` хост сразу сажал CJ на сиденье, а кадры скелета были
взяты до `CAR_sit` — теперь на сиденье он садится со следующего шага (`SeatedThisStep`), как в exe
(SetPedPosition задачи вождения). Так же для велосипеда (`BIKE_RIDE`, `PlaceBikeRider`, `StepBikeRider`).

Угол двери при решении берётся у самой двери (`ASaVehicle::DoorOpenAngle`), а не из прошлой посадки.
`-SaVehicleDoorOpen` открывает обе передние двери машины `-SaVehicle`; сценарий `car-enter-door-open`.

Проверено (пакет ветки, вне экрана): наибольший скачок корня между нарисованными кадрами 0.24 м → 0.013–0.02 м
в `car-enter-seat`, `car-door-route`, `car-enter-door-open`, `bike-enter-right`; с открытой дверью
`CAR_open` не играет (`door 8 is already open (1.257 rad)`), дверь остаётся открытой до `CAR_closedoor`.
Серия кадров пересадки: `build\port-frames¹\seat-shuffle-sheet.png` в основной копии.
Не проверено: левая дверь без пересадки отдельным прогоном, кадры оригинала, частично открытая дверь
(как в exe, `CAR_open` сначала ставит её в 0 до своего окна), полный `ctest`.
