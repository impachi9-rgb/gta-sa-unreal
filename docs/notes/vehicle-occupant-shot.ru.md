# Выстрел в педа в машине и его смерть на сиденье (ошибка 62)

Ветка `claude/bodies-headshot-d8e1da`. Источник истины — gta_sa.exe 1.0 US (Ghidra `sa-exe`, листинги
`tools/exe_disasm.py`); gta-reversed — только карта имён.

Файлы: `Source/SaGameCore/Public/VehicleOccupantShot.h`, `Private/VehicleOccupantShot.cpp`, ветка
`TEMPACT_HANDBRAKESTRAIGHT` в `CarAI.cpp`; хост `Source/SaUnreal/Private/SaBootstrapBodies.cpp`, вставки в
`SaBootstrapWeapons.cpp` (выстрел), `SaBootstrapTrafficOccupants.cpp` (шаг смерти, id педов),
`SaBootstrapShotDamage.cpp` (`-SaPedAimAtDriver`); оракул `tools/prepare_bodies_oracle.py`,
`tests/bodies_comparison.cpp`, `tests/bodies_behavior.cpp`, `tests/mutations/vehicle_occupant_shot.json`,
`cmake/Bodies.cmake`.

## Почему водитель не умирал

Пед в машине в exe не лежит в списках секторов, и `CWorld::ProcessLineOfSight` его не находит. Попадание
в него выбирает отдельная функция, а в порте её не было: выстрел попадал только в кузов. Кроме того, педы
трафика в порте — только картинка (`FAmbientPed` без `Physics`): у них нет здоровья, и урон некому было
считать.

## Как это устроено в exe

- `CWeapon::CheckForShootingVehicleOccupant` (0x73F480, тело за переходником SecuROM 0x4019CE) вызывается из
  `FireInstantHit` только в ветке свободного прицела игрока (0x7407B4, режимы камеры 0x35/0x37/0x41), когда
  линия чего-то коснулась и дальность не обрезала выстрел; ещё из `CBulletInfo::Update` и
  `FireM16_1stPerson` (не перенесены). Если попавшая сущность — машина: копия `CColPoint`, глубина 1.0,
  `CColLine(origin, target)` — вся линия выстрела, не до точки попадания в кузов. Для `m_pDriver` (+0x460) и
  восьми `m_apPassengers` (+0x464), у кого `bCanBeShotInVehicle` (+0x470 бит 26): позиция кости
  `m_apBones[PED_NODE_HEAD]` (+0x490), z + 0.1; `CColSphere::Set(0.2, центр, материал 0, кусок 9
  PED_PIECE_HEAD, освещённость 0xFF)`; `CCollision::ProcessLineSphere` с общей глубиной — побеждает
  ближайшая голова вдоль линии. Попадание: сущность := пед, точка — от сферы. Иначе точка возвращается
  из копии. Для автомобиля (`+0x590 == 0`) после этого проверяется лобовое стекло (0x73F6E3..0x73F8C2) —
  не перенесено, пишется в лог один раз.
- Урон: `DoBulletImpact` → `GenerateDamageEvent` с `bInVehicle`; `ComputeWillForceDeath` (уже в порте)
  убивает попаданием в кусок 9 из оружия 22..34, если жертва в машине и не игрок.
- Ответ на смерть педа в машине — `CTaskComplexDieInCar`:
  - `CreateFirstSubTask` (0x6375F0): `PEDSTATE_DIE`; копия события урона остальным седокам (не
    перенесено — у них нет интеллекта); `bForceDieInCar` (+0x478 бит 7), взрыв (оружие 0x33), самолёт или
    вертолёт (+0x594 = 4, 3) → `TASK_SIMPLE_DIE_IN_CAR`; `CanPedStepOutCar(false)` → `TASK_COMPLEX_LEAVE_CAR_AND_DIE`;
    водитель машины с видом «автомобиль» → `PreparePedVehicleForPedDeath` и `TASK_SIMPLE_CAR_DRIVE` на 2 с;
    остальные → смерть на сиденье.
  - `PreparePedVehicleForPedDeath` (0x62FD00, stdcall): машина на рельсах (`STATUS_SIMPLE`) — на настоящую
    физику (`CCarCtrl::SwitchVehicleToRealPhysics`); круиз 0, `MISSION_NONE`, `TEMPACT_HANDBRAKESTRAIGHT` до
    «сейчас + 2000».
  - `ControlSubTask` (0x6377B0): когда 2 с вождения прошли (беззнаковое `time + offset <= now`),
    `m_nCreatedBy == PED_MISSION` (+0x484 == 2) или `CanPedStepOutCar(false)` → выйти и умереть, иначе
    умереть на сиденье.
  - `CreateNextSubTask` (0x637850): после смерти на сиденье — `TASK_FINISHED`; после выхода — снова смерть
    на сиденье, если пед ещё в машине (`m_pVehicle` и `bInVehicle`), иначе конец.
  - `CTaskSimpleDieInCar` (0x62FC20 через `CreateSubTask` 0x62FD50): `CTaskSimpleDie` с `CAR_DEAD_LHS` (0xBB)
    у водителя, `CAR_DEAD_RHS` (0xBC) у остальных, смешивание 4.0.
- `CVehicle::CanPedStepOutCar` (0x6D1F30): ровно стоящая (up.z > 0.1 или NaN) или перевёрнутая (< −0.1)
  лодка (+0x590 == 5) — всегда; иначе (без `ignoreSpeedUpright`) скорость по земле не больше 0.01,
  вертикальная не больше 0.05, затем квадрат скорости вращения не больше 0.0004. На боку — сначала
  вертикальная и земная скорость, потом вращение.
- `CCarCtrl::SteerAICarWithPhysics` (0x437C20), `TEMPACT_HANDBRAKESTRAIGHT` (6): руль 0, газ 0, тормоз 0,
  ручник; конец действия, когда время больше `m_nTempActionTime`. Потом `MISSION_NONE`
  (`SteerAICarWithPhysics_OnlyMission` 0x43743F): тормоз 0.5 и ручник (уже было в порте).

Итог в игре: водитель движущейся машины убит в голову — машина 2 с катится на ручнике, затем тормозит;
водитель умирает на сиденье (машина ещё едет) или выпадает (машина остановилась). Водитель стоящей машины
выпадает сразу.

## Что перенесено

| Функция | Адрес | Где |
| --- | --- | --- |
| CWeapon::CheckForShootingVehicleOccupant (без лобового стекла) | 0x73F480 | `CheckForShootingVehicleOccupant` |
| CVehicle::CanPedStepOutCar | 0x6D1F30 | `CanPedStepOutCar` |
| CTaskComplexDieInCar::PreparePedVehicleForPedDeath | 0x62FD00 | `PreparePedVehicleForPedDeath` |
| CTaskComplexDieInCar::CreateFirstSubTask / ControlSubTask / CreateNextSubTask | 0x6375F0, 0x6377B0, 0x637850 | `DieInCarFirstSubTask`, `DieInCarControlSubTask`, `DieInCarNextSubTask` |
| CCarCtrl::SteerAICarWithPhysics, TEMPACT 6 | 0x437C20 | `CarAI::SteerAICarWithPhysics` |

## Хост

- `ShotHitsVehicleOccupant` (после `FireInstantHit`, если ядро отметило `occupantCheck` и попала машина
  трафика): головы водителя и пассажиров — кость 5 (`BONE_HEAD`) клампа педа на матрице места
  (`PedPositionInCar` от матрицы машины шага). Попадание превращает цель выстрела в педа с id
  `TrafficOccupantId(машина, место)` и заводит ему `FInCarOccupant` (здоровье 100, тип педа из экипажа).
- `ShootVehicleOccupant`: `GenerateDamageEvent` с `victimInVehicle` и `PedDamageWorld::inVehicle`.
  Смертельное событие запускает `CTaskComplexDieInCar` (ответ `CEventHandler` на урон мёртвого педа в
  машине); ответ раненого педа в машине не перенесён (лог один раз).
- `StepInCarDeath` (шаг экипажа трафика): первая подзадача, затем `ControlSubTask` каждый шаг;
  машина, сошедшая с рельсов, переводится на физику, как при угоне. Анимация смерти — в кламп педа;
  когда она доиграла, пед мёртв (`PEDSTATE_DEAD`) и задача кончается.
- `-SaPedAimAtDriver` (только для проверок, в exe нет): прицел на голову ближайшего живого водителя
  трафика, как `-SaPedAimAtPed`.

## Не перенесено

- `CTaskComplexLeaveCarAndDie` (выпасть из машины мёртвым): в логе один раз; подзадача кончается сразу,
  пед остаётся в машине, и `CreateNextSubTask` exe сам даёт смерть на сиденье. Тело водителя стоящей машины
  поэтому остаётся сидеть, а не выпадает.
- Лобовое стекло в `CheckForShootingVehicleOccupant`, вызовы из `CBulletInfo::Update` и
  `FireM16_1stPerson`, прицел с захватом цели.
- Копии события урона остальным седокам и их ответ (бегство и т. п.), ответ раненого педа в машине.
- Пассажиры машины игрока и машин скриптов (они не педы порта); педы, выпавшие при угоне, — уже педы на
  ногах, их стреляет обычный путь.
- Кровь и пятно под мёртвым в машине, звук смерти.

## Проверено

- `bodies_executable_comparison` (`-DSA_BODIES_EXE=<gta_sa.exe>`): `tools/prepare_bodies_oracle.py`
  исполняет в Unicorn настоящие `CheckForShootingVehicleOccupant` (с копией `CColPoint`, `CColLine`,
  `CColSphere::Set`, `ProcessLineSphere`; кости — заглушки), `CanPedStepOutCar`,
  `PreparePedVehicleForPedDeath`, `CreateFirstSubTask` (с настоящим `CanPedStepOutCar` через vtable
  `CAutomobile` и настоящим `PreparePedVehicleForPedDeath`), `ControlSubTask`, `CreateNextSubTask`.
  Вместе со следами (`blood.ru.md`) **10000 случаев, 0 расхождений**. Поломки
  (`tests/mutations/vehicle_occupant_shot.json`): **21 из 21** замечены. Ветка `TEMPACT 6` в ИИ машины — по
  листингу и `bodies_behavior`.
- `bodies_behavior`: ближняя голова побеждает, промах не трогает точку, водитель 2 с едет на ручнике,
  потом умирает на сиденье, пассажир умирает сразу, водитель стоящей машины выходит.
- Unreal-таргет собирается.
- Офскрин на упаковке main с exe этой ветки: `shoot-driver` — тестовая машина трафика на рельсах едет
  2.5 м/с мимо игрока; `-SaPedAimAtDriver` целится в голову водителя; первый же выстрел из пистолета:
  «the driver hit in the head (piece 9)», «health 100.0 -> 0.0, killed», `CTaskComplexDieInCar` с
  `TASK_SIMPLE_CAR_DRIVE` и ручником на 2 с; машина за это время встала, `CanPedStepOutCar` дал «выйти»,
  этого нет — смерть на сиденье, «dead in the seat». `bloody-footprints` — см. `blood.ru.md`.
- Не проверено: на экране (поза мёртвого водителя, катящаяся машина), пассажиры, машина, которая
  ещё едет через 2 с.
