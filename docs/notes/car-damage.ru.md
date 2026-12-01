# Повреждения автомобиля (ветка agent/car-damage)

База — `main` `8593b29`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), дизассемблер
(`tools/exe_disasm.py`); gta-reversed `afbc26d7` — только карта имён. Установка `gta sa glb` только
читалась. Продолжение `vehicle-physics.ru.md` (пункт «урон») и `car-hits-ped.ru.md` (слетающий капот).

Новые файлы: `Source/SaGameCore/Public/CarDamage.h`, `Private/CarDamage.cpp`,
`Source/SaUnreal/Private/SaVehicleDamage.cpp`, `tests/car_damage_behavior.cpp`,
`tools/prepare_car_damage_oracle.py`. Вставки в общие файлы: `VehiclePhysics.h` (два колбэка
`vehicleDamage`, `carOnFire`), `VehiclePhysicsControl.cpp` (два вызова), `SaVehicle.h/.cpp` (поле
`Damage`, вызовы в `Spawn`, `Step`, `BuildMeshes`, `SnapshotVisual`, `DrawVisual`, `SetLights`),
`SaVehicleContent.h/.cpp` (повреждённые меши и рамы панелей), `SaBootstrapCarHitsPed.cpp` (капот),
`CMakeLists.txt` (цель и опция `SA_CAR_DAMAGE_EXE`).

## Как это устроено в exe

- `CAutomobile::ProcessControl` (0x6B1880) каждый кадр зовёт `VehicleDamage(0, 0, null, null, null,
  WEAPON_RAMMEDBYCAR)` (0x6B1F3D) — до `CPhysical::ProcessControl`, который сбрасывает запись
  столкновения. Нулевая интенсивность означает «взять свою запись» (`m_fDamageIntensity`,
  `m_pDamageEntity`, `m_nPieceType`, точка и импульс). Оружие зовёт ту же функцию со своими аргументами.
- `VehicleDamage` отсеивает удар (порог `масса / 1500 · 25`, перевёрнутая машина теряет 4 HP за шаг),
  по `m_nPieceType` выбирает детали и отдаёт их `CDamageManager::ApplyDamage` с интенсивностью × 4,
  затем считает потерю здоровья. Ниже 250 HP двигатель получает статус 225 — машина горит.
- `ProcessCarOnFireAndExplode` (0x6B2BAC, конец физики кадра): пока здоровье < 250, таймер горения
  растёт на `floor(шаг · 20)` мс; после 5000 — `BlowUpCar`. Там же `ProcessDelayedExplosion` (бомба).
- `CAutomobile::PreRender` (0x6AC025): шесть вызовов `ProcessSwingingDoor` (двери lf, rf, lr, rr,
  капот, багажник), три `CBouncingPanel::ProcessPanel`, затем `m_moveForce` / `m_turnForce`
  (+0x8B4, +0x8C0) получают скорости этого кадра (move + friction) — двери качаются от разницы
  скоростей двух кадров.
- Вид детали меняет `CVehicle::SetComponentVisibility` (0x6D2700): 0 — скрыть, 2 — показать атомик
  `_dam` вместо `_ok`. Взорванная машина рисуется с `bRenderScorched` (physicalFlags 0x20000000):
  `WorldReplaceNormalLightsWithScorched(0.18)` (0x7357E0 из 0x553E6A) — серый ambient 0.18 без
  направленного света.

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CDamageManager | 0x6C2040..0x6C2710, 0x6A04E0 | все состояния (двигатель 0..250, 4 колеса, 6 дверей, фары по 2 бита, панели по 4 бита), `Get/Set*`, `ResetDamageStatus`, `GetComponentGroup`, `GetCarNodeIndexFromPanel/Door`, `ProgressWheelDamage`, `ProgressPanelDamage` (помятая панель отваливается при `rand & 7 == 0`, стекло — `rand & 1 == 0`), `ProgressDoorDamage` (0/1 → 2 с `CDoor::Open(0)`, 2 → 3, 3 → 4 при `rand & 7 == 0`), `ProgressEngineDamage` (в exe пустая), `ApplyDamage` (таблица 0x8D32A0, стекло × 0.6, порог 150), `FuckCarCompletely` |
| CAutomobile::VehicleDamage | 0x6A7650 | целиком, кроме перечисленного ниже: перевёрнутая машина, `bCollisionProof`, `TEMPACT_HEADON_COLLISION` на 4 с, интерьер (× 0.333 при боковом ударе машины), идущий на машину пед, здание под машиной (`up · импульс > 0.6`), 100 % прохождения (× 0.5), неуязвимость, полицейская машина и розыск, тряска пада, запись последнего урона, частицы, выбор деталей по `m_nPieceType` (таблица 0x6A84B8), потеря здоровья с долями 1/2, 1/6, 1/12, 2/3, 1/4, множители Securicar × 7, RC × 30, Rhino × 15, чит SMASH_N_BOOM, реплики и события, звук разбитой фары, порог 250 (двигатель 225), BF Injection |
| CAutomobile::SetBumperDamage / SetPanelDamage / SetDoorDamage | 0x6B1350, 0x6B1480, 0x6B1600 | целиком (видимость, слетающие детали, качающаяся панель через `SetPanel`, запертые двери, багажник с флагом 0x80, сброс угла помятой двери) |
| CDoor | 0x6F4040, 0x6F4540, 0x6F4790, 0x6F47E0, 0x6F4800, 0x6F4820 | `Process` (в т. ч. ветки шасси, лодки, пожарной машины), `ProcessImpact`, `Open`, `GetAngleOpenRatio`, `IsClosed`, `IsFullyOpen`; углы и оси дверей из конструктора `CAutomobile` (0x6B0C90..0x6B0E3F) |
| CAutomobile::ProcessSwingingDoor | 0x6A9D70 | целиком: дверь распахивается от удара (> 100) через `ProcessImpact`, ветер под открытым капотом, `Process`, поворот рамы, срыв капота на скорости > 0.4 |
| CAutomobile::RemoveBonnetInPedCollision | 0x6AA200 | целиком |
| CAutomobile::ProcessCarOnFireAndExplode, CVehicle::ProcessDelayedExplosion | 0x6A7090, 0x6D1340 | ветка автомобиля |
| CAutomobile::BlowUpCar | 0x6B3780 | целиком: статус WRECKED, +0.13 к скорости вверх, `bRenderScorched`, `FuckCarCompletely`, бамперы и двери, здоровье 0, флаги двигателя / фар / сирены, точка взрыва из трёх `rand` |
| CMatrix::SetRotate, CGeneral::GetRandomNumberInRange(float, float), CBouncingPanel::SetPanel | 0x59B120, 0x41BD90, 0x6F4920 | для рам дверей и панелей |

Найдено дизассемблером, расхождения с gta-reversed (следую exe):

- множитель силы для вызова от оружия остаётся 0.333 (в gta-reversed 1.0), а в интерьере урон машины
  от машины умножается на 0.333, а не делится на 3;
- `GetComponentGroup`: лобовое стекло (15) — группа «фары» с индексом 4, а не «панели»: `ApplyDamage`
  ставит ему «фару 4» разбитой и зовёт `SetPanelDamage`; бамперы (16, 17) — группа панелей с
  индексами 5 и 6;
- передний бампер: правое крыло при `бок > 0.7` или (`бок > 0.5`, импульс вправо < −0.5, тяжёлый удар),
  левое — зеркально (`бок < −0.7` …); капот — при бампере не «целом» и `0.3 · масса < урон`, иначе
  для оружия `rand & 3 == 0`; стекло — при бампере ≥ 2 и `0.2 · масса < урон`;
- задний бампер: двери фургона по `бок ≷ ±0.1`; багажник — пока бампер < 2;
- низкая гравитация капота — константа 0x3AD1B718 (на 1 ulp больше 0.0016f);
- `CDoor::Process`: проекция оси двери — `c·d.y + s·d.x`, `c·d.x − s·d.y` (ось z) и `c·d.z + s·d.y`,
  `c·d.y − s·d.z` (ось x);
- ветер под капотом — `(sin(угол) + 0.1) · 0.05`, а не `sin(угол + 0.1) · 0.05`; сорванный капот
  летит с `0.4·v ± 0.1·right + 0.5·up` (знак по `rand & 1`);
- у автомобиля `ProcessCarOnFireAndExplode` аргумент «взорвать сразу» не читает (только авиация);
- точка взрыва: z = `(… + pos.z) − (rand + 0.5) · boxMax.z`.

## Что не перенесено и почему

- **Эффекты по окружению** (их систем нет): частицы `dmgDrawCarCollidingParticles` (0x6A6DC0),
  стекло `CGlass::CarWindscreenShatters`, огонь
  `fire_car` и `gFireManager.StartFire`, взрывная волна `CExplosion::AddExplosion`, тряска камеры и
  пада, звуки, реплики, `CEventVehicleDamageCollision` / `ReactToVehicleDamage`,
  `CEventVehicleOnFire`, `g_InterestingEvents`, розыск, статистика, `KillPedsInVehicle`,
  `KillPedsGettingInVehicle`, `CDarkel`. Ядро отдаёт их по порядку в `CarDamageEvents` с аргументами
  exe; хост пишет в лог срыв детали, взрыв и начало пожара.
- В `SetBumperDamage` / `SetPanelDamage` exe обходит четыре записи массива `CBouncingPanel` из трёх
  (четвёртая — начало `m_swingingChassis`); здесь четвёртая считается занятой. `ProcessPanel`
  перенесён (раздел «Баг 288» ниже).
- Панели 2 и 3 (задние крылья): `GetCarNodeIndexFromPanel` даёт −1, exe читает `m_aCarNodes[-1]`
  (угловую скорость правой задней двери как указатель). Здесь — «рамы нет».
- `CBike::DamageKnockOffRider` для квадроцикла (0x6B5A10) — счётчик
  `CarDamageEvents::unportedPaths`. Горение, взрыв, починка и `CPlane::VehicleDamage` вертолётов
  и самолётов — `aircraft.ru.md`. Мотоциклы, лодки, авиация — вне задачи.
- Буксир (`m_pTowingVehicle`, `m_pVehicleBeingTowed`), `PickRandomPassenger` (его `rand` не
  считается; `hasPassenger` задаёт хост), танк (двери Rhino в конструкторе), `m_swingingChassis`.
- Стрельба по машинам: `VehicleCollisionDamage` принимает вызов от оружия, но хост его не зовёт.
- `CDamageManager::ProgressAeroplaneDamage`, `Get/SetAeroplaneCompStatus` — авиация.
- Починка отдельных деталей (`FixDoor`, `FixPanel`, `FixTyre`), `SetRandomDamage`, `SetTotalDamage`,
  `SetupDamageAfterLoad`, `PopDoor`, `PopPanel`, `PopBoot`.

## Хост

- `ASaVehicle::Damage` (`sa::CarDamageState`) создаётся для автомобилей (`InitDamage`): двери из
  флагов handling, узлы `m_aCarNodes` из рам модели. Загрузчик (`SaVehicleContent.cpp`) теперь
  делает отдельными рамами бамперы, передние крылья и лобовое стекло (роли `bumper`, `wing`,
  `windscreen`) и читает меши `state=damaged` на этих рамах, дверях, капоте и багажнике; они скрыты,
  пока менеджер их не покажет.
- `ASaVehicle::Step` → `StepDamaged`: `VehiclePhysicsWorld::vehicleDamage` и `carOnFire` зовут ядро
  в местах exe, после кадра — `PreRenderCarDamage` (двери, старые скорости). События
  `ComponentVisibility` переключают секции мешей (`ShowDamageNode`), `WheelHidden` прячет левое
  переднее колесо. Рамы качающихся дверей, капота и багажника рисуются по матрицам ядра с
  интерполяцией между шагами (`DamageFrame`).
- Взорванная машина: статус 5, освещение 0.18 без направленного света (`SetLights`), ввод
  обнуляется, ручник и тормоз (`driverLeaving`).
- Слетающий капот из `KillPedWithCar`: `CarHitVehicle::bonnetWouldFly` = условие
  `RemoveBonnetInPedCollision`; при `CarHitEffects::bonnetRemoved` капот снимается (статус 4, скрыт)
  и улетает объектом (раздел «Баг 288»): скорость и `ApplyTurnForce` из `CarHitEffects`.
- В лог: `Vehicle <имя>: health a -> b, engine …, doors …, panels …`, `blown up`, `part N comes off`,
  `explosion type …`, `engine on fire`.

Явные отклонения хоста: `rand` — `FMath::Rand`; «машина игрока» — машина со статусом 0; водитель
есть при статусе 0 или 3; чужая машина как источник урона приходит без модели, водителя и скорости
(машины между собой не сталкиваются); пед — из `VehiclePhysicsWorld::ped`; пассажиров нет;
ветка `STATUS_WRECKED` в `ProcessAI` не перенесена (вместо неё тормоз и ручник); дверь, которую
открывает посадка (`DoorOpenAngle`), и дверь менеджера повреждений — разные состояния (качающаяся
дверь рисуется по менеджеру); статус колёс менеджера копируется в `VehiclePhysicsState::wheelStatus`,
но лопнувшая шина в физике не перенесена (`vehicle-physics.ru.md`); в exe сорванный капот берёт
`rand` только если объект создан — ядро `CarHitsPed` берёт его всегда, когда капот слетает.

## Проверено

- `car_damage_behavior` без данных: лобовой удар о стену (бампер помят, капот помят, −131 HP своей
  машине), удар снизу от здания не считается, ниже 250 HP двигатель 225, через 152 кадра по 33 мс
  взрыв (статус 5, здоровье 0, двери 4, двигатель 250, запрос взрыва).
- Оракул `tools/prepare_car_damage_oracle.py` (`car_damage_executable_comparison`): блок
  `CAutomobile` с полями, которые читает код, рамы `RwFrame`, три сущности-источника (здание,
  машина, пед, объект); настоящий код exe — перечисленные функции, `CPhysical::GetSpeed`, `CMatrix`,
  CRT; всё внешнее — заглушки, записывающие вызов; базовый блок вне разрешённых диапазонов
  останавливает прогон. Сравниваются побитово: всё состояние машины (333 слова: матрица, скорости,
  здоровье, запись столкновения, флаги, менеджер, шесть дверей, три панели, 12 рам, таймеры, поля
  игрока), результат, число вызовов `rand` и каждый внешний вызов с аргументами. Последний прогон:
  **9000 случаев, 58 строк таблиц — 0 расхождений** (vd 2700: 72 % по записи столкновения, 28 % от
  оружия; apply 1260, door 1080, swing 1080, fire 540, blow 450, impact 450, setdoor 360, open 270,
  bonnet 180, setpanel 180, setbumper 180, rotate 180, wreck 90).
- Компиляция: ядро (`SaGameCore`, `car_damage_behavior`, `vehicle_physics_behavior`) и цель
  `SaUnreal Win64 Development`.

Не запускалось: полный ctest и остальные оракулы (в том числе `vehicle_physics_executable_comparison`
после вставки колбэков — без колбэков поведение прежнее), упаковка, игра (в том числе вид
повреждённых деталей, качание дверей и чёрная взорванная машина — на экране не проверены), мутации
оракула.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_CAR_DAMAGE_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target car_damage_behavior --parallel 4
ctest --test-dir build/headless -C Release -R car_damage --output-on-failure
```

## Починка (HESOYAM, баг 171; ветка agent/hesoyam-fix)

`CCheat::HealthCheat` (0x438D60) после `m_fHealth = 1000` смотрит `m_nVehicleType` (+0x590):
0 — `m_fBurnTimer = 0` и виртуальный `Fix` (+0xC8), 9 — `m_BlowUpTimer = 0` и `Fix`, иначе ничего.
У BMX тип 9 (конструктор 0x6BF85E пишет только подтип 10), у вертолёта, самолёта, квадроцикла и
монстр-трака — 0, каждый со своим `Fix`.

- `sa::FixCar` = `CAutomobile::Fix` (0x6A3440) целиком: `ResetDamageStatus`; при флаге модели
  0x100 (`m_pHandlingData +0xCC`) двери 2..5 — «нет» (4); сброс `bIsDamaged` (байт +0x42A бит 0,
  `vehicleFlags & 0x10000`); `RpClumpForAllAtomics(HideAllComponentsAtomicCB, 2)` (0x4C7790:
  атомики с флагом «повреждён» скрыть, остальные показать) — событие `AllComponentsIntact`;
  поворот рам `m_aCarNodes[8..24]` сброшен с сохранением позиции; колёса целы; `ResetPanel`.
- Exe не трогает углы `CDoor`, `bRenderScorched`, огонь двигателя (частица) — порт тоже.
- `ResetPanel` в exe идёт по четырём записям массива из трёх; четвёртая пишет 0xFFFF в младшую
  половину `m_swingingChassis.m_fOpenAngle` — `m_swingingChassis` не перенесён.
- `sa::FixBike` = `CBike::Fix` (0x6B7050): `bIsDamaged`, `bEngineOnFire` (флаг байка 0x40), шины 0 и 1.
- `CHeli::Fix` (0x6C4530), `CPlane::Fix` (0x6CABB0) перенесены (`aircraft.ru.md`);
  `CQuadBike::Fix` (0x6CE2B0) — нет, квадроциклы хост не создаёт.
- Хост: `ASaVehicle::CheatFix` из `FSaCheats::FixPlayerVehicle`; `AllComponentsIntact` возвращает
  меши к видимости `BuildMeshes` (повреждённые скрыты, целые и спрятанное колесо показаны), рамы
  дверей сброшены без интерполяции, `wheelStatus` копируется в физику. `PlayerVehicleType` хоста
  теперь даёт BMX 9 (было 10 — BMX не чинился).
- Проверено: `car_damage_behavior` (`FixChecks`: менеджер, двери, флаг 0x100, рамы 8..24 и
  нетронутая рама 5, панели, флаги, событие, нетронутые таймер и углы дверей, `FixBike`); три
  намеренные поломки (диапазон рам, флаг модели, шина байка) тест поймал все три. Оракула для
  `Fix` нет (функция без арифметики). В игре не проверялось.

## Машина игрока на крыше (баг 194)

`CAutomobile::VehicleDamage` (0x6A7707) отнимает по 4 HP за шаг у перевёрнутой машины, только
если это не `FindPlayerVehicle`. Машину игрока поджигает другое место: `CPlayerInfo::Process`
(0x56F8D0, участок 0x570C10..0x570F19). Раз в 32 кадра (`m_FrameCounter & 0x1F`) счётчик
`m_nTimesUpsideDownInARow` (+0xF0) растёт на 2 (`up.z < -0.5`) или 1, если игрок в машине,
`up.z < 0`, `|moveSpeed| < 0.05` (0x858C28, сравнение на стеке x87), `m_nVehicleType` 0 или 5 и
машина не `bSubmergedInWater`; иначе сброс в 0. Больше 6 — у повреждаемой машины здоровье
`min(health, 249)` (0x865040), у автомобиля ещё `SetEngineStatus(225)` и `m_pExplosionVictim = 0`
(+0x928); дальше горит обычный `ProcessCarOnFireAndExplode`.

Порт: `sa::ProcessPlayerUpsideDown` (CarDamage.cpp), тест в `car_damage_behavior`
(`PlayerUpsideDownChecks`). Хост: `ASaVehicle::StepPlayerUpsideDown`, вызывается из шага
GameMode раз в кадр 30 FPS с `StepFrameCounter()`. Monster (MONSTERMASH) порт делает как
`CAutomobile`, `m_nVehicleType` 0 — в exe у `CMonsterTruck` он тоже 0, так что он горит так же.
Раньше этот участок не был перенесён вообще: на крыше не загоралась ни одна машина игрока.
Вертолёты и самолёты в exe тоже `CAutomobile` (тип 0) и считаются; поезд (6) и мотоциклы (9)
нет. В игре не проверено.

## Баг 288: болтающийся капот, дрожащие панели, слетающие детали (ветка claude/keen-haslett-98b80d)

Жалоба: капот повреждённой машины на скорости не отрывается, как в оригинале; оторвавшись, он не
летит (исчезал: событие `FlyingComponent` только писалось в лог).

### Что делает exe

- Срыв на скорости уже был перенесён и сверен оракулом (`ProcessSwingingDoor` 0x6A9D70): капот со
  статусом 1 или 3 поднимает ветер `(sin(угол) + 0.1) · 0.05 · (вперёд · скорость)` **за кадр, без
  шага**, против «тяжести» капота `0x3AD1B718 · шаг`; дойдя до открытого края (`state == 1`) при
  `вперёд · скорость > 0.4`, он срывается (`DAMSTATE_NOTPRESENT`, статус 4). Шанса нет: срыв
  детерминирован. Шанс есть только у `ProgressDoorDamage` 3 → 4 (`rand & 7 == 0`) при ударе.
- Порог поэтому зависит от FPS exe. Замер ядром (`car_damage_behavior`, ровная езда, капот со
  статусом 3): на шаге 1.67 (30 FPS) закрытый капот поднимается только от ~0.55 (≈ 99 км/ч) и
  срывается за 41 кадр при 0.55, 24 кадра при 0.7; приоткрытый на 0.3 рад — срывается от >0.4 за
  ~10 кадров, на 0.3–0.4 только распахивается. На шаге 1.0 (50 FPS) закрытый поднимается уже от 0.4.
  После удара капот обычно приоткрыт (рывок шарнира в `CDoor::Process`), так что на скорости
  >72 км/ч он срывается почти сразу.
- `CAutomobile::SpawnFlyingComponent` (0x6A8580): при `CObject::nNoTempObjects < 150`, раме и
  видимом атомике (`GetCurrentAtomicObjectCB`) — новый `CObject` с клоном атомика на новой раме с
  LTM детали; модель по типу (`0` бампер 375 с центром масс `-(LTM.pos − pos)·right`, `1` колесо
  379, `2` дверь 374 с ЦМ (0, −0.5, 0) и флагом 0x4000, `3` капот 377 с ЦМ (0, 0.4, 0), `4` багажник
  378 с ЦМ (0, −0.3, 0), иначе панель 376; лобовое стекло — всегда 377); масса 10, момент 25,
  сопротивление 0.97, упругость 0.1, плавучесть `0x3DDA740F`, `OBJECT_TEMPORARY`, `SetIsStatic(false)`,
  `bChangesVehColor`; время удаления `now + 20000` (до 10 объектов), `ftol(float(now) + 10000)`
  (до 20), `ftol(float(now) + 4000)` (больше; сложение в float — после 2^24 мс время округляется);
  скорость: xy × 0.75, z × 1.5 вверх, `0.04 − z·1.5` вниз у капота / багажника / стекла на колёсах,
  иначе z × 0.25; вращение × 2; толчок `ApplyMoveForce(норм(pos − pos машины) [+ up])`, у
  капота / багажника / стекла ещё сдвиг `up · |v_xy|`; колесо: момент 5, `turn.x = 0.5`,
  сопротивление 0.99; у взорванной видимой машины — толчок `5 · (норм(камера − машина) + 0.3 z)`, если
  деталь летит не от камеры (`dir · (камера − машина) > −0.5`); `m_pEntityIgnoredCollision` = машина
  при пересечении моделей; `bRenderScorched` копируется.
- Капот, сорванный ветром: тип **2** (дверь, модель 374, не капот 377), затем скорость
  `0.4·v ± 0.1·right + 0.5·up` и `ApplyTurnForce(up · 10, forward)` — rand берётся, только если
  объект создан. `RemoveBonnetInPedCollision` — тоже тип 2.
- `CBouncingPanel::ProcessPanel` (0x6F49A0, из `CAutomobile::PreRender` 0x6AC073 для трёх панелей с
  множителями −1): скорость рамы относительно `m_moveForce + m_turnForce × r` в осях машины;
  ограничение ±0.1 × `angleLimit` к скорости поворота (оси по `axis`: 0 — z→y, y→z; 1 — z→x, y→z;
  2 — y→x, x→y); возврат `0.1` и затухание `0.95^шаг` (у оси 2 — `0.02` и `0.98^шаг`), свои
  множители при обоих > −1; поворот += скорость · шаг; в матрицу рамы пишутся два элемента
  (ось 0: right.y, right.z; ось 1: forward.x, forward.z; ось 2: up.y, up.x) без ортонормировки.
- `CTempColModels::Initialise` (0x5BAF71..0x5BB66A): модели дверь / бампер / панель / капот /
  багажник / колесо — сферы 0.15–0.35 с поверхностью 64 (колесо 60) и боксы; у двери max.y = −1.2
  меньше min.y = 0 (так в exe).
- `CPopulation::ManageObject` (0x615DC0), ветка `OBJECT_TEMPORARY`: удалить дальше 54.5 м от центра
  мира, дальше 25 м вне экрана или после `m_dwRemovalTime`; `ManagePopulation` (0x616190) — 32-я часть
  пула объектов (350) за кадр.

### Что перенесено

| Функция | Адрес | Где |
| --- | --- | --- |
| CBouncingPanel::ProcessPanel | 0x6F49A0 | `sa::ProcessBouncingPanel`, вызов в `PreRenderCarDamage` |
| CAutomobile::SpawnFlyingComponent | 0x6A8580 | `sa::SpawnFlyingComponent` (`FlyingComponent` с `PedPhysicsObject`), во всех местах вызова: `SetBumperDamage`, `SetPanelDamage`, `SetDoorDamage`, `BlowUpCar` (колесо), срыв ветром, `RemoveBonnetInPedCollision` |
| CTempColModels (модели 374..379) | 0x5BAF71 | `sa::TempColModel` |
| CPopulation::ManageObject, временный объект | 0x615DC0 | `sa::TemporaryObjectExpired` |
| CPhysical::ApplyTurnForce для детали | 0x542A50 | `sa::ApplyFlyingComponentTurnForce` (KillPedWithCar) |

`RemoveBonnetInPedCollision` теперь возвращает индекс объекта (−2: капот на месте, −1: сорван без
объекта). `CarDamageWorld::spawnsFlyingComponents` заменён настоящими входами (`tempObjects`,
`componentFrame`, `overlapsVehicle`, `cameraPosition`, `vehicleVisible`).

### Хост

- `ASaVehicle::ComponentLtm`: LTM рамы детали = матрица машины × (поза покоя рамы, повёрнутая
  рамой ядра); «атомик есть» — меш этой рамы сейчас виден. В момент события `FlyingComponent` хост
  копирует видимые меши рамы (`DuplicateObject`, держатель — один актор за прогон) — до
  `SetComponentVisibility(0)`, как клон атомика в exe.
- `SaBootstrapFlyingParts.cpp`: объект детали — `CollisionWorld::AddObject` с `TempColModel`,
  `PedPhysicsWorld::SetObject`, `AddToMovingList`; его двигает перенесённая физика объектов
  (`objects-move.ru.md`); копии мешей рисуются по матрице объекта между двумя шагами. Удаление —
  `ManageFlyingParts` из `ManageDummyPopulation` (тот же центр и счётчик кадров), на экране —
  `VehicleFxSphereVisible` по сфере модели. Счётчик `nNoTempObjects` — `SaFlyingTempObjects()`.
- Дрожащие бамперы рисуются по матрице рамы ядра (`DamageFrame` теперь и для рам панелей;
  `Turned` проверяет все внедиагональные элементы — панель не трогает диагональ).
- **`PreRenderCarDamage` на такте 30 FPS** (`sim-rate.ru.md`, «подсистемы целиком на такте»): двери,
  капот и панели раньше шли каждый шаг 60 Гц с шагом 0.83 — как exe на 60 FPS (за кадр без шага:
  затухание 0.97, ветер, предел 0.5, толчок панели), капот поднимался на меньшей скорости, чем в
  оригинале на 30 FPS. Теперь — раз в кадр 30 FPS с шагом этого кадра (1.67); рамы рисуются между
  двумя такими кадрами (на один кадр 30 FPS позже). `-SaSimHz=30` — как раньше, бит в бит.
- `-SaVehicleDoorDamage=b,o,lf,rf,lr,rr` — состояния дверей тестовой машины; сценарий
  `car-bonnet-flies` (`docs/bootstrap.md`).

### Отклонения хоста (ADR 0034)

- Объекты порта не сталкиваются с машинами (`objects-move.ru.md`), поэтому пересечение детали с
  машиной (`ProcessColModels` → `m_pEntityIgnoredCollision`) не проверяется: `overlapsVehicle`
  не задан, деталь сквозь машины пролетает.
- Слот пула объектов детали — первый свободный среди деталей (другие объекты порта своих слотов в
  этом пуле не занимают); от него зависит только кадр проверки `ManageObject`.
- Копия меша не получает освещения машины каждый кадр (`LitSections`): цвета вершин — как в
  момент отрыва. Флаги `SetModelIndexNoCreate` (0x4000 по флагам модели, `HasPreRenderEffects`)
  не ставятся; `CObject::RefModelInfo`, `SetRemapTexture`, цвета машины у объекта — у копии меша
  материалы машины.
- `nNoTempObjects` считает только детали машин (снаряды порта не временные объекты этого пула).

### Не перенесено

- `CPlane::PreRender` (0x6CA69E) тоже зовёт `ProcessPanel` — авиация вне задачи.
- `m_swingingChassis` (0x6AC0E2..0x6AC232, лестница пожарной машины) — как и раньше.
- Звук `AE_BONNET_FLUBBER_FLUBBER` с объектом (`AudioEntity` 0x5D) — только событие.

### Проверено

- Оракул `car_damage` расширен двумя видами: `panel` (настоящий `ProcessPanel` со своими и
  стандартными множителями, панели на осях 0/1/2) и `spawn` (настоящий `SpawnFlyingComponent` с
  `ApplyMoveForce`, `SetCentreOfMass`, `CMatrix` и CRT; заглушки — пул, конструктор `CObject` в
  тех значениях, которые порт принимает за начальные, `SetIsStatic` (записывается аргумент),
  `SetModelIndexNoCreate` (пишет модель), RW-клон, `AttachToRwObject` (матрица из новой рамы),
  `IsVisible`, `ProcessColModels`, `CWorld::Add`; входы — LTM, счётчик временных объектов 0..151,
  время до 0xFFFFF000, видимость, камера, взорванная машина, падение / подъём). Сравниваются
  модель, матрица, ЦМ, флаги, массы, сопротивление, упругость, плавучесть, тип, флаги объекта,
  время удаления, скорости, игнорируемая сущность, физические флаги, счётчик. Последний прогон:
  **13 320 случаев, 0 расхождений** (panel 900, spawn 900; из 40 пробных spawn 35 создали объект
  всех шести моделей). Старый фикстюр (11 520 случаев) после перестройки ядра — 0 расхождений.
- Мутации (7, исходник восстановлен): предел 0.1 → 0.12, затухание 0.95 → 0.96, 4 с → 5 с,
  z × 1.5 → 1.4, элемент рамы оси 1, толчок к камере 5 → 4, вращение × 2 → × 1 — **пойманы все 7**.
- `car_damage_behavior` без данных (`LooseBonnetChecks`): на шаге 1.67 закрытый капот при 0.4
  лежит, приоткрытый при 0.36 распахивается и держится, закрытый при 0.6 срывается за < 60 кадров
  объектом 374 со скоростью 0.4·v и вращением; бампер поворачивает раму; модели и `ManageObject`.
