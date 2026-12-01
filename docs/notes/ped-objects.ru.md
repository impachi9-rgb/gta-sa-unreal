# Физика пешего педа против объектов и dummy (ветка agent/ped-objects)

База — `main` `f441e6e`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`),
gta-reversed `afbc26d7` — только карта имён. Установка `gta sa glb` только читалась.

Новые файлы: `Source/SaGameCore/Private/PedPhysicsObjects.cpp`,
`tests/ped_objects_behavior.cpp`, `tools/prepare_ped_objects_oracle.py`. Изменены файлы
физики педа: `PedPhysics.h`, `PedPhysicsCollision.cpp`, `PedPhysicsControl.cpp`,
`PedPhysicsWorld.cpp`, `PedPhysicsInternal.h`. В конец `CMakeLists.txt` дописаны свои цели
и опции `SA_PED_OBJECTS_EXE` / `SA_PED_OBJECTS_CONTENT`. `CollisionWorld`/`Collision`,
`Source/SaUnreal/**`, `docs/roadmap.ru.md` не менялись.

## Dummy в exe физикой не обходятся

`CPhysical::ProcessCollisionSectorList` (0x54BA60) обходит списки через таблицу переходов
0x54CFE0 в порядке: здания сектора, `CRepeatSector` машины (+0), **объекты (+8)**, педы (+4).
`ProcessShiftSectorList` (0x546670, таблица 0x546CF0) — объекты, педы, машины, здания.
Списка `CSector::m_dummies` нет ни в одном из них: dummy становятся физикой только через
`CPopulation::ManageDummy` (0x616000) → `ConvertToRealObject` (0x614580) → `CObject(CDummyObject*)`.
Условия ManageDummy (по дизассемблеру): зона dummy — текущая или 13, dummy видим (бит 0x80
флагов), трёхмерное расстояние до `FindPlayerCentreOfWorld` < `FindDummyDistForModel`
(0x610ED0: 80 м, у двух SAM-моделей 750 м); ConvertToRealObject ещё проверяет
`TestSafeForRealObject`. `ManagePopulation` проходит 1/32 пула dummy за кадр. Обратное
превращение — `CPopulation::ManageObject` (0x615DC0, пороги 25/35/54.5/64.5/120 м по типам) —
не переносилось. Расхождение с gta-reversed: порядок списков (upstream: здания, машины,
педы, объекты в обоих функциях).

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CPhysical::ProcessCollisionSectorList | 0x54BA60 | список объектов; ветка «пропустить» (0x54CEFC), ветка одного тела для зданий, объектов с bCollidable и «неспособных сдвинуться» (0x54C94B, ApplyCollisionAlt + трение + `ObjectDamage` при интенсивности > 20 и `m_nColDamageEffect`), ветка двух тел (0x54BD19..0x54C944: четыре варианта по bHasContacted обоих тел, откладывание/возврат friction-скоростей, `SetDamagedPieceRecord` на обоих телах, STATUS_SIMPLE → PHYSICS, выход по числу мягких точек) |
| CPed::SpecialEntityPreCollisionStuff | 0x5E3C30 | все ветки для CObject: bDisableMoveForce (двери), bInfiniteMass/bDisableZ, упавший фонарь (bIsLampPost, up.z < 0.66), граната (модель 0x156) ниже педа, «неподвижен» (uproot > 0 или bDisableCollisionForce и |v| < 0.001 по осям, либо bIsStuck объекта); bSkipLineCol |
| CPhysical::ApplyCollision (два тела) | 0x548680 | пед (bDisableTurnForce) против объекта: статичный объект — порог выкорчёвывания (uproot ≥ 9999 или импульс ≤ uproot → ApplyCollision одного тела 0x5435C0), `CObject::SetIsStatic(false)` (0x5A0760), AddToMovingList; затем ветка «пед против вращающегося тела» (0x5492D7): массы ×10, GetSpeed объекта, упругость, `ApplyMoveForce` педа (z ≥ 0, ×2 при стоянии на объекте) и `ApplyForce` объекта (0x542B50) |
| CPhysical::ApplyFriction (два тела) | 0x545980 | ветка «пед против вращающегося тела» (0x545BB9): касательные скорости, масса объекта по плечу, ограничение ts·friction, `ApplyFrictionMoveForce` педа (0x5430A0) и `ApplyFrictionForce` объекта (0x543220) |
| CPhysical::GetSpeed | 0x542CE0 | скорость объекта в точке |
| CPhysical::AddCollisionRecord / SetDamagedPieceRecord | 0x543490 / 0x5428C0 | запись педа в объект (bOnSolidSurface, время; список — только при bCanBeCollidedWith), запись объекта (пед = −2) и bDamaged (0x80000) для поверхности 0x41 |
| CPed::ProcessEntityCollision | 0x5E2530 | для объекта: returnAll застрявшего педа только при bDisableCollisionForce (0x5E27CB); стояние на объекте `m_standingOnEntity` (+0x568) и смещение (+0x56C) при первом полу проверки (0x5E2A7C, сбрасывается только bOnBoat); потолок не берётся у физики без bCollidable (0x5E2B7C, 0x5E3168); голова в потолке над объектом — всегда «заблокирован» (0x5E2BC1); выравнивание стен и bHasHitWall — только для статичных (0x5E3391, 0x5E35EC); запись столкновения в объект |
| CPhysical::ProcessShiftSectorList | 0x546670 | объекты первыми; после удара о стену — только здания, объекты с bDisableCollisionForce и статичные невзорванные (0x5467A2); двери не толкают по вертикали (|n.z| > 0.1, точка всё равно считается, 0x5469C7) |
| CPhysical::CheckCollision | 0x54D920 | сброс `m_standingOnEntity` (0x54D955) |
| CPhysical::ProcessShift | 0x54DB74 | на объекте с bDisableCollisionForce без bCollidable гашение только во втором shift |
| CPed::SpecialEntityCalcCollisionSteps | 0x5E3F21 | игрок на объекте: 6.666667 и не меньше 4 шагов |
| CPed::ProcessControl | 0x5E9152, 0x5E92A5 | отложенная обработка, если объект под ногами в безопасной позиции (+ второй вызов CWorld::Process 0x568667 с bForceProcessControl); NPC на объекте не пропускает физику |
| CPed::UpdatePosition | 0x5E1CE1, 0x5E1E6A | скорость опоры (GetSpeed по смещению), поворот опоры в m_fCurrentRotation/m_fAimingRotation, ограничение изменения скорости 0.01·ts на объекте; без сползания по крутым поверхностям |
| CObject::Init / CObjectData::SetObjectData | 0x59F840 / 0x5A2D00 | `MakePedPhysicsObject`: масса/флаги из object.dat, mass ≥ 99998 → bCollidable|bDisableCollisionForce, без строки — неподвижный, SWINGDOOR/LOCKDOOR/HANGING/POOLBALL, центр масс качающихся моделей (0x59F8DC) |

Особенности x87, найденные оракулом: в одно-теловом `ApplyFriction` (0x5454C0) квадраты
крошечных скоростей (~1e-25) остаются на стеке x87 с расширенным порядком и не
обнуляются, обратная длина (~1e39) тоже; порт считает эти места в double с округлением
мантиссы до 24 бит (`Round24`), сохранённые значения — float. То же для длин в
двухтеловом трении. На зданиях это не проявлялось (старый оракул по-прежнему 18 000/18 000).

## Что не перенесено

- **Движение объектов.** Порт (и оракул) меняют состояние объекта только там, где это делает
  код педа: выкорчёвывание, скорость от удара и трения, записи столкновений. Собственные
  `CObject::ProcessControl`, `ProcessCollision`, `ProcessShift` объекта не исполняются:
  выкорчеванный ящик сохраняет полученную скорость и стоит на месте. Хосту для лёгких
  объектов (128 строк object.dat без uproot: коробки, бочки, урны `wastebin`) нужна своя
  интеграция; неподвижные (513 строк с массой ≥ 99998) и с порогом (322 строки: фонари,
  тумбы, мусорки `BinNt*`, контейнеры) до выкорчёвывания ведут себя как здания —
  перенесено полностью.
- `CPhysical::ApplySoftCollision` одного тела (0x543890) и двух тел (0x54A2C0). Нужны куски
  13..16 (машины) или застрявший пед против двери, подвешенного или бильярдного объекта.
  Порт в этих местах ничего не применяет и увеличивает `unportedSoftCollisions`; тест
  останавливает сцену и считает её отдельно (в фикстуре — 1 сцена из 120: застрявший пед в
  двери `Gen_doorINT01`).
- Ветки ApplyCollision/ApplyFriction «пед против тела с bDisableTurnForce» (педы) и
  `UnsetIsInSafePosition` объекта (0x548320) — `unportedResponses`; с объектами не возникают.
- `CObject::ObjectDamage` (0x5A0D90), `CGlass::WindowRespondsToCollision` (0x71BC40),
  `CStats::IncrementStat` и havoc — только события: `objectDamage`, `windowCollisions`,
  `propertyDamage`. Дверная логика (поворот дверей, `m_fDoorStartAngle` считается через
  double atan2, не сверен), звук, ссылки CReferences.
- Флаги модели, которые знает только хост: `glass` (CGlass::IsObjectGlass), `swaysInWind`
  (флаги атомика & 0x7800 ∈ {0x800, 0x1000}) и `lampPost` (модели фонарей/светофоров по
  ModelIndices или swaysInWind). Оракул задаёт их ложными (модель-инфо без атомика), так
  что эти три входа не сверены. DoesNotCollideWithFlyers (0x532D40) достигается только с
  bDontCollideWithFlyers педа — у пешего педа его нет.
- Разбор object.dat (CObjectData::Initialise 0x5B5360) сделан в Python оракула (запятые →
  пробелы, ≥ 13 полей, строка, равная умолчанию, берёт запись умолчания); C++-загрузчика
  нет — хост заполняет `PedObjectInfo` сам. Значения порта сверены с SetObjectData exe на
  этих данных.
- Центр масс HANGING (0x5A2CB0 через заглушку Hoodlum) взят из gta-reversed, не сверен.

## Проверено

- `ped_objects_behavior` без данных: неподвижный объект останавливает педа, объект с
  порогом остаётся статичным, лёгкий ящик выкорчёвывается и получает скорость, пед стоит
  на объекте (`standingOnEntity`, смещение, ограничение 0.01·ts).
- Оракул `tools/prepare_ped_objects_oracle.py`: мир из IPL (`maps/gta.dat`, `default.dat`,
  потоковые IPL, без LOD), модели из object.dat — CObject (как после ManageDummy), прочие —
  CBuilding, всё в радиусе 20 м от целевого объекта (≤ 160 сущностей); состояние объектов —
  оригинальный `SetObjectData`; кадры — оригинальные CPed::ProcessControl, ProcessCollision,
  ProcessShift в порядке CWorld::Process (с повтором для отложенных). Заглушки сверх оракула
  педа: ObjectDamage (записывается и сравнивается), AddToMovingList (записывается),
  IncrementStat, rand, WindowRespondsToCollision. Сцены: у объектов Grove Street, лёгкие,
  двери, с порогом, неподвижные; на крышке объекта, падение с 12–20 м, под объектом с
  линией над головой, «оседающие» объекты с малой скоростью (статичные и нет), бег 0.4.
- Последний прогон: 120 сцен, 17 867 кадров побитово (ped целиком + все изменённые объекты
  + вызовы ObjectDamage), 1 059 кадров стоя на объекте, 1 626 в контакте с объектом,
  6 873 с изменёнными объектами, 9 выкорчеванных объектов, 51 вызов ObjectDamage,
  1 303 объекта совпали с SetObjectData; 1 сцена остановлена на ApplySoftCollision.
- Мутации (12 правок, исходники восстановлены): поймано 9 — returnAll только при
  bDisableCollisionForce, ограничение 0.01·ts на объекте, множитель массы 10, предел трения
  двух тел, потолок у физики без bCollidable, минимум 4 шага на объекте, выравнивание стен
  только у статичных, упругость 0.5, условие shift после удара о стену. Не пойманы: порядок
  «объекты, затем здания» в ProcessShiftSectorList (нужна глубина и у объекта, и у здания в
  одном секторе), порог неподвижности 0.001 → 0.01 и порог выкорчёвывания ×1.5 (импульсы
  педа в фикстуре далеко от uproot-лимитов 50–240).
- CTest с SA_PED_PHYSICS_*, SA_COLLISION_*, SA_LINES_*, SA_PED_OBJECTS_* до слияния main —
  39/39; после слияния main (прыжок, одежда) с SA_JUMP_* — 42/42.
  Оракул педа на зданиях (`ped_physics_executable_comparison`) по-прежнему 18 000/18 000.
- Переход `PedPhysicsWorld::ProcessFrame` на хук интеллекта из main: отложенный педа
  второй раз вызывает `ProcessControl` с тем же хуком (в exe первый вызов возвращается до
  CPedIntelligence::Process, так что задачи исполняются один раз).

Не проверено: UE-хост (не трогал), движение объектов, Linux, реальное железо.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_PED_OBJECTS_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_PED_OBJECTS_CONTENT=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure
```

Отладка: `python tools/prepare_ped_objects_oracle.py <exe> <content> out.txt --trace S:F`
и `SA_PED_OBJECTS_TRACE=S:F ped_objects_behavior <fixture> <content>`.

## Интерфейс для хоста

Сейчас `SaBootstrapGameMode::BuildCollision` добавляет каждое размещение зданием. Нужно:

1. Таблица object.dat: имя модели → `PedObjectInfo` (масса, turn mass, air resistance,
   elasticity, buoyancy = 100/percent·mass/125, uproot, col damage multiplier, effect,
   special response, camera avoid, causes explosion). Строки с массой 99999, множителем 1,
   эффектом 0 и special 0/4 берут запись умолчания (99999, 99999, 0.99, 0.1, 1599.9841,
   uproot 0). Модели без строки — здания.
2. Размещения моделей со строкой — dummy (`CollisionWorld::AddDummy`, для запросов линий).
   Когда игрок ближе 80 м (750 для SAM), в той же зоне и dummy видим — убрать dummy из
   запросов и добавить объект: `std::int32_t e = world.AddObject({model, matrix,
   model.hasCollisionVolumes}, camera)`, затем
   `physics.SetObject(e, sa::MakePedPhysicsObject(modelId, &info, colModel, swaysInWind, lampPost))`;
   при `usesCollision = false` снять `kUsesCollision` в `entityFlags`. Для дверей
   (special 6/7) CObject::Init обнуляет сферы колмодели (0x59F930) — хост должен сделать
   то же у копии модели. Объект без `SetObject` считается неподвижным (как без строки).
   `CollisionWorld` не умеет удалять сущности — пока хост может строить объекты сразу для
   всей окрестности или пересобирать мир; порядок добавления = порядок голов списков.
3. Каждый кадр: `physics.ProcessFrame(ped, input)`; после — `ped.standingOnEntity`,
   `ped.currentRotation` (уже с поворотом опоры — вернуть в PlayerControl),
   `physics.objectDamage` / `windowCollisions` (применить и очистить), `propertyDamage`,
   `physics.Object(e)` (флаг `kIsStatic` снят и `inMovingList` = выкорчеван; скорость
   `moveSpeed`/`turnSpeed` — для собственной интеграции объекта хостом).

## Dummy ⇄ объект: CPopulation (ветка agent/p4-leftovers, `DummyObjects`)

Теперь размещения object.dat — `CDummyObject` (`CollisionWorld::AddDummy`, без столкновений), и
`sa::DummyObjects` делает из них `CObject` и обратно так, как exe:

| Функция exe | Адрес | Что в порту |
| --- | --- | --- |
| `CPopulation::ManagePopulation`: каждый кадр 1/32 слотов `CObjectPool` (350) и `CDummyPool` (2500) по `frameCounter % 32` | 0x616190 | `ManagePopulation` |
| `ManageAllPopulation` (все объекты, затем все dummy) | 0x6160A0 | `ManageAll` (хост — при появлении игрока) |
| `ManageDummy`: зона текущая или 13, dummy видим, `|центр − dummy|² < d²` | 0x616000 | `ManageDummy` |
| `FindDummyDistForModel`: 750 для MI_SAMSITE/MI_SAMSITE2, иначе 80 | 0x610ED0 | `FindDummyDistForModel` |
| `ManageObject` для OBJECT_GAME: расстояние объекта > 80 (750) **и** расстояние его dummy > `FindDummyDistForModel` | 0x615F4D..0x615FE6 | `ManageObject` |
| `ConvertToRealObject` + `CDummyObject::CreateObject`: свежий статичный `CObject` в матрице dummy, dummy убран из мира, `CWorld::Add` объекта (`CPhysical::Add`, прямоугольник сферы) | 0x614580, 0x59EAC0 | `ConvertToRealObject` → `CollisionWorld::ConvertEntity(Object)` |
| `TestSafeForRealObject`: пересечение колмоделей с машинами повторных секторов | 0x6123A0 | машин нет — всегда «можно» (хук для P5) |
| `ConvertToDummyObject` + `TestRoomForDummyObject` (`FindObjectsKindaColliding` по машинам и педам: `|центр − центр педа| < r + 1`) | 0x614670, 0x612320 | `ConvertToDummyObject` |
| `CDummyObject::UpdateFromObject`: dummy забирает RW-объект, но `UpdateRwMatrix` пишет его **собственную** матрицу — сдвинутый объект возвращается на место | 0x59EB70 | матрица сущности = матрица размещения |
| `CWorld::Remove` объекта убирает его и из списка движущихся | 0x563280 | `PedPhysicsWorld::RemoveFromMovingList` |

Одна сущность `CollisionWorld` на размещение: её вид переключается (`ConvertEntity`), а индекс
(и связь с отрисовкой) остаётся. Хост рисует заново сущности из `DummyObjects::converted`.

Не перенесено: временные объекты (`OBJECT_TEMPORARY`, ветка 0x615E18), стекло (объект невидим),
MI_BUOY и прикреплённые (сразу в списке движущихся), `IsInCurrentArea` по CGame::currArea кроме 0,
`CanBeDeleted` для миссионных объектов (все объекты уровня — OBJECT_GAME), модели SAM (флаг не
выставляется хостом: ModelIndices не перенесены), порядок `CPopulation::Update` внутри
`CGame::Process` (хост зовёт перед физикой кадра).

Машины: списки машин `CRepeatSector`, ветка `SpecialEntityPreCollisionStuff` 0x5E3C38 и
`ProcessEntityCollision` педа против машин перенесены на ветке agent/ped-vehicles
(docs/notes/ped-vehicles.ru.md). `TestSafeForRealObject` и `TestRoomForDummyObject` машин пока не видят.

Проверка: `dummy_objects_behavior` — dummy ждёт свой срез пула, в 80 м становится объектом
(данные object.dat, сущность в списках объектов, хосту сообщено), пед упирается в объект;
далеко — снова dummy на месте размещения, но не пока пед внутри его сферы; ровно 80 м — dummy;
чужая зона — dummy. Сверено с дизассемблером (адреса выше), без Unicorn-оракула.
