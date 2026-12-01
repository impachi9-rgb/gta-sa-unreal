# Пикапы: CPickups и CPickup

Ветка `agent/pickups`. Источник истины — дизассемблер `gta_sa.exe` 1.0 US (SHA-256
`237dcd1b…e059`); gta-reversed (`afbc26d7…`) — карта имён. Часть функций в этом exe вынесена в
секцию 0x156xxxx (`jmp` из прежнего адреса) — они читались проходом по переходам.

## Что перенесено

Ядро: `Source/SaGameCore/Public/Pickups.h`, `Private/Pickups.cpp`. Один экземпляр `sa::Pickups`
на мир, игрок передаётся параметром (`PickupPlayer`) — синглтонов нет.

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CPickups::Init`, `ReInit` | 0x454A70 (0x1564650), 0x456E60 | `Pickups::Init`, `ReInit` |
| `CPickups::GenerateNewOne` | 0x456F20 | `GenerateNewOne` |
| `GenerateNewOne_WeaponType` | 0x457380 (0x156DF10) | `GenerateNewOneWeaponType` |
| `CPickups::CreateSomeMoney` | 0x458970 | `CreateSomeMoney` |
| `CPickups::CreatePickupCoorsCloseToCoors` | 0x458A80 | `CreatePickupCoorsCloseToCoors` (сброс джетпака) |
| `CPickups::Update` | 0x458DE0 | `Update` |
| `CPickup::Update` | 0x457410 | `UpdatePickup` |
| `CPickup::GiveUsAPickUpObject` (состояние объекта) | 0x4567E0 | `GiveUsAPickUpObject`, `PickupObject` |
| `CPickup::PickUpShouldBeInvisible`, `IsVisible` | 0x454D20, 0x454C70 | одноимённые |
| `CPickup::Remove` | 0x4556C0 | `Remove` |
| `CPickup::GetRidOfObjects` | 0x454CF0 | `GetRidOfObjects` (флаг видимости не трогает, в отличие от `RemovePickupObjects`) |
| `CPickup::SetPosn` | 0x454960 | `Pickup::SetPosn` (×8, `_ftol`, младшие 16 бит; им пишет и `GenerateNewOne`) |
| `CPickup::ProcessGunShot` | 0x4588B0 (0x1562550) | `ProcessGunShot` |
| `CPickup::ExtractAmmoFromPickup` | 0x454BE0 (0x156DB40) | `ExtractAmmoFromPickup` |
| `CPickups::GivePlayerGoodiesWithPickUpMI` | 0x4564F0 | одноимённая |
| `RemovePickUp`, `IsPickUpPickedUp`, `AddToCollectedPickupsArray` | 0x4573D0, 0x454B40, 0x455240 | одноимённые |
| `GetActualPickupIndex`, `GetNewUniquePickupIndex` | 0x4552A0, 0x456A30 | `ActualIndex`, внутри `GenerateNewOne` |
| `RemoveMissionPickUps`, `RemovePickUpsInArea`, `RemoveUnnecessaryPickups`, `RemovePickupObjects` | 0x456DE0, 0x456D30, 0x4563A0, 0x455470 | одноимённые |
| `TestForPickupsInBubble`, `TryToMerge_WeaponType`, `PassTime`, `UpdateMoneyPerDay` | 0x456450, 0x4555A0, 0x455200, 0x455680 | одноимённые |
| `WeaponForModel`, `FindTextIndexForString`, `FindStringForTextIndex`, `ModifyStringLabelForControlSetting` | 0x454AE0, 0x455500, 0x455540, 0x454B70 | одноимённые, `ControlLabel` |
| `CPlayerPed::DoesPlayerWantNewWeapon` | 0x609710 | `DoesPlayerWantNewWeapon` |
| `CPed::GiveDelayedWeapon` и ожидание моделей | 0x5E89B0, 0x5E8910 | `GiveDelayedWeapon`, `ProcessDelayedWeapon` |
| `CPed::GrantAmmo` | 0x5DF220 | `GrantAmmo` |

Состояние: пул 620 `CPickup` по 0x20 байт (0x9788C0), `aPickUpsCollected[20]` (0x978628),
`CollectedPickUpIndex` (0x978624), `DisplayHelpMessage` (0x8A5F48), `PlayerOnWeaponPickup`
(0x97D640), `CollectPickupBuffer` (0x97D644), таблица патронов `AmmoForWeapon_OnStreet` (0x8A5F50),
индексы моделей `MI_*` (0x8CD59C..0x8CD754) — `PickupModels`.

Эффекты подбора на игрока: здоровье (`m_fHealth` = максимум из `CPlayerInfo`), броня, оружие с
патронами — в те же слоты `PedWeapons`, что и у стрельбы (через `GiveDelayedWeapon` →
`CPed::GiveWeapon`), патроны из пикапа оружия другого типа того же слота (`ExtractAmmoFromPickup`
+ `Reload`), адреналин (флаг `CPlayerPedData`, время конца, сброс энергии бега), деньги
(`PICKUP_MONEY`, `PICKUP_MONEY_DOESNTDISAPPEAR`, доход `PICKUP_ASSET_REVENUE`, покупка
`PICKUP_PROPERTY_FORSALE`). Обращения к другим системам ядро отдаёт списком событий
`PickupEvent` в порядке exe: звук интерфейса, реплика, подсказка, вибрация, блип, статистика,
`SetWantedLevel` (взятка), взрыв мины, джетпак, устрица/подкова.

Все 22 типа `ePickupType` проходят `CPickup::Update`, включая мины (9–12), плавающие пакеты
(13–14), недвижимость (17–18) и пикап второго игрока (21); вопросы к миру — интерфейс
`PickupWorld` (загружена ли модель, касание сферы машиной, уровень воды, земля, `rand`).

## Где exe отличается от gta-reversed (порт следует exe)

- Возрождение выключенного пикапа: сравнивается **квадрат** 2D-расстояния до `FindPlayerCoors` с
  100 (10 м), а у `PICKUP_IN_SHOP` — с 2.4 (≈1.55 м); у gta-reversed 3D-расстояние и 2.4 м.
- Подбор: `|dz| < 2` и квадрат 2D-расстояния `< 1.8` (≈1.34 м) между педом и объектом.
- Взятка в машине подбирается **только** касанием машины (`IsSphereTouchingVehicle`, 2 м); пешком —
  обычная проверка. У gta-reversed «или».
- `PICKUP_ON_STREET_SLOW` возрождается через 360 с, взятка — через 300 с (у gta-reversed 36 и 30).
- Исчезновение по таймеру (`ONCE_TIMEOUT`, `ONCE_TIMEOUT_SLOW`, `MONEY`) — `Remove()` без признака
  «подобран»: функция возвращает прежний флаг (врезка 0x406A5B читает `CTimer` через
  обфусцированный адрес). В `aPickUpsCollected` такой пикап не попадает.
- Мины взрываются без признака «подобран».
- `PICKUP_PROPERTY_FORSALE`: при нажатой кнопке подбора и не на миссии деньги игрока в фокусе
  сравниваются с ценой; хватает — списываются, пикап удаляется (в gta-reversed покупки нет).
- `CPickups::Update`: проход второго игрока идёт, когда первый игрок свободен и его
  `CPickup::Update` вернул ложь (у gta-reversed — когда первый занят).
- `PickUpShouldBeInvisible`: cutscene → невидим; `killfrenzy` невидим на миссии, при идущем
  frenzy или без `CLocalisation::KillFrenzy`; пикап типа 2P невидим при втором игроке; вторая
  точка немецкой версии (2511, 1208); в кооперативе невидимо оружие, которое **нельзя**
  использовать вдвоём.
- `GiveUsAPickUpObject`: бит 1 `objectFlags` объекта — копия флага «пустой» пикапа; объект не
  создаётся при `CCutsceneMgr` в состоянии «загружена» (0xB5F84C == 2).
- `ExtractAmmoFromPickup`: слот берётся у `GetWeaponInfo(WeaponForModel(model))`, проверка
  `PICKUP_IN_SHOP` идёт по типу пикапа, а не слота; пустой пикап без патронов звука не даёт.
- `DoesPlayerWantNewWeapon`: ветка джетпака сравнивает флаг оружия сам с собой и ничего не меняет;
  отказ — только когда пед атакует (`m_nPedState` 16 или 22) оружием этого слота.
- Доход: `fild` знакового произведения `moneyPerDay × elapsed`, при отрицательном +2³²; предел —
  `(int)m_nAmmo`, сравнение с точным целым на стеке x87.
- `GenerateNewOne`: плавающий пакет, морская мина и «пустой» пикап берут **последний** свободный
  слот; в полном пуле вытесняется первый `PICKUP_MONEY`, иначе первый `ONCE_TIMEOUT(_SLOW)`.
  Счётчик ссылок после 0xFFFD возвращается к 1.
- `TestForPickupsInBubble` проверяет и свободные слоты.

## Выстрел по пикапу: `CPickup::ProcessGunShot` (0x4588B0)

По адресу 0x4588B0 — `jmp 0x1562550`; тело — в секции защиты от копирования. Логика:
`CColLine(начало, конец)` (0x40EF50) против `CColSphere` радиуса 4.0 вокруг позиции объекта
пикапа (матрица, без неё — `m_placement`), `CCollision::TestLineSphere` (0x417470). При попадании
— `CExplosion::AddExplosion(nullptr, nullptr, 8 /* мина */, позиция объекта, 0, true, -1.0, false)`
(0x736A50) и `CPickup::Remove` (0x4556C0); без объекта ничего. Два последних аргумента взрыва
собраны защитой: `-1.0` — `ADC` двух слов (0x1560490 + 0x682CB3 + перенос = 0xBF800000),
`false` — результат её помощника 0xCB73E0 (вызов по указателю 0x1422EA0 → 0x1166B30, плюс
0x28, если поднят флаг трассировки). Порт отдаёт тот же взрыв, что и мина в `CPickup::Update`:
событие `PickupEventKind::Explosion` в позиции объекта, затем `Remove`.

## Отклонения порта (явные)

- Хэндл с индексом ≥ 620 — «не пикап» (exe читает память за пулом).
- `CShotInfo::GetFlameThrowerShotPosn` с индексом ≥ 100 — `false` (exe берёт байт индекса без
  проверки и читает за пулом выстрелов); вызывающие передают индекс пула.
- `WeaponForModel` для модели вне таблицы моделей и для не-оружейной модели — 0 (exe читает
  `ms_modelInfoPtrs` по любому индексу).
- Слот оружия вне 0..12 (тип без строки в weapon.dat): правила оружия пропускаются (exe читает
  память перед `m_aWeapons`).
- Второй игрок: проход `CPickups::Update` для него не перенесён; деньги денежного пикапа и
  покупки идут одному игроку (в exe — игроку 0 и игроку в фокусе).
- `GiveDelayedWeapon` для не-игрока (сброс удерживаемого объекта) не перенесён.
- `PickedUpOyster` / `PickedUpHorseShoe` (статистика, сообщения гаража, награда), задача
  джетпака, пикап-камера (`bPickUpcamActivated`), старт игры вдвоём — только события.
- `CStats::UpdateStatsAddToHealth`, `IncrementStat`, `CWanted::SetWantedLevel`,
  `CRadar::ClearBlipForEntity`, `CPad::StartShake`, `CHud::SetHelpMessage` — события, систем нет.
- Не перенесены: `CPickups::DoPickUpEffects` как функция ядра (вращение и масштаб — в хосте,
  см. ниже; текст цены над недвижимостью `RenderPickUpText`, корона пикапа-камеры — нет),
  `DoCollectableEffects`, `DoMineEffects`, `DoMoneyEffects` (видимость снимков и
  `PictureTaken` — см. `snapshots.ru.md`), `DetonateMinesHitByGunShot` (вызывает
  `ProcessGunShot` для мин; сам `ProcessGunShot` перенесён, см. ниже), `Save` / `Load` (сохранений нет), слот объекта ≥ 0 в
  `GiveUsAPickUpObject` (нужен только загрузке сохранения).

## Скрипты

| Команда | Случай exe | Что делает |
| --- | --- | --- |
| 0213 CREATE_PICKUP, 032B CREATE_PICKUP_WITH_AMMO | 0x47E57A, 0x481678 | `GenerateNewOne(pos, model, type, ammo)`; `z ≤ −100` — земля + 0.5 |
| 0214 HAS_PICKUP_BEEN_COLLECTED | 0x47E662 | `IsPickUpPickedUp` (сбрасывает запись) |
| 0215 REMOVE_PICKUP | 0x47E6AB | `RemovePickUp` |
| 02E1 CREATE_MONEY_PICKUP | 0x48056A | `MI_MONEY`, тип 8 или 19 (постоянный) |
| 04A6 CREATE_PROTECTION_PICKUP | 0x48B19D | `bigdollar`, тип 16, предел и доход в день |
| 0517 / 0518 CREATE_LOCKED / FORSALE_PROPERTY_PICKUP | 0x48CDF9, 0x48CEDB | типы 17 / 18, текст |
| 065B GET_PICKUP_COORDINATES | 0x4946E4 | позиция или (0, 0, −100) |
| 094A UPDATE_PICKUP_MONEY_PER_DAY | 0x477584 | `UpdateMoneyPerDay` |
| 0958 / 0959 / 095A CREATE_SNAPSHOT / HORSESHOE / OYSTER_PICKUP | 0x4778AA | камера тип 20, подкова и устрица тип 3 |

Новые в VM: 02E1, 04A6, 065B, 094A (`ScriptCommandsPickups.cpp`, раскладки параметров из exe);
остальные были, но шли в умолчания. Теперь все они в хосте (`FSaScriptWorld::FGame`) создают
пикапы в пуле игры, так что пикапы стартовых скриптов появляются в мире. Не подключено:
03DC ADD_BLIP_FOR_PICKUP,
текст сообщения недвижимости на экране.

## Хост (`Source/SaUnreal/Private/SaBootstrapPickups.cpp`, `Public/SaPickups.h`)

- `StepPickups` на шаге 30 Гц после мира и скриптов (в exe `CPickups::Update` идёт в
  `CGame::Process` после `CWorld::Process`): CJ пешком или в машине, здоровье и броня —
  `PedPhysics`, оружие — `PedWeaponSlots`, деньги — деньги игрока скриптов (`ADD_SCORE`).
  Кнопка подбора (`CollectPickupJustDown`) — Tab.
- Звук подбора: событие идёт в `CAEFrontendAudioEntity` (`FSaAudio::MenuEvents` →
  `ReportFrontendAudioEvent`), как в exe.
- Объект пикапа: актёр с процедурной сеткой из GLB модели (`weapons/<модель>.glb` для оружия,
  `objects/<ide>/<имя>.glb` для остальных; id и имена — из IDE-файлов `maps`, по ним же
  заполняются `MI_*`). Материал — `M_GtaPed` с текстурой модели (неосвещённый).
- Вращение и масштаб как в `CPickups::DoPickUpEffects` (0x455720): оборот вокруz z за 2048 мс
  (`(time & 0x7FF) · 2π/2048`), масштаб `1 + (max(1.2/размер, 1) − 1)·0.6`, у модели 362 — 1.2.
  Отклонения: время между шагами интерполируется; «размер» — наибольшая сторона по вершинам
  сетки, а не `CColModel` модели.
- Свечения у обычных пикапов в exe на PC нет: `DoPickUpEffects` регистрирует корону только для
  пикапа-камеры; она не перенесена. Текст цены недвижимости не рисуется.
- `CVehicle::IsSphereTouchingVehicle` не перенесена: машина игрока «касается» сферы, если центр
  ближе радиуса + 2 м к позиции машины (взятка, пакеты). Уровень воды и список машин в
  `PickupWorld` хоста не подключены — мины и плавающие пакеты в игре стоят на месте.
- Подсказки (`PU_CF1`, `PROP_*`), вибрация, блипы, статистика, джетпак, устрицы и подковы — запись
  в лог. Уровень розыска взятки хранится числом (CWanted не перенесён).
- `-SaPickupAt=type,model,x,y,z[,ammo]` (несколько через `;`): `GenerateNewOne` при старте,
  `z ≤ −100` — на землю.

## Проверка

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_WEAPON_EXE=<gta_sa.exe>" "-DSA_WEAPON_DATA=<content/data>"
cmake --build build/headless --config Release --target pickups_behavior
ctest --test-dir build/headless -C Release -R pickups --output-on-failure
```

- `pickups_executable_comparison`: `tools/prepare_pickups_oracle.py` исполняет в Unicorn
  настоящие функции из таблицы выше на 1500 сценах: случайный пул (пустой, частично или целиком
  заполненный случайными пикапами всех типов с объектами), случайный игрок (слоты оружия,
  здоровье, броня, деньги), затем 6–21 операция — `CPickup::Update` по выбранному пикапу,
  `CPickups::Update`, `GenerateNewOne(_WeaponType)`, удаления, запросы, `CreateSomeMoney`,
  `CreatePickupCoorsCloseToCoors` (540 вызовов; ответы земли, `GetIsLineOfSightClear` и
  `TestSphereAgainstWorld` — входы операции, их аргументы сравниваются), `ReInit`; больше половины операций — «прицельные»: собираемый пикап под игроком с редкими
  мешающими условиями. Подменены и записываются: создание объекта (`CObject::Create` — пустой
  объект с матрицей), `CWorld::Add/Remove`, поиск игрока и его машины, касание машиной, пад,
  состояния игры (миссия, frenzy, локализация, кооператив), задачи, звук, реплика, подсказки,
  `CText::Get`, стриминг, вода, взрыв, статистика, розыск, устрица/подкова, джетпак, земля,
  `rand` (LCG MSVC) и то, что подменяет оракул оружия. После каждой операции сравниваются
  возвращаемое значение, вызовы (события и вызовы мира — двумя последовательностями), статики,
  игрок и каждый изменившийся пикап пула с объектом (побитово). Результат: **19 821 операция,
  0 расхождений** (2026-11-24, с `CreatePickupCoorsCloseToCoors`). Мутации
  `CreatePickupCoorsCloseToCoors` (порог попыток, 0.4 за точкой, флаги луча, условие сферы,
  запасная точка): поймано 5 из 5.
- Шаг угла 2π/256 (0x859BBC) — `0x3CC90FDB`; до 2026-11-24 в порту стоял литерал `0.0245437f`
  (`0x3CC90FDF`), и `CreateSomeMoney` расходился с exe в последнем бите координат; новый оракул
  это поймал, константа исправлена в обеих функциях.
- `pickups_behavior`: аптечка на улице и её возрождение, AK-47 с патронами пикапа в слот 5,
  деньги и их исчезновение, броня через `CPickups::Update` и `IsPickUpPickedUp`, взятка.
- Оракул не покрывает: модели с id ≥ 20000 и −1 (exe читает мимо таблицы моделей), второго
  игрока, реальные `GetWaterLevel` / `IsSphereTouchingVehicle` (их ответы — входы сцены).

- `pickup_shot_executable_comparison` (`SA_PICKUP_SHOT_EXE`, только `gta_sa.exe`, без
  контента): `tools/prepare_pickup_shot_oracle.py` исполняет в Unicorn `CPickup::SetPosn`
  (6000 троек: обычные, большие, ±0, бесконечности, NaN, случайные биты), `GetRidOfObjects`
  (с объектом и без, с разными флагами пикапа, включая бит видимости 0x08; `CWorld::Remove` и деструктор — заглушки со
  счётчиком), `ProcessGunShot` (4000 линий около объекта с матрицей и без, касательные к сфере
  4 м, линия-точка; `AddExplosion` и `Remove` — заглушки, записываются все 10 аргументов
  взрыва) и `CShotInfo::GetFlameThrowerShotPosn` (40 пулов × 100 индексов, мусор в старших
  байтах аргумента). В помощнике защиты 0xCB73E0 оракул перешагивает `PUSH SS / POP SS`
  (проверка флага трассировки, Unicorn её не исполняет): в обычном запуске флаг сброшен.
  Результат: **14 010 случаев, 0 расхождений** (982 попадания выстрелом). Намеренные поломки
  порта: **8 из 8** пойманы (округление вместо `_ftol` и 15 бит в `SetPosn`, сброс флага
  видимости в `GetRidOfObjects`, радиус 4.05 и пропуск `Remove` в `ProcessGunShot`, тип 41,
  пропуск обнуления и проверки `exist` в `GetFlameThrowerShotPosn`).

## Баг 148: серая коробка вокруг кастета

Пикап — CObject модели оружия; RenderWare рисует материал с альфа-текстурой со смешиванием.
У rassknuckle.glb материал lphaMode: BLEND (DXT3 с прозрачным фоном), а хост рисовал все
части пикапа непрозрачным M_GtaPed — прозрачные тексели становились серым прямоугольником.
Теперь части с Blend идут через M_GtaWorld_Alpha, как оружие в руке
(CVisibilityPlugins::RenderWeaponPedsForPC). Кадром с оригиналом не сверялось.

## Баг 261: невидимая дискета сохранения

Скрипт создаёт пикапы сохранения командой `CREATE_PICKUP` с моделью −1: отрицательная модель —
`UsedObjectArray[-model]` (`CTheScripts::UpdateObjectIndices`, 0x486780, имя → `CModelInfo::GetModelInfo`).
Хост скриптов не подключал `ScriptHost::modelIndexByName`, и все имена таблицы объектов main.scm
давали −1: пикап работал (меню сохранения), но модели не было (`model -1 is not drawn: no glb`).
Теперь имя ищется в моделях IDE стримера (`WorldStreaming::ModelIndexByName`, наименьший id
этого имени, как обход `GetModelInfo`). Это касается всех команд с отрицательной моделью
(`CREATE_OBJECT`, `IS_MODEL_IN_CDIMAGE`, магазины и т. д.): раньше они получали −1.

## Баг 266: кастет «светится»

Части с альфа-текстурой рисовались материалом зданий `M_GtaWorld_Alpha`: у процедурной сетки нет
вершинных цветов, prelight брался белым плюс ambient — кастет выходил плоским и пересвеченным.
Пикап — CObject и освещается как объект (`SetLightColoursForPedsCarsAndObjects`), как его
непрозрачные части (`M_GtaPed`). Теперь альфа-части идут через `M_GtaPed_Alpha` (то же освещение
и альфа текстуры, `Fade` = 1); `M_GtaWorld_Alpha` — только запасной вариант без этого материала.
Оружие в руке (`SaBootstrapWeapons.cpp`) рисует альфа-части тем же `M_GtaWorld_Alpha` — не менялось.
Кадр дискеты: сценарий `save-disk-frame`; разрешение модели из скрипта: `save-disk-pickup`.

Кадр ветки (сценарий `pickup-knuckles`, 2026-11-25): кастет освещён как объект и уже не светится,
но металл выглядит полупрозрачным, с ореолом. Альфа текстуры в металле — 255 (333 из 1024
текселей; 578 — 0), так что прозрачность даёт не текстура. Вероятная причина — временное
сглаживание: прозрачный материал не пишет скорость, а модель вращается. Это не проверено. Проверить
можно кадром без AA или с `Output Translucent Velocity` у `M_GtaPed_Alpha`
(`tools/ue_ped_import.py`). С кадром оригинала не сверялось.

## Баг 285: размер пикапа

`DoPickUpEffects` (0x455C07..0x455CAC) масштабирует объект по боксу **коллизии** модели
(`CBaseModelInfo::m_pColModel`), не по сетке: наибольшая сторона, `q = 1.2f / size`, не меньше 1,
`(q - 1) * 0.6 + 1`; миниган (0x16A) — 1.2. Порт мерил вершины сетки. У оружия (секция `weap` в
IDE) коллизия — общий `CTempColModels::ms_colModelWeapon` (±0.25 м, 0x5BB808..0x5BB868,
`LoadWeaponObject` 0x5B3FB0), кроме пяти моделей из `WEAPONS.COL` (molotov, grenade, teargas,
missile, satchel; COLFILE в `default.dat` после IDE). Кастет: сетка 0.16 м давала 4.9, в exe 1.84
(в 2.7 раза меньше). «i»: коллизия 0.4 м (`dynamic.col`) — 2.2 вместо 2.78. Ядро:
`sa::PickupObjectScale` (тест `pickups_behavior`, ObjectScale; пять намеренных поломок — пойманы
все пять). Хост берёт `extras.gtasa.collisionBounds` корня glb для объектов, для оружия —
`maps/coll/WEAPONS.COL` или бокс 0.5 м.

## Баг 286: освещение пикапа

Пикап — CObject; в DFF пикапов нет плагина конвейера (проверено по gta3.img: info, health,
bodyarmour, pickupsave, brassknuckle, molotov), поэтому `CEntity::CreateRwObject` ставит
`m_bLightObject`, и `CObject::SetupLighting` (0x554FA0) освещает его
`CRenderer::SetupLightingForEntity` (0x553E40). Конвейер D3D9 RenderWare прибавляет к этому свету
prelight геометрии (вершинные цвета как emissive). У «i» prelight яркий (до 0.69 линейно = байт
~216), и он почти белый × жёлтая текстура в любое время суток; материал педа без prelight рисовал
его тусклым. Теперь непрозрачные части рисуются `M_GtaPedVertex` (уже в контенте): свет на CPU по
вершинам — `SetLightColoursForPedsCarsAndObjects` с множителем
`EntityLightingMultiplier(cycle, 1, точечные огни)` (контактная яркость пикапа — 1 из конструктора
CPhysical: он не обрабатывает столкновения) плюс prelight (COLOR_0 обратно в байты sRGB), с
насыщением. Без `M_GtaPedVertex` или таймцикла — прежний `M_GtaPed` и запись в лог.

Допущения и не перенесено:
- prelight не умножается на цвет материала (у материалов пикапов он белый; порт его и не читает);
- альфа-части (кастет) остаются на `M_GtaPed_Alpha` без prelight — у кастета prelight нет;
  у альфа-части с prelight пишется предупреждение;
- оружие в руке prelight не учитывает (не менялось).

Не проверено: кадр «i» и кастета после правки в игре (см. отчёт ветки).
