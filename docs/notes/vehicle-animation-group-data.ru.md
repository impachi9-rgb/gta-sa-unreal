# Данные групп анимаций машин

Задача #193. Поведение восстановлено по инструкциям собственного `gta_sa.exe`
1.0 US, SHA-256
`237DCD1B36CB3B552F8B9968FD3E6478C6B6F724A71BD4F70DF409ED2EF0E059`.
Код gta-reversed не использовался. Использован существующий portable-тип
`VehicleAnimationGroup`; адреса и смещения x86 не добавляются в core.

## Перенесено

| Адрес | Функция |
| --- | --- |
| `0x5B9E40` | `CVehicleAnimGroup::CopyAnimGroup` |
| `0x5B9EB0` | `CVehicleAnimGroup::InitAnimGroup` |
| `0x5BD420` | `CVehicleAnimGroup::CVehicleAnimGroup` |
| `0x639FC0` | `CVehicleAnimGroupData::GetGroupForAnim` |
| `0x639FE0` | `CVehicleAnimGroupData::UsesTruckDrivingAnims` |
| `0x645600` | `CVehicleAnimGroupData::GetAnimDoorOffset` |
| `0x645630` | `CVehicleAnimGroupData::GetInOutTimings` (включая `0x40A238`) |
| `0x6D09E0` | `CVehicleAnimGroupData::UsesKartDrivingAnims` |

Также перенесена логика ленивого кэша `ComputeAnimDoorOffsets` (`0x6E3D10`)
для семи допустимых видов смещения. Выбор группы переиспользует
`VehicleAnimGroupForAnim` (`0x6E3B00`); исправлено расширение выбранного байта
со знаком, как в обоих `MOVSX` оригинала. Байт 128–255 возвращается как
-128…-1, обычные ID 0–127 не меняются.

Конструктор обнуляет ID, флаги, 13 таймингов и первые пять из семи смещений;
последние два смещения и два байта padding существующего типа сохраняются.
Copy/Init копируют только ID, флаги и тайминги, сохраняя весь кэш смещений
и padding. Self-copy допустимо. Init сохраняет только младшие байты ID.
Truck читает бит 3 specialFlags, Kart — бит 2. InOutTimings возвращает пару
start/end выбранного из четырёх индексов.

Кэш смещения считается пустым, только если все три компоненты равны нулю
(оба знака нуля допустимы). Любая ненулевая компонента, включая subnormal,
а также NaN означают hit. В EXE эта проверка — сумма квадратов в x87;
его диапазон экспоненты не сужается до float при PC=24. Поэтому обычная
float-сумма квадратов ошибочно даёт miss при underflow. Точная эквивалентная
проверка компонент записана в [ADR 0178](../adr/0178-vehicle-offset-cache.ru.md).

При miss вид смещения выбирает анимацию 0x167, 0x169, 0x16B, 0x175, 0x177,
0x17A или 0x17B; группа определяется её флагом. Хостовый callback
`VehicleAnimationTranslation` делает lookup/decompression и возвращает
последнюю translation либо отсутствие для sequence без кадров. Core сохраняет
её в кэше. При отсутствии кадров нулевой кэш остаётся пустым, и следующий
запрос снова вызывает lookup. Реальная библиотека анимаций остаётся у хоста.

## Доказательство

`tools/prepare_vehicle_anim_group_data_oracle.py` +
`tests/vehicle_anim_group_data_comparison.cpp`: 6656 случаев, 0 расхождений.
512 конструкторов, 512 копирований (включая 64 self-copy), 512 инициализаций;
по 1024 чтения группы, Truck, Kart, таймингов и сценария смещения.
Каждый сценарий смещения делает два последовательных запроса, проверяя
заполнение кэша, повторный hit и повторный miss у пустой sequence.

Сравниваются все поля выбранной группы побитово, включая padding и все семь
кэшированных векторов, возвраты функций и последовательность lookup/decompress.
Начальные данные генерируются, включают произвольные биты float, NaN,
знаковые нули, subnormal и очень малые нормальные кэшированные компоненты.
Выбор анимации покрывает ID 0–511, byte-ID групп — в том числе старший бит.
Чтение таймингов покрывает все четыре индекса; кэш — все семь видов.

Все функции задачи, `0x6E3D10`, `0x6E3B00`, CRT pow `0x822130` и конверсия
`0x821B40` исполняются из EXE без изменения инструкций. Подменены только
animation lookup `0x4D3A60` и decompression `0x4D41C0`: lookup выдаёт
синтетические association/hierarchy/sequence, decompression сохраняет уже
подготовленные кадры. Оригинал сам читает signed frame count (-1…3),
выбирает шаг 20/32 по флагу и извлекает три слова по смещению 20 от последнего
кадра. Это не копии игровых анимаций. Общий `Oracle` проверяет хэш EXE,
задаёт x87 control word `0x7F`. Пропуска и патчей инструкций нет.

Обнаружены все девять намеренных ошибок: обнуление всех семи смещений
в конструкторе, копирование кэша из source, неверные end-тайминги Init,
неверные биты Truck/Kart, неверный start-тайминг, float-сумма квадратов
в проверке кэша, беззнаковый ID группы и неверная анимация для двери.
Ошибки отменены. Полная инкрементальная Release-сборка прошла за 26,67 с,
включая проверку публичных заголовков как DLL-интерфейса. Полный CTest:
309 прошли, 0 ошибок, 8 пропущены, 23,15 с. Пропущены сравнения timecycle,
plane, stencil_shadows, stats, fx, occlusion, vehicle_fx и weapon_fx:
для них нужны дополнительные игровые данные.

После слияния 52 новых коммитов upstream (`919ec13`) сборка повторно прошла
за 64,06 с; CTest: 318 прошли, 0 ошибок, те же 8 пропущены, 23,59 с
(326 тестов). Конфликты только в CMake и индексе ADR разрешены с согласия
пользователя с сохранением обеих сторон; номер этой ADR сменён на 0178.

## Границы

Все восемь функций задачи и вычислительный helper перенесены. Контракт:
корректный индекс таблицы, timing 0–3, вид смещения 0–6; на miss существует
доступная sequence. Сжатие реальных анимаций, их загрузка, lookup по реальным
asset ID и реальная декомпрессия не проверены. Отсутствующая association
оригиналом не обрабатывается; callback должен обеспечить корректные данные.
Не проверены перекрывающиеся аргументы Init, aliasing двух выходов timings,
неверные индексы и изменения floating-point environment.

## Подключение к игре

Хост держит `CVehicleAnimGroupData::m_vehicleAnimGroups` сам
(`ASaBootstrapGameMode::VehicleAnimGroupTable`, `SaBootstrapCarJack.cpp`), как
одну статическую таблицу exe, а не копию handling каждой машины: кэш смещений
дверей живёт в ней до конца игры.

| Функция | Где вызывается хостом | Где в exe |
| --- | --- | --- |
| `ConstructVehicleAnimationGroup` | заполнение таблицы: конструкторы статической таблицы и локальной группы | 0x5BD420 |
| `InitializeVehicleAnimationGroup`, `CopyVehicleAnimationGroup` | каждая строка `^` handling.cfg: локальная группа → `Set` → копия в таблицу | `cHandlingDataMgr::LoadHandlingData` 0x5BE179, 0x5BE193 |
| `VehicleDataDoorOffset` | `CarDoorVehicleOf` (виды 0–2: `GetPositionToOpenCarDoor`, line-up), конец вытаскивания (виды 5/6 по стороне двери) | 0x64E7EE…, 0x64FD1E…, `CTaskSimpleCarSetPedSlowDraggedOut` 0x64C3FE |
| `VehicleDataGroupForAnim` | группа анимаций посадки/выхода/вытаскивания/подъёма байка | `GetGroupForAnim` 0x639FC0 (`CTaskSimpleCarDrive`, задачи посадки) |
| `VehicleDataInOutTiming` | `CVehicle::ProcessOpenDoor`: тайминги двери для CAR_open / closedoor / getout / close | 0x6D5746… |
| `VehicleDataUsesKartAnims`, `VehicleDataUsesTruckAnims` | только выбор набора в одноразовом логе | `CVehicle::ProcessDrivingAnims` 0x6DF4A0, `ProcessArmBopping` 0x642AE0 |

Callback смещения читает ассоциацию из `AnimManager` хоста (корневая
последовательность, последний кадр). Если блок анимаций ещё не загружен,
возвращается «нет кадров»: кэш остаётся пустым и следующий запрос читает снова
(в exe блоки загружены заранее; хост пишет об этом один раз). Корень без
translation даёт нулевое смещение (exe читал бы за rotation-only кадром; у семи
анимаций дверей translation есть).

`ProcessOpenDoorRatio` / `FinishedDoorAnimRatio` получили перегрузки от пары
`VehicleInOutTiming` и `CarDoorAnimTimingIndex`; формы от группы делегируют им
(проверка в `tests/vehicle_ingame_behavior.cpp`).

Не подключено:

- `CVehicle::ProcessDrivingAnims` (рулёжные анимации машины) не перенесён:
  водитель сидит в CAR_sit. Kart/Truck вызываются, но только для одноразового лога
  `Car task: CVehicle::ProcessDrivingAnims is not ported ...`. Это отдельная задача.
- `ProcessArmBopping` (рука в окне у NPC) не перенесён.
- Байк: смещение вида 0 по-прежнему берётся из `ASaVehicle::DoorOffset`
  (`BikeDoorAnimationGroup`, `UpdatePedCarTask`), не из таблицы.
- `CVehicle::ProcessOpenDoor` для CAR_rollout идёт через `RollOutDoorRatio`
  (фиксированные времена exe, тайминги группы там не читаются — как в exe).

Сценарии `car-anim-group-data` и `carjack-wait-ped-out` (`tools/scenarios.json`)
добавлены, но не запускались; реальные двери/позы в игре не проверены.
