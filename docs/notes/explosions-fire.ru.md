# Взрывы и огонь (ветка agent/explosions-fire)

База — `main` `eca2ae3`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), дизассемблер
(`tools/exe_disasm.py`); gta-reversed `afbc26d7` — только карта имён. Установка `gta sa glb` только
читалась. Продолжение `car-damage.ru.md` (там `BlowUpCar` и таймер горения автомобиля),
`weapons.ru.md` (`CVehicle::InflictDamage`) и `ped-damage.ru.md` (ответ на урон).

Новые файлы: `Source/SaGameCore/Public/Explosion.h`, `Fire.h`, `Private/Explosion.cpp`, `Fire.cpp`,
`Source/SaUnreal/Private/SaBootstrapExplosions.cpp`, `tests/explosion_behavior.cpp`,
`tests/fire_behavior.cpp`, `tools/prepare_explosion_oracle.py`, `tools/prepare_fire_oracle.py`.
Вставки в общие файлы: `SaVehicle.h` (в конце класса: `InflictDamage`, `BlowUp`, `WorldEvents`,
`bEngineFire`, `GameStatus`, `PlainEngineStatus`, `bHasDriver`), `SaVehicleDamage.cpp` (события взрыва и
огня уходят в `WorldEvents`, две новые функции в конце), `SaBootstrapGameMode.h` (в конце класса),
`SaBootstrapGameMode.cpp` (`StepExplosions` в `SimulationStep`, `ApplyCameraShake` и `DrawExplosions` в
`DrawFrame`), `SaBootstrapVehicle.cpp` (две строки в `SyncPedVehicles`), `SaBootstrapWeapons.cpp` (урон
машине от выстрела идёт через `ShootVehicle`), `CMakeLists.txt` (в конце: цели и опции
`SA_EXPLOSION_EXE`, `SA_FIRE_EXE`).

## Как это устроено в exe

- `CExplosion` — 16 записей по 0x7C байт (0xC88950). `AddExplosion` берёт первую свободную, задаёт по
  типу радиус, «видимую дистанцию» (на деле — силу волны), время жизни и систему частиц, поджигает
  землю рядом (молотов, ракеты, взрыв объекта), оставляет тень, сразу зовёт
  `CWorld::TriggerExplosion` (если нет задержки `lifetime`) и трясёт камеру и пад.
- `CExplosion::Update` (из `CGame::Process`): радиус растёт на `шаг · 0.5`, каждый второй кадр — свет,
  взрыв машины с вероятностью 1/32 за кадр пробует поджечь землю у жертвы, молотов поджигает педов,
  машины и мир; запись живёт до `m_nExpireTime`. Первые 200 мс взрыва машины / лодки / самолёта —
  до трёх «брызг топлива» (`explosion_fuel_car`).
- `CWorld::TriggerExplosion` обходит секторы квадрата `точка ± радиус` и в каждом — списки машин,
  педов и объектов (`TriggerExplosionSectorList`). Там: урон машине `InflictDamage(…,
  WEAPON_EXPLOSION, k · доля · 1100)`, импульс в точке касания сферы взрыва с коробкой машины; педу —
  бросок (`ApplyMoveForce`, стоящему +4 по z и снятие `bIsStanding`) и `CEventDamage` с уроном
  `k · 250`; объекту — срыв с места, импульс и `ObjectDamage(k · 300)`. `k = min(1, 2 · (R − d) / R)`.
- `CFireManager` — 60 `CFire` по 0x28 байт (0xB71F80). `StartFire` — в точке или на сущности (пед,
  машина, объект; у них поле `m_pFire`). `CFire::ProcessFire` каждый кадр: сила растёт, огонь следует
  за сущностью, горящей машине `InflictDamage(…, WEAPON_FLAMETHROWER, шаг · 1.2)`, игрок рядом
  загорается, с вероятностями 1/32, 1/4, 1/128, 1/16 за кадр — поджог машин в 2 м, урон объектам в
  3 м, ползучий огонь в 2–3 м (`CCreepingFire`), слияние со слабым соседним огнём.
- Горящий пед теряет здоровье в задачах: `CTaskComplexOnFire::ComputeFireDamage` —
  `шаг · множитель · 0.5` за кадр оружием `WEAPON_FLAMETHROWER`; у игрока
  `CTaskSimplePlayerOnFire` гасит огонь через 5 с.
- Автомобиль с здоровьем ниже 250 горит (`ProcessCarOnFireAndExplode`, `car-damage.ru.md`) и через
  5 с взрывается: `BlowUpCar` → `AddExplosion(машина, виновник, EXPLOSION_CAR, …)`.
- Тряска: `CCamera::CamShake(сила, точка)` записывает `m_fCamShakeForce` (сила · 0.35 · доля по
  расстоянию до 100 м), `CCamera::Process` каждый кадр сдвигает камеру на случайные
  `(0..15 − 7) · 0.1 · сила` по трём осям; сила убывает на 0.28 в секунду.

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CExplosion::ClearAllExplosions, AddExplosion, Update | 0x736840, 0x736A50, 0x737620 | целиком: все 13 типов, топливные брызги, огни от взрыва, отложенный взрыв (`lifetime`), молотов под водой, вторичные взрывы самолёта |
| CWorld::TriggerExplosion, TriggerExplosionSectorList | 0x56B790, 0x567750 | обход секторов и вся обработка машины, педа и объекта, кроме перечисленного ниже |
| CObject::TryToExplode | 0x59F2D0 | флаг и вызов `Explode` |
| CPhysical::ApplyMoveForce / ApplyTurnForce / ApplyForce / GetSpeed | 0x5429F0, 0x542A50, 0x542B50, 0x542CE0 | копия для цели взрыва (`ExplosionTarget`) |
| CBike::BlowUpCar | 0x6BEA10 | поля (`BlowUpBike`); вызовы делает хост |
| CCamera::CamShake и тряска в CCamera::Process | 0x50A9F0, 0x52C7D7..0x52C8A6 | `CamShake`, `CameraShakeOffset` |
| CFire::Initialise, CreateFxSysForStrength, Extinguish, ProcessFire | 0x538B30, 0x539360, 0x5393F0, 0x53A570 | целиком |
| CFireManager::StartFire (точка, сущность), GetNumFiresInRange, цикл Update | 0x539F00, 0x53A050, 0x5397F0, 0x53AF00 | целиком, кроме остального в `Update` (см. ниже) |
| CCreepingFire::Update, TryToStartFireAtCoors | 0x539CE0, 0x53A450 | целиком |
| CWorld::SetPedsOnFire, SetCarsOnFire, SetWorldOnFire | 0x565610, 0x5659F0, 0x56B910 | целиком |
| CTaskComplexOnFire::ComputeFireDamage | 0x6333D0 | формула урона (`FireDamage`) |
| CTaskSimplePlayerOnFire::ProcessPed | 0x6335C0 | таймер, гашение, событие смерти (`PlayerOnFire`, `PlayerOnFireBurnt`) |

Найдено дизассемблером, расхождения с gta-reversed (следую exe):

- `AddExplosion` возвращает `bool`; молотов, упавший под воду, освобождает запись и возвращает `false`;
- граната с жертвой тоже создаёт `explosion_small` (в осях жертвы); взрыв машины без жертвы не создаёт
  ни частиц, ни звука; `explosion_medium` ставится в точку «двигатель» модели (`m_avDummyPos[7]`);
- у молотова `m_fPropagationRate = 0.5` и `m_fVisibleDistance = 0` всегда (волны нет);
- слабая ракета получает дистанцию 200 и долю урона 0.2 даже невидимая;
- время огней от взрыва: `rand · 0.4 · 7000 + 5600` мс (5.6–8.4 с), первый огонь — точно в точке взрыва;
  константа 0.4 — 0x3ECCCCCE (на 1 ulp больше 0.4f);
- `Update`: молотов зовёт `SetPedsOnFire(…, 6)`, `SetCarsOnFire(…, 6)`, `SetWorldOnFire(…, 0.1)`; огонь от
  взрыва машины ищется около **жертвы** (+2 по z), а не точки взрыва; счётчик кадров записи — байт
  (на 256-м кадре запись освободится сама);
- `TriggerExplosion` увеличивает скан-код, но `TriggerExplosionSectorList` его не проверяет: сущность,
  лежащая в нескольких секторах квадрата взрыва, получает урон и импульс по разу на каждый сектор;
- импульс машине: `нормаль.z`: ниже −0.2 → −0.2, в (0, 0.2) → +0.2; скорость сближения берётся
  **умноженной на массу**; жертва взрыва получает 0.2 импульса, масса учитывается как
  `min(1, m / 3000)`;
- урон педу `k · 250` от доли урона взрыва не зависит (слабая ракета бьёт педов в полную силу);
  прикреплённый к взорванной машине пед получает 1000;
- для статичного объекта `k` считается через деление, для остальных — через умножение на `1 / R`;
- `CFire::ProcessFire`: сила растёт на `шаг · 0.002`, но **не переходит через целое** (остаётся
  прежней), уровень поднимается только слиянием; при слиянии **этот** огонь сдвигается к соседу
  (0.7 / 0.3), а число поколений берётся **меньшее** из двух; машинам рядом — `StartFire(…, 0
  поколений)`;
- `StartFire` в точке не читает ни размер, ни `makeNoise`; разброс времени — `1 + rand · 0.3`
  (0x3E999998, на 1 ulp меньше 0.3f); `StartFire` на игроке — 2333 мс, на машине — 3000 + 0..999;
- `Extinguish` обнуляет `m_pFire` педа и машины, но не объекта: объект второй раз не загорится;
- `SetPedsOnFire`: неуязвимый пед загорается только от огня игрока.

## Что не перенесено и почему

- Система частиц FX перенесена отдельно (`docs/notes/fx.ru.md`); ядро зовёт `CreateFx` / `KillFx` /
  `FxOffset` / `FxConstTime` с аргументами exe, хост передаёт их в `sa::fx::Manager`.
- **Звук взрыва** (`CAEExplosionAudioEntity::AddAudioEvent(AE_EXPLOSION)`), звук огня: ядро зовёт
  `Audio`, хост пишет в лог (Verbose); к аудио не подключено.
- **Снаряды**: гранаты, молотов, ракеты, заряды (`CProjectileInfo`, `CWeapon::FireProjectile`), танковый
  выстрел, мины пикапов — не летают и не взрываются (`weapons.ru.md`). `AddExplosion` всех 13 типов
  готов, звать его некому, кроме `BlowUpCar`.
- `CVehicle::KillPedsInVehicle` (0x6D1C80): игрок в взорванной машине остаётся жив (предупреждение в
  логе). `CDarkel::RegisterCarBlownUpByPlayer`, `CCrime::ReportCrime`, `g_InterestingEvents`, статистика
  (`STAT_FIRES_STARTED`), хаос игрока (`m_nHavocCaused += 5`), вибрация пада, постоянная тень взрыва,
  `CPointLights::AddLight` взрыва и огня — вызовы ядра есть, хост их не выполняет.
- В `TriggerExplosionSectorList`: вычитание из здоровья банкомата `2 ·` **неинициализированного** числа
  со стека (если взрыв устроил игрок) — не воспроизводится; `CEventKnockOffBike` для BMX,
  `VehicleDamage(1000)` самолёта, `CGlass::WindowRespondsToExplosion`, гидрант — вызовы без исполнения.
- **Объекты мира в хосте** (ошибка 55): список объектов сектора — объекты, которые `CPopulation`
  сделал из болванок уровня (`PedDummies`, состояние в `PedPhysicsWorld`); взрыв срывает их с места
  (`CObject::SetIsStatic(false)` 0x5A0760 + `AddToMovingList`) и толкает. Не перенесены и только
  пишутся в лог: `CObject::ObjectDamage` (поломка), `CObject::Explode` (бочки),
  `CGlass::WindowRespondsToExplosion`, гидрант; `MI_FENCE` / `MI_FENCE2` (модели `bar_barrier10/12`,
  поиск по имени в `ModelIndices`) не различаются — такой забор срывается только сверх своего
  `uprootLimit`; гидрант не распознаётся (флаг модели не перенесён, как и в остальном хосте). Огонь
  объекты по-прежнему не жжёт (`ObjectFireDamage`).
- **Машины трафика на рельсах** (ошибка 55): `CCarCtrl::SwitchVehicleToRealPhysics` у взрыва не
  выполнялся, и шаг рельсов затирал скорость от взрыва. Теперь хост ставит машине статус «не
  STATUS_SIMPLE», шаг трафика снимает её с рельсов (тот же путь, что при ударе) до шага её физики.
- Остальное в `CFireManager::Update`: огни беспорядков (`LaRiotsActiveHere`), тени и короны групп
  огней. `StartScriptFire` и скриптовые команды огня, `ExtinguishPoint`, `ExtinguishPointWithWater`
  (огнетушитель, пожарная машина), `FindNearestFire` — не перенесены.
- Задачи горящего педа: `CTaskComplexOnFire` (бег, крик, `RegisterKill`), `CEventOnFire`, анимации —
  нет; пешеход трафика стоит и теряет здоровье. `CPed::IsPedInControl` — упрощён (не умирает, не
  мёртв, не арестован, здоровье > 0).
- `CAutomobile::BlowUpCar` для RC-машин, взрыв лодок, самолётов, вертолётов (`BlowUpCar` их классов),
  бомба в машине (`m_wBombTimer` только убывает от взрыва), `CExplosion::TestForExplosionInArea`,
  `RemoveAllExplosionsInArea`, `GetExplosionActiveCounter` и остальные геттеры.

## Хост

- `ASaBootstrapGameMode::StepExplosions` (после шага машин и педов): забирает у машин `WorldEvents`
  (взрыв, `StartFire`, тряска), затем `Explosions.Update`, `Fires.Update`, `UpdateCreepingFire`, урон
  горящим педам, смещение тряски на этот шаг.
- Идентификаторы сущностей — те же, что в мире педов: машина — её `PedWorldEntity`, пед —
  `PedPhysicsState::worldId` (игрок −2), −1 — никто.
- `ASaVehicle::InflictDamage` — `CVehicle::InflictDamage` (`sa::InflictVehicleDamage`) по полям машины;
  при `blownUp` — `BlowUp`: автомобиль — `sa::BlowUpCar` (события менеджера повреждений), мотоцикл —
  `sa::BlowUpBike` и те же вызовы. Выстрел игрока по машине (`BulletImpactOfShot`) идёт сюда же:
  попадание в 0.25 м от `petrolcap` модели снимает всё здоровье → `BlowUpCar`.
- Взрывная волна: `sa::TriggerExplosion` по машинам (`Vehicle`, трафик, скриптовые) и педам (игрок,
  пешеходы с физикой). Урон педу — `DamageAffectsPed` / `ComputeDamageResponse` / `AddDamageEvent`, как
  у остальных источников урона; смерть — обычным путём (`CEventDeath` в логе).
- Тряска: `sa::CamShake` от позиции рисуемой камеры; смещение шага прибавляется к рисуемой камере.
- Картинка — системы частиц exe (`docs/notes/fx.ru.md`): `CreateFx` взрыва создаёт систему с
  `PlayAndKill`, огонь — `fire` / `fire_med` / `fire_large` с `Play`, `KillFx` / `FxOffset` /
  `FxConstTime` идут в неё же; горящий двигатель — `fire_car` (`fire_bike` у мотоцикла) на точке
  `engine` модели. Прежняя замена (жёлтые квады без текстуры, ошибка 28) удалена.
- Опция проверки: `-SaVehicleBurnAt=<секунды>` — здоровье машины `-SaVehicle` становится 0.
  `-SaExplosionPushLog` — скорости, с которыми взрыв оставил каждую цель (машина 2, пед 3, объект 4).
  Сценарии `grenade-push` (граната рядом с припаркованным Mule) и `grenade-traffic-push` (рядом с
  машиной трафика на рельсах).

Явные отклонения хоста: `rand` — `FMath::Rand`; сектор сущности считается по позиции ± радиус сферы
столкновений (у педа 1 м), а не по `GetBoundRect`; порядок сущностей в списке сектора и «пулов» —
порядок контейнеров хоста; машина как источник урона педу — `DamageSource::Vehicle`; «двигатель» и
«фары» модели берутся из `Dummies` (`engine`, `headlights`), без них — ноль; `ProcessVerticalLine`
ядра огня заменён `FindGroundZFor3DCoord`; `TestSphereAgainstWorld` — «нет» (молотов не поджигает
мир); `bRenderScorched` педа выставляется, но пед так не рисуется; огонь не гаснет в воде сам
(плавание не проверяется).

## Проверено

- Оракул `tools/prepare_explosion_oracle.py` (`explosion_executable_comparison`): настоящий код exe —
  `AddExplosion`, `Update`, `TriggerExplosionSectorList` (с `TryToExplode`, `ApplyForce`,
  `ApplyMoveForce`, `ApplyTurnForce`, `GetSpeed`, `ProcessSphereBox`), `CBike::BlowUpCar`; всё внешнее —
  заглушки, записывающие вызов; базовый блок вне разрешённых диапазонов останавливает прогон.
  Сравниваются побитово: 16 записей взрывов, состояние цели (флаги, скорости, таймер бомбы), число
  `rand` и каждый внешний вызов с аргументами. Последний прогон: **8000 случаев (add 2640, update
  2000, sector 3200, bike 160) — 0 расхождений**.
- Оракул `tools/prepare_fire_oracle.py` (`fire_executable_comparison`): `ProcessFire`, оба `StartFire`,
  `Extinguish`, `GetNumFiresInRange`, `CCreepingFire`, три `Set…OnFire`, `ComputeFireDamage`,
  `CTaskSimplePlayerOnFire::ProcessPed`; три пула сущностей. Сравниваются 60 огней, `m_pFire`
  сущностей, здоровье машин, флаги педов, сетка ползучего огня, `rand`, вызовы. Последний прогон:
  **6000 случаев — 0 расхождений**.
- `explosion_behavior`, `fire_behavior` без данных: взрыв машины (радиус 9, сила 300, 4250 мс, 129
  обновлений при 33 мс), пед в 3 м получает 250 и взлетает, машина в 5 м получает ≈ 977.8; огонь на
  педе горит ≈ 14.4 с; игрок гасится через 5 с.
- `CamShake` / `CameraShakeOffset` оракулом не сверялись (перенос по листингу).

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_EXPLOSION_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_FIRE_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target explosion_behavior fire_behavior --parallel 4
ctest --test-dir build/headless -C Release -R "explosion|fire_" --output-on-failure
```

## Проверка в игре без окна

Упакованная сборка `main` (`build/package-play`, жёсткие ссылки) с новым `SaUnreal.exe`:

```powershell
build/package-explosions/Windows/SaUnreal.exe /Game/Maps/WorldStream -RenderOffscreen -d3d11 -ResX=1280 -ResY=720 -windowed -nosound -SaBootstrapSmokeSeconds=20 -SaNoScripts -SaNoAmbientPeds -SaPed "-SaPedAt=2479,-1666,270" -SaVehicle=greenwoo "-SaVehicleAt=2490,-1662,180,14.6" -SaVehicleBurnAt=6 "-SaTestPedAt=2490,-1667,0" -SaBootstrapCapture -SaCaptureName=ExplosionWreck "-SaContentRoot=<content>"
```

В логе (три прогона): на 6-й секунде `health is set to 0` → `engine on fire`; через 5.07 с — `blown up`,
слетают бамперы и двери, `explosion type 4`, тряска камеры (`shake 0.40`, затем `0.60`, сила 0.18),
тестовый пешеход в 5 м получает 196–250 (`health 100.0 -> 0.0, killed`), задача 0xD9, через 0.6 с —
`dead` в 4–5 м от места, где стоял; дальше вокруг остова за 3 с появляются до семи огней
(`CCreepingFire` от взрыва машины). Игрок в 11 м урона не получает. Снимки (вне репозитория, в общей
папке заметок сессий `explosions-fire/`): `ExplosionBlast.png` (0.2 с после взрыва: квады вспышки и
топливных брызг), `ExplosionWreck.png` (остов без дверей, тело пешехода, квады пламени).

Замечено на снимке: взорванная машина не выглядит обугленной (освещение `bRenderScorched` из
`car-damage.ru.md` на экране не сработало) — это не из этой ветки, не исправлялось.

Не запускалось и не проверено: полный ctest и остальные оракулы, упаковка; выстрел по бензобаку
(код подключён, в игре не стрелял), горение педа и игрока в игре (только тесты ядра: в игре педа
поджечь нечем, кроме огня рядом с игроком — не проверялось), урон и отлёт соседних машин трафика,
взрыв мотоцикла, тряска камеры на глаз (только числа в логе), молотов и остальные типы взрывов в
игре, живой ввод.

## Толчок взрыва в хосте (ошибка 55)

Расчёт импульса (`ExplodeTarget`: `ApplyMoveForce` педа, `ApplyForce` машины по точке её коробки,
срыв объекта) уже был перенесён и сверен оракулом `prepare_explosion_oracle.py`; ядро не менялось.
Терялся он в хосте: машина трафика на рельсах оставалась на рельсах (не было
`SwitchVehicleToRealPhysics`), и шаг рельсов затирал скорость; объекты в список сектора не попадали.

Проверено вне экрана на сборке ветки (`tools/link_package.py`, `run_scenarios.ps1 -Package
build\package-test`):
- `grenade-push`: граната в 3.6 м от припаркованного Mule — скорость 0.171 м/кадр по x, машина
  загорелась и взорвалась уже в 2496.1 вместо 2492;
- `grenade-traffic-push`: машина трафика на рельсах (feltzer) — `leaves its rails`, скорость
  0.2 м/кадр, взорвалась в 2493.3 вместо 2492; пешеходы рядом отброшены (тип 3) и убиты;
- объекты: в потоковом мире (`WorldStream`) болванки уровня объектами не становятся (0 за прогон),
  поэтому срыв и толчок объектов в игре **не проверены**; код хоста для них есть.


## Дополнение #202: запросы и инициализация таблицы

Адаптировано из `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Weapons/Explosion.cpp` (GPL-3.0). Подтверждено инструкциями того же EXE 1.0 US.

| Адрес | Функция |
| --- | --- |
| 0x7368F0 | Shutdown: no-op |
| 0x736900 | GetExplosionActiveCounter: байт triggered +0x29, не activeCounter +0x28 |
| 0x736910 | ResetExplosionActiveCounter: сбрасывает только triggered |
| 0x736920 | DoesExplosionMakeSound |
| 0x736930 | GetExplosionType |
| 0x736940 | GetExplosionPosition: изменяемая ссылка на позицию живого слота |
| 0x736950 | TestForExplosionInArea: непустой activeCounter, тип либо −1, замкнутый AABB |
| 0x7369E0 | RemoveAllExplosionsInArea: открытая сфера; снимается только activeCounter |
| 0x736A40 | Initialise → ClearAllExplosions (0x736840) |

Уточнён существующий Clear: оригинальная внутренняя переменная i затеняет внешнюю,
поэтому очищаются только fuelDirection[i]/fuelOffsetDistance[i]/fuelSpeed[i] слотов i=0..2.
Остальные топливные данные сохраняются. Раньше порт очищал все струи всех слотов.
Ошибка оригинала сохранена; damagePercentage, triggered и particlesExpireTime также не
обнуляются, как в EXE. Для нового объекта поля уже инициализированы нулями; заметное
различие возникает при повторной очистке заполненной таблицы.

Удаление использует PC24 и порядок `(dx² + dz²) + dy²` в инструкциях, затем строгое
сравнение с radius². Отрицательный радиус также возводится в квадрат. Для query-индекса
поддерживается native диапазон 0..15; выход за него не определён.

Потребитель существующей системы — `SaBootstrapExplosions.cpp::FExplosionHost::Explosions`,
`AddExplosion` и `ASaBootstrapGameMode::StepExplosions`; конструктор уже вызывает Clear.
Новые query-методы пока не имеют отдельных вызовов из хоста. Это завершение используемой
системы и исправление эквивалентности Clear, не заявление о новом видимом эффекте в игре.

Добавлен лёгкий `tools/prepare_explosion_queries_oracle.py`, который импортирует прежний
runner и сериализацию слотов из prepare_explosion_oracle.py. Он не меняет старый oracle.
Используются прежние SA_EXPLOSION_EXE и executable explosion_behavior; новый fixture —
build step и отдельный CTest. Сравнение после reset-counter, удаления, Shutdown и Initialise
охватывает все поля всех 16 слотов; проверяется также alias ссылки на позицию.

512 синтетических сценариев, 0 расхождений: каждый индекс, разные байты triggered/lifetime,
тип и wildcard, активный/пустой слот, обе грани AABB и обратные границы, сфера с точками
на границе и соседними float-радиусами, нулевой/отрицательный радиус, сохранение чужих полей.
`tools/explosion_queries_mutations.json`: 5/5 ошибок пойманы — неверный байт счётчика,
строгая нижняя грань AABB, включение границы сферы, ссылка на чужой слот, полная очистка
топливных струй. Исходный код восстановлен и проходит сравнение.

Unreal и игровые сценарии в этом дополнении не запускались. Не добавлены обработчики
скриптов или эффекты/звук; новые случаи не читают контент. ADR не требуется: сохранено
поведение EXE в существующей системе без нового контракта с хостом.
