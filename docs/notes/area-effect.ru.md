# Оружие с областью поражения: огнемёт, баллончик, огнетушитель (баг 31)

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), gta-reversed — только карта имён.
Ядро: `Source/SaGameCore/Public/ShotInfo.h`, `Private/ShotInfo.cpp`; хост:
`Source/SaUnreal/Private/SaBootstrapWeaponEffects.cpp`.

## Как это устроено в exe

Задача стрельбы (`CTaskSimpleUseGun::FireGun`) зовёт `CWeapon::Fire`, тот для типов 37, 41, 42 —
`CWeapon::FireAreaEffect(ped, &дуло, цель, точка цели)` (0x73E800). Сам «конус» — это не проверка
угла: `FireAreaEffect` добавляет один «выстрел» `CShotInfo` (100 штук, 0xC89690, по 0x2C байт),
который каждый кадр летит со своей скоростью, и `CShotInfo::Update` (0x739E60, из
`CWeapon::UpdateWeapons` 0x73A360 перед `CExplosion::Update`) проверяет вокруг него педов.

## Что перенесено

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CShotInfo::Initialise` | 0x739B60 | `ShotInfos::Initialise` (тип 22, радиус 1; таблица разброса от −0.05 шагом 0.005, каждая сумма во float) |
| `CShotInfo::AddShot` | 0x739C30 | `ShotInfos::AddShot` |
| `CShotInfo::Update` | 0x739E60 | `ShotInfos::Update` |
| `CShotInfo::GetFlameThrowerShotPosn` | 0x739DE0 | `ShotInfos::GetFlameThrowerShotPosn` (оракул — `pickup_shot`, см. `pickups.ru.md`) |
| `CShotInfo::Shutdown`, `CBulletInfo::Shutdown`, `CWeaponInfo::Shutdown` | 0x739C20, 0x736000, 0x743C50 | нечего переносить: в exe это один `RET` |
| `CWeapon::FireAreaEffect` | 0x73E800 | `FireAreaEffect`, `AreaEffectLine`, `AreaEffectCreepingFire` |
| `CFireManager::ExtinguishPointWithWater` | 0x5394C0 | `FireManager::ExtinguishPointWithWater` (объявлен в `Fire.h`, тело в `ShotInfo.cpp`) |

### Особенности exe (порт повторяет)

- `AddShot`: направление = конец − начало; при `m_fSpread != 0` к x и y добавляется
  `таблица[rand % 20] · spread`, к z — `таблица[rand % 20]` **без** умножения на spread; затем
  нормировка и умножение на скорость (с флагом 0x20000 — скорость + `таблица[rand % 20]`).
  Время исчезновения — `ftol(lifespan + время)` как int, записанный во float (при времени с
  установленным старшим битом FILD + 2^32 округляется во float раньше сложения).
- `Update`: выстрел, у которого время вышло, в этом же кадре ещё действует. С флагом 0x10000
  скорость умножается на `pow(0.96 как double, шаг)`, с 0x80000 радиус растёт на `0.075 · шаг`.
  Педы — 16 «соседей» создателя (`m_pIntelligence +0x134`), обход с 15-го слота к 0-му; пропускаются
  невалидные, сидящие в машине, огнеупорные (+0x40 бит 0x80000) и не «в управлении»
  (`IsPedInControl`). Порог — квадрат расстояния `< max(радиус, 1)` (радиус сравнивается с
  квадратом расстояния). Баллончик и огнетушитель дают одному педу `GenerateDamageEvent` (часть
  тела 3, направление `GetLocalDirection` от создателя) и гаснут (`executed`), огнемёт поджигает
  каждого (`StartFire(пед, создатель, 0.8, 1, 7000, 100)`).
- Затем: баллончик — `SprayPaintWorld`, при попадании скорость отражается и удваивается;
  огнетушитель — `ExtinguishPointWithWater(позиция, радиус, 2.0)` (радиус не поднят до 1); прочее
  (огнемёт) — `SetCarsOnFire(…, 4.0)` раз в 4 кадра (`(кадр + индекс) & 3 == 0`) и
  `SetWorldOnFire(…, 0.1)` каждый кадр.
- `FireAreaEffect`: без цели и без мышиной камеры направление — курс через градусы
  (`atan2 · 57.29578`, затем `· 0.01745322`), у педа с `CPlayerPedData` z = `−tan(m_fLookPitch)` с
  нормировкой. У игрока с `Using3rdPersonMouseCam` — `Find3rdPersonCamTargetVector(дальность std)`,
  вектор `(цель − источник) / дальность` (обратная величина округляется первой), конец — точка цели
  камеры. С целью — нормированное направление на цель (у педа-цели — кость 3).
  `GetAngleBetweenPoints` на пути с целью считается и не используется.
- Огнемёт после `DoWeaponEffect`: при `rand & 3 == 2` — точка на `rand/32767 · 2.5 + 3.5` м по
  направлению, на 0.5 м выше, `TryToStartFireAtCoors(…, 0, true, false, 2.3)`; удача — стат 0xD8.
- `ExtinguishPointWithWater`: для каждого активного огня ближе радиуса (сумма квадратов в порядке
  x, y, z; сравнение строгое) сила −= `2 · 0.02 · шаг`, два пара в точке огня со смещением
  `((rand & 0xFF) − 0x80) · 0.01` по x и y и `(rand & 0xFF) · 0.005` по z, флаг «тушится»; сила
  **меньше** нуля — `Extinguish`, иначе при смене целой части — FX новой силы.

## Хост

- `FirePedWeapon` (SaBootstrapWeapons.cpp) для оружия с огнём AREA_EFFECT зовёт
  `FirePedAreaEffect`: `CWeapon::Fire` с путём `AreaEffect` → `FireAreaEffect`. `Using3rdPersonMouseCam`
  = камера в режиме 4 (в режиме прицела 53 он ложен, см. weapons.ru.md), тогда точки берутся
  `Find3rdPersonCamTargetVector` с текущей камерой.
- Шаг: `StepShotInfos` перед `StepExplosions` (порядок `CWeapon::UpdateWeapons`).
- Огонь и тушение идут в `FireManager` взрывов (`SaBootstrapExplosions.cpp`, дописанные в конец
  `Weapon*` методы).
- FX струи: `DoWeaponEffect` (0x73E690) перенесён (docs/notes/weapon-fx.ru.md) — система
  `flamethrower` / `spraycan` / `extinguisher` на `CreateMatFromVec(start, direction)` создаётся с
  первого выстрела (`Play`, `SetMustCreatePrts`), дальше двигается `SetMatrix`, `SetConstTime(1, 1)`;
  `Weapon::fxActive` — есть ли система (`m_pFxSystem`); когда `CWeapon::Update` / `StopWeaponEffect`
  его снимают, хост убивает систему (`StopWeaponEffectFx`). Лог: `Weapons: FX flamethrower starts …`.
  Пар тушения — только событие `Weapons: extinguisher at … puts out N fire(s) (steam FX event)`.

## Звук (баг 43)

Ядро: `Source/SaGameCore/Public/AudioAreaWeapon.h`, `Private/AudioAreaWeapon.cpp`; сущность —
`AudioWeaponEntity` (`AudioEntities.cpp`, класс `AreaCalls` отдаёт вызовы движку звука); хост —
`FSaAudio::PlayerWeaponAudio` (событие 0x91 выстрела) и `FSaAudio::PlayerWeaponService`.

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CAEWeaponAudioEntity::WeaponFire`, ветки 0x25, 0x29, 0x2A | 0x504F80 | `AudioAreaWeaponFire` |
| `CAEWeaponAudioEntity::PlayFlameThrowerSounds` | 0x504470 | `AudioFlameThrowerSounds` |
| `CAEWeaponAudioEntity::PlayWeaponLoopSound` | 0x504610 | `AudioWeaponLoopSound` |
| `CAEWeaponAudioEntity::PlayFlameThrowerIdleGasLoop` | 0x503870 | `AudioPlayFlameThrowerIdleGasLoop` |
| `CAEWeaponAudioEntity::StopFlameThrowerIdleGasLoop` | 0x5034E0 | `AudioStopFlameThrowerIdleGasLoop` |
| `CAEPedWeaponAudioEntity::Service` | 0x4E6AE0 | `AudioPedWeaponService` |
| `CAEWeaponAudioEntity::UpdateParameters`, категории 2, 3, 4 и позиция −1 | 0x504B70 | `AudioAreaWeaponUpdateParameters` |
| `CAEWeaponAudioEntity::Reset` | 0x503490 | `AudioWeaponEntity::Reset` (обнуляет и эти поля) |

- Выстрел: звук запускается, только когда время последнего выстрела этого оружия (+0x84 огнемёт,
  +0x88 баллончик, +0x8C огнетушитель) равно 0; каждый выстрел пишет туда
  `CTimer::m_snTimeInMilliseconds`. Петля сама гаснет в `UpdateParameters`, когда
  `время + 300 < сейчас` (беззнаково), и обнуляет время — следующий выстрел начинает звук заново.
- Огнемёт: банк 0x8F в слоте 5 (нет — загрузка, если не играет мелодия загрузки), звук 0x53
  (поджиг) громкостью `EventVol[событие] − 14 − 6`, затухание 0.66, скорость 1, допплер 1, флаги 0x84,
  разброс частоты 0.02, `m_nEvent` −1 (как оставил `Initialise`); затем банк 0x8A в слоте 19 (нет —
  загрузка без проверки мелодии), звук 0x1A (горение) громкостью `… − 14 − 20`, затухание 2,
  скорость `1 · 0.7937`, флаги 0x84, категория 2. Категория 2 поднимает громкость на 2 дБ за
  обновление до `EventVol[0x91] − 14`.
- Баллончик: звук 0x1C, `EventVol[событие] − 20`, затухание 1, скорость 1, флаги 0xA4, категория 3.
  Огнетушитель: звук 9, тот же уровень, скорость 0.7937, категория 4: скорость растёт на 0.01 за
  обновление до 0.85.
- Холостая петля газа огнемёта (звук 10 слота 5, `EventVol[0x9E]`, затухание 0.66, флаги 0x84, без
  проверки банка): `CPed::ProcessControl` зовёт `Service`, пока у педа в руках огнемёт, он не в
  машине и без задачи плавания; иначе петля останавливается. Указатель на звук (+0x9C) обнуляется,
  когда звук закончился (`UpdateParameters` с позицией −1).
- Хост: `Service` игрока — в шаге педа после `PlayerTaskAudio` (и в ветке задачи машины с
  `PlayerInVehicle`); на педов кроме игрока оружейного звука в порте нет вообще.

## Не перенесено (явно, с сообщением в лог)

- `CWorld::SprayPaintWorld` (теги баллончиком) — возвращает 0.
- `CWeapon::GenerateDamageEvent` для педа от баллончика/огнетушителя — только лог (урон педам —
  сессия бага 26/27).
- Сканер соседей `CPedIntelligence` не перенесён: хост даёт 16 ближайших педов мира в пределах
  30 м (ближайший в слоте 0) — это замена, не exe.
- `CCrime::ReportCrime`, `CEventGunShot` огнемёта.

## Проверено

- `area_weapon_audio_executable_comparison` (`-DSA_WEAPON_AUDIO_EXE=<gta_sa.exe>`):
  `tools/prepare_area_weapon_audio_oracle.py` исполняет в Unicorn настоящие `WeaponFire`
  (огнемёт, баллончик, огнетушитель и два типа без этих звуков), `CAEPedWeaponAudioEntity::Service`
  (пед с флагом машины, задачей плавания, разными слотами и оружием, без педа), `UpdateParameters`
  (категории 2/3/4 на разных позициях, позиции −1/−2 с категориями −1, 0, 2, 3, 4) и `Reset` на одной
  сущности: 1500 последовательностей по 4–40 операций, время у границы 2^32, ровно 300 мс,
  загруженные и нет банки, мелодия загрузки, `RequestNewSound` без свободного звука. Сравниваются
  все вызовы по порядку (вопросы о банке, загрузки, мелодия, 14 аргументов `Initialise` с
  `m_nEvent`, `StopSoundAndForget`, `CancelSoundsOwnedByAudioEntity`, `GetTaskSwim`), поля сущности и
  громкость/скорость звука после: **32914 операций, 0 расхождений**.
- Мутации `tests/data/area_weapon_audio_mutations.json`: **28 из 28** пойманы. `Reset` и вопрос
  `GetTaskSwim` тест повторяет сам (они в хосте/сущности, не в `AudioAreaWeapon.cpp`).
- Без окна (своя сборка поверх пакета основного checkout, `-SaAudioWav`, 20 с, `-SaPedAim
  -SaPedFire`): огнемёт — `Audio: flamethrower idle gas loop starts.`, RMS микса при стрельбе
  ~2400 против ~185 у той же сцены на пакете без изменения; огнетушитель — ~1275. На слух не
  проверялось, громкость и тембр с оригиналом не сравнивались.
- Не сравнивались с exe: то, что `AreaCalls` ставит звук в позицию игрока и регистрирует его на нём
  (как у перезарядки), и порядок вызова `Service` относительно остального шага педа.

- `area_effect_executable_comparison` (`-DSA_WEAPON_EFFECTS_EXE=<gta_sa.exe>`):
  `tools/prepare_area_effect_oracle.py` исполняет в Unicorn настоящие `Initialise`, `AddShot`,
  `Update` (150 последовательностей по 40 операций со случайными педами, временем у границы 2^31,
  шагами 0.01..3), весь `FireAreaEffect` (3000 случаев, все ветки: курс/матрица, данные игрока,
  мышиная камера, цель-точка/пед/объект), `ExtinguishPointWithWater` (1000, на 60 настоящих
  `CFire` с настоящим `CFire::Extinguish`). Каждый вызов начинается с `fninit` (пустой стек x87).
  Сравниваются весь пул выстрелов, порядок и аргументы всех внешних вызовов, число `rand`, состояние
  огней: **13000 проверок, 0 расхождений**.
- Мутации `tests/data/area_effect_mutations.json`: **17 из 17** пойманы (одна — строгость `< 0` у
  силы огня — только после добавления в генератор точного нуля 0.04 − 2·0.02·1).
- `weapon_effects_behavior`: выстрел огнетушителя гасит огонь.
- Unreal-цель собирается. В игре не запускалось: сценарии `flamethrower`, `extinguisher` в
  `tools/scenarios.json` не прогонялись; поджог педов и машин, тушение на кадре не проверены.
