# Пеший пед против машин (ветка agent/ped-vehicles)

База — `main` `69d2f76`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), дизассемблер
(`tools/exe_disasm.py`); gta-reversed `afbc26d7` — только карта имён (SpecialEntityPreCollisionStuff и
ProcessEntityCollision в нём не реверснуты). Установка `gta sa glb` только читалась.

Новые файлы: `Source/SaGameCore/Public/PedVehicles.h`, `Private/PedVehicles.cpp`,
`tests/ped_vehicles_behavior.cpp`, `tools/prepare_ped_vehicles_oracle.py`. Изменены: `CollisionWorld`
(списки машин), физика педа (`PedPhysics*.cpp`, `PedFallDamage.cpp`, `PedJumpSimple.cpp`,
`PedDeath.cpp`), общие двухтеловые ответы (`ObjectPhysics*.cpp`, тело `Body` знает машину), хост
(`SaBootstrapVehicle.cpp`, `SaBootstrapGameMode.*`, `SaVehicle.h`, `SaBootstrapWeapons.cpp`),
`CMakeLists.txt` (цели и опции `SA_PED_VEHICLES_EXE` / `SA_PED_VEHICLES_CONTENT`).

## Машины в мире столкновений

`CollisionWorld::AddVehicle` — `CPhysical::Add` (0x544A30) машины: списки машин `CRepeatSector` (+0,
16 × 16, индексы & 15) по прямоугольнику `CPhysical::GetBoundRect` (0x5449B0, сфера модели);
`RemoveAndAddVehicle` — `CPhysical::RemoveAndAdd` (0x542560); `RemoveEntity` — `CWorld::Remove`;
`ReplaceVehicle` — занять освободившийся слот новой машиной (трафик приходит и уходит, мир не растёт).
Модель — `CColModel` модели машины с линиями подвески (как оставляет `SetupSuspensionLines`; линии B в
`ProcessColModels` не участвуют), одна на модель.

Состояние машины для педа — `PedPhysicsVehicle` (`PedPhysicsWorld::SetVehicle` / `Vehicle`): флаги
CEntity/CPhysical, статус, `m_nVehicleType` (+0x590) / `m_nVehicleSubType` (+0x594), модель, скорости,
масса, turn mass, упругость, центр масс, `m_fContactSurfaceBrightness`, `m_pEntityIgnoredCollision`,
записи столкновения. `SyncPedPhysicsVehicle` / `ApplyPedPhysicsVehicle` (`PedVehicles.h`) копируют их
из `VehiclePhysicsState` перед кадром педа и обратно после (скорости, bIsStatic, физ. флаги — в том
числе bOnSolidSurface, статус, записи столкновения и повреждения).

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CPhysical::ProcessCollisionSectorList | 0x54BA60 | список машин между зданиями и объектами (таблица 0x54CFE0); машина без bCollidable и не «неспособная сдвинуться» — ветка двух тел; после неё `STATUS_SIMPLE` → `STATUS_PHYSICS` и `CCarCtrl::SwitchVehicleToRealPhysics` (0x54C900, 0x54C91B — событие `vehiclesToRealPhysics`); вне досягаемости машина перестаёт игнорировать педа (0x54CF6A) |
| CPhysical::ProcessShiftSectorList | 0x546670 | список машин (порядок 0x546CF0: объекты, педы, машины, здания); после удара о стену машины пропускаются (0x5467A2) |
| CPed::SpecialEntityPreCollisionStuff | 0x5E3C30 | 0x5E3C38: машина, из которой пед выпрыгивает (`bKnockedOffBike`, бит 31 слова +0x470, и `m_pVehicle` +0x58C — она) — столкновение выключено; `m_pEntityIgnoredCollision` машины (0x5E3C71); общие ветки флагов (bDisableMoveForce, bInfiniteMass/bDisableZ); 0x5E3DE1: RC-модели 0x1B9/0x234/0x252 проходятся насквозь (с bSkipLineCol), застрявшая машина — «неспособна сдвинуться» (ответ одного тела) |
| CPed::ProcessEntityCollision | 0x5E2530 | лодка держит стоящего педа до 3 м над полом (0x5E269F, 0x5E28B7); стояние на машине: `m_standingOnEntity`, смещение, `bOnBoat` для лодки (0x5E2AE9), яркость поверхности машины (0x5E2B22); «голова в потолке» над машиной — заблокирован, но без бокового толчка (0x5E2CA3); потолок не берётся у машины без bCollidable (0x5E2B7C); returnAll застрявшего — только при bDisableCollisionForce машины (0x5E27CB); выравнивание стен — только статичные (0x5E3391); запись столкновения в машину (0x5E35E3); у поезда с bDisableCollisionForce нормали вниз выравниваются (0x5E330B, поездов нет) |
| Урон приземления (там же) | 0x5E2D06..0x5E3094 | скорость относительно машины (0x5E2D78); на свою машину (`m_pVehicle`) — без урона (0x5E2DF8, 0x5E2FE4) |
| CPed::ProcessControl | 0x5E8E89 | `bKnockedOffBike` снимается у стоящего (или тонущего) неподвижного (|v|² < 0.01) педа без опоры, потолка и застрявшей головы, когда его сферы не касаются `m_pVehicle` (`CCollision::ProcessColModels` в 0xC092A8), без машины — сразу |
| CPed::UpdatePosition | 0x5E1CE1 | скорость машины под ногами (`CPhysical::GetSpeed` по смещению), её поворот, ограничение 0.01·ts |
| CPhysical::ApplyCollision (два тела) | 0x548680 | множители масс: игрок против брошенной/разбитой машины (статус 4/5) или после удара о стену — `1 / (1 + max(0, m − 2000) · 0.0002)` (0x548705..0x548765), иначе 10 (0x548771), стоя на машине — 10 (0x54878C); статичная машина: с bDisableCollisionForce — ответ одного тела (0x548961), иначе `CEntity::SetIsStatic(false)` (виртуальная +0x10 = 0x403E20, 0x54897F) и `AddToMovingList` (0x548A91); дальше ветка «пед против вращающегося тела» (0x5492D7) с машиной |
| CPhysical::ApplySoftCollision (два тела) | 0x54A2C0 | тот же множитель игрока (0x54A33A, внутри «у тела нет bDisableMoveForce/bInfiniteMass»); остальное — уже перенесённый общий код |
| CPhysical::ApplyFriction (два тела) | 0x545980 | пед против машины — сразу false (0x545BC1): пед не трётся о машину |
| CPhysical::AddCollisionRecord / SetDamagedPieceRecord | 0x543490 / 0x5428C0 | запись педа (−2) в машину, импульс, кусок, точка |

Особенности, найденные дизассемблером: `CPed::KillPedWithCar` (0x5F0360) из прохода педа вызывается
только против поезда (0x54C5EA, с удвоенной интенсивностью педа); сбить педа машиной — проход самой
машины (0x54C586: this — машина, entity — пед). Куски 13..16 (мягкое столкновение) у моделей машин
не встречаются (ни одна из `content/vehicles` их не содержит), так что против машины мягкий ответ
бывает только у тела с bDisableMoveForce/bInfiniteMass/bDisableZ.

## Что не перенесено

- **Сторона машины.** `CAutomobile::ProcessEntityCollision` против педа и проход машины по спискам
  педов (машина толкает педа из своего прохода, `KillPedWithCar` — сбить, уронить, урон, события
  `CEventPedCollisionWithVehicle` / `CEventVehicleDamageCollision`), `CAutomobile::VehicleDamage` от
  педа, звук столкновения. Сейчас движущаяся машина толкает педа только через проход педа (обмен
  импульсом в 0x5492D7), машина же педа не «видит». Это второй шаг — сделан в ветке
  `agent/car-hits-ped` (`car-hits-ped.ru.md`): проход автомобиля по педу, `KillPedWithCar`, сканер
  событий столкновений, падение и смерть.
- Машины в запросах `CWorld` (линии, сферы, вертикаль: камера, оружие, поиск земли) — списки машин
  этими запросами не обходятся (ветки педа, байкера и шин `ProcessLineOfSightSectorList` не перенесены).
- `CPhysical::UnsetIsInSafePosition` машины (её `ApplySpeed`) — хост держит машины вне безопасной
  позиции на время кадра педа (см. «Хост»), путь считается в `unportedResponses`.
- `CVehicle::AddMovingCollisionSpeed` (vtable +0xC4, 0x54933E: машины с движущимися частями,
  bAddMovingCollisionSpeed) — `unportedResponses`.
- Не-игрок на лодке (`CPed::UpdatePosition` 0x5E1BED: скорость с центростремительным членом) —
  `unportedResponses`, идёт путь `GetSpeed`.
- Поезда (`KillPedWithCar`, выравнивание нормалей) — классов нет.
- Особые колмодели (`m_vehicleSpecialColIndex`, `CEntity::GetColModel` 0x535300) — берётся модель
  модели; `m_pEntityIgnoredCollision` самого педа (+0x128) не хранится (всегда пусто).
- `CPopulation::TestSafeForRealObject` / `TestRoomForDummyObject` машин всё ещё не видят.
- Амбиентные педы хоста не имеют физики (позиции из `PedWander`), поэтому с машинами не сталкиваются;
  ядро для них готово (любой `PedPhysicsState`).
- `CPed::m_pVehicle` хост задачами посадки/высадки не ставит (−1): урон при приземлении на свою
  машину и выпрыгивание не задействованы.

## Хост

`ASaBootstrapGameMode::SyncPedVehicles` перед `ProcessWorldFrame` педа: каждая живая машина (игрока,
трафика, скриптов) получает сущность (`ASaVehicle::PedWorldEntity`, слоты удалённых машин
переиспользуются), матрицу её последнего шага, `RemoveAndAddVehicle` и `SyncPedPhysicsVehicle`.
`ApplyPedVehicles` после кадра педа возвращает изменения в `VehiclePhysicsState` (машина затем
делает свой шаг уже с ними) и пишет в лог первое касание каждой машины.

Явные отклонения хоста:
- Порядок. В exe все сущности списка движения делают `ProcessControl`, потом проходы столкновений по
  всему списку. Здесь пед считается раньше машин: машина стоит там, где её оставил прошлый шаг, и не
  в безопасной позиции (поэтому `UnsetIsInSafePosition` машины не нужен).
- Статус. Хост держит каждую машину в `STATUS_PLAYER` (vehicle-ingame.ru.md). Зеркалу для педа
  передаётся статус, который был бы в exe: ведомая игроком — 0, машина игрока без водителя —
  `STATUS_ABANDONED` (`CVehicle::RemoveDriver` 0x6D1950 пишет 4 в 0x6D195A), скриптовая
  припаркованная — 4, трафик — `STATUS_PHYSICS` (3). Обратно статус не пишется.
- `bUsesCollision` машины в `CollisionWorld` всегда включён.

## Проверено

- `ped_vehicles_behavior` без данных: припаркованную машину пед не проходит, одно касание почти не
  сдвигает её (масса 1500, множитель 1 для брошенной), движущаяся машина толкает стоящего педа,
  `STATUS_SIMPLE` → `STATUS_PHYSICS` с одним `SwitchVehicleToRealPhysics`, пед стоит на крыше (1 м над
  ней, яркость поверхности машины), выпрыгивающий пед проходит свою машину и теряет флаг, выйдя из неё.
- Оракул `tools/prepare_ped_vehicles_oracle.py`: здания карты вокруг узла автодорог, настоящий
  `CAutomobile` из `content/vehicles` (greenwoo, admiral, sultan, patriot, mule 3500 кг, benson 3500 кг;
  handling из оригинального `LoadHandlingData`, линии из оригинального `SetupSuspensionLines`) в списке
  машин сектора; оригинальные `CPed::ProcessControl`, `ProcessCollision`, `ProcessShift` педа. Машина
  своим `ProcessControl` не считается: между кадрами её двигает харнесс (`позиция += ts · скорость` во
  float) — одинаково в оракуле и в тесте. Сцены: пед идёт/бежит в стоящую машину, падает на крышу с
  1–3 м, стоит или идёт перед едущей машиной (0.03–0.25 за шаг, статус 3 или 2), статичная, застрявшая
  машина, RC-модель, выпрыгивание; статусы 0/4/5; игрок и NPC.
- Последний прогон: 80 сцен, 12 000 кадров побитово (пед целиком + состояние машины + вызовы
  `SwitchVehicleToRealPhysics`), 7 952 касания машины, 1 408 кадров стоя на машине, 7 281 кадр с
  движущейся машиной, 8 вызовов `SwitchVehicleToRealPhysics`; `KillPedWithCar` не вызывался.
- Мутации (17 правок, исходники восстановлены): поймано 15 — член 0.0002, порог 2000, статус 5 в
  условии игрока, множитель 10, трение против машины, RC-модель, застрявшая и статичная машина,
  яркость, отключение и снятие флага выпрыгивания, сдвиг после стены, стояние на машине,
  SIMPLE → PHYSICS, порядок списков. Не пойманы (оракул туда не доходит): множитель игрока в мягком
  столкновении (кусков 13..16 у машин нет) и толчок «головы в потолке» на полу машины.
- CTest со всеми опциями `SA_*` из `build/headless` main и `SA_PED_VEHICLES_*`: 107/107. Старые оракулы на
  изменённом общем коде не сдвинулись: `ped_objects_executable_comparison` (80 сцен, 12 000 кадров),
  `objects_move_executable_comparison`, `ped_physics_executable_comparison`, `vehicle_physics_executable_comparison`.

- UE: игровая цель `SaUnreal Win64 Development` собирается. Offscreen (`-RenderOffscreen`, копия
  `build/package-play` с новым exe, `-SaNoScripts -SaNoPopulation -SaPed "-SaPedAt=2490,-1675,0,13"
  -SaVehicle=greenwoo "-SaVehicleAt=2490,-1667,90,14.6" -SaPedAutoWalk`, 14 с): CJ бежит на север в
  борт Greenwood, первое касание на y = −1668.50, через 14 с он на −1668.33 (борт −1667.95 минус радиус
  0.35), машина почти не сдвинута; снимок `PedBlockedByCar_burst_00.png` — CJ упирается в дверь. С
  трафиком (40 с, `-SaPedAt=2420,-1668,90,13`): машина трафика (зеркало `STATUS_PHYSICS`, 0.11 за шаг)
  столкнулась с CJ; 35 машин создано, 25 удалено, слоты сущностей переиспользуются, ошибок нет.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_PED_VEHICLES_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_PED_VEHICLES_CONTENT=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release -R ped_vehicles --output-on-failure
```

Отладка: `python tools/prepare_ped_vehicles_oracle.py <exe> <content> out.txt --trace S:F` печатает
стадии кадра F сцены S.
