# Оружие (P8): CWeaponInfo, melee.dat, CWeapon и слоты оружия педа

Ветка `agent/weapons` (от main `017c010`). Источник истины — gta_sa.exe 1.0 US (sha256
`237dcd1b…e059`); gta-reversed `afbc26d7` — карта имён и раскладок. Где они расходятся, порт
следует exe (ниже). Данные — `content/data/weapon.dat` и `melee.dat` пользователя.

## Что перенесено

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CWeaponInfo::Initialise`, `LoadWeaponData` | 0x5BF750, 0x5BE670 | `WeaponInfoTable` (`WeaponInfo.h/.cpp`) |
| `FindWeaponType` (таблица имён 0x8D6150, `_stricmp`), `FindWeaponFireType` | 0x743D10, 0x5BCF30 | там же |
| `GetWeaponInfo(type, skill)`, `GetSkillStatIndex`, `GetTargetHeadRange`, `GetWeaponReloadTime` | 0x743C60, 0x743CD0, 0x743D50, 0x743D70 | там же |
| `CTaskSimpleFight::LoadMeleeData`, `GetComboType`, уровень удара, анимация удара | 0x5BEDC0, 0x61DB30, 0x5BD360, 0x5BD3B0 | `MeleeData` (`MeleeData.cpp`) |
| `CWeapon::Initialise`, `Reload`, `Update`, `Fire` (состояние, патроны, время), `HasWeaponAmmoToBeUsed`, `IsTypeMelee/2Handed/Projectile`, `StopWeaponEffect`, `Shutdown` | 0x73B4A0, 0x73AEB0, 0x73DB40, 0x742300, 0x73B2A0, 0x73B1C0.., 0x73B360, 0x73A380 | `Weapon` (`Weapon.h/.cpp`) |
| `CPed::GetWeaponSkill(type)` | 0x5E3B60 | `PedWeaponSkill` |
| `CPed::GiveWeapon`, `SetCurrentWeapon` (слот/тип), `GetWeaponSlot`, `ClearWeapon`, `ClearWeapons`, `Add/RemoveWeaponModel` (только id модели) | 0x5E6080, 0x5E61F0/0x5E6280, 0x5DF200, 0x5E62B0, 0x5E6320, 0x5E5ED0/0x5E3990 | `PedWeapons` |
| `CPlayerPed::ProcessWeaponSwitch`, `MakeChangesForNewWeapon` | 0x60D850, 0x60B460 | `PedWeapons::ProcessWeaponSwitch` |
| `CWeapon::FireInstantHit` (стрелок — пед; в gta-reversed не перенесена) | 0x73FB10 | `FireInstantHit` (`WeaponFire.h/.cpp`) |
| `CCamera::Find3rdPersonCamTargetVector`, `CWeapon::TargetWeaponRangeMultiplier`, `CGeneral::GetRandomNumberInRange` | 0x514970, 0x73B380, 0x41BD90 | там же |

Состояние у каждого педа своё (`PedWeapons` — член педа), глобальных таблиц оружия по педам
нет; `WeaponInfoTable` и `MeleeData` — общие данные, как в exe.

## Особенности exe (порт повторяет)

- weapon.dat: локальные переменные `LoadWeaponData` живут в одном кадре стека на все строки.
  Перед строкой `$` обнуляются только четыре необязательных поля (скорость, радиус, время
  жизни, разброс); поле, до которого короткая строка не дошла, остаётся от прошлой строки.
  Порт моделирует кадр байтами по смещениям esp (`DataScan.h`), поэтому совпадает и на
  испорченных строках. Индекс строки навыка (esp+0x18) для навыка вне 0..3 остаётся от
  прошлой строки; оружие без навыков всегда пишет std и ставит навык 1.
- Конец цикла анимации: `start + floor((end − start)·50 + 0.1)·0.02 − 0.006` (умножение на
  0.02, не деление на 50), кадры — `fild × 1/30` в одинарной точности.
- `GetWeaponInfo` не проверяет тип: poor-навык у невинтовочного оружия даёт строку `type + 25`
  (у кулака — дробовик). Строка aim-offset с неизвестной группой пишет за таблицу (в строки
  CWeaponInfo) — порт такую строку отвергает с сообщением.
- melee.dat: строки комбо берутся по порядку после `START_COMBO`, ключевые слова не читаются.
  Уровень удара — только первая буква (`HL` → H, неизвестная → 7: сравнения с `0x484C` в
  0x5BD360 смотрят расширенный байт и не срабатывают). Номер анимации удара 2 и любой
  неизвестный дают 0x3E. `groundLoop` обнуляется перед каждой строкой атаки (0x5BF171).
  14-е комбо exe пишет поверх таблицы уровней — порт отвергает.
- `CWeapon::Fire`: дозарядка пустой обоймы берёт строку std, а не навык владельца (0x74243C).
  Пистолеты/SMG/винтовки пешком задержки до следующего выстрела не ставят (скорострельность
  задаёт анимация), в машине — только без задачи drive-by (gta-reversed наоборот).
  Огнемёт/баллончик/огнетушитель задержки не ставят. Ракетница у не-игрока не стреляет ближе
  8 м, игрок стреляет всегда (gta-reversed: «не пед»). Для ближнего боя, ракет и бомбы exe
  возвращает младший байт указателя `targetPosn` (0x742794); порт считает его ненулевым,
  когда цель-точка есть. Статистика: 0x7E для пуль (22..34, 38), 0x7F для гранаты, молотова,
  ракеты, ракетниц, сумки и детонатора (у gta-reversed слезоточивый газ вместо ракеты).
  Перед переключением на детонатор читаются патроны слота сумки, а не стреляющего оружия.
- `CPed::GetWeaponSkill`: игрок получает pro при `req(pro) ≤ стат`, std при `req(std) ≤ стат`,
  иначе poor. Новый CJ (стат 0) держит пистолет на poor.
- `ProcessWeaponSwitch`: при пустом оружии ищется нижний слот с патронами; сравнения слота 5 с
  типом 5 и номера слота с 16..18 в exe никогда не срабатывают.

## FireInstantHit (стрелок — пед)

Пять ветвей exe:
- задача `CTaskSimpleUseGun` с `m_SkipAim` (+0xE): конец линии — `(range, 0, 0)` через матрицу
  кости узла 6 педа;
- есть цель-сущность или точка (ИИ и захват цели игроком): без `CPedIK` «ствол наведён»
  (+0x528 бит 0) и без аргумента 7 линия не проверяется, события и `DoBulletImpact` идут к
  (0, 0, 0). Точка цели-педа — кость `m_nTargetBone` из `CPlayerPedData` стрелка, иначе
  `BONE_SPINE1`. Длина — `range × TargetWeaponRangeMultiplier`. У игрока раскачка: множитель
  `min(1, 5/range)·f·отдача·0.75`, затем случайное в `[min(0.2, ·/2), ·]`; у ИИ — случайные
  смещения `(0.4r − 0.2)·f` по x, y и `(0.2r − 0.1)·f` по z (x — третий `rand`, z — первый),
  для цели-игрока `f` растёт со скоростью цели до 0.33;
- свободный прицел игрока (камера 53, 55, 65): линия камеры через перекрестие
  (`Find3rdPersonCamTargetVector`, длина `3·range`), раскачка `min(1, 15/range)·f·отдача·0.75`
  по осям «поперёк камеры 0» и «вверх камеры 0» (в режимах 53, 55) либо по векторам из
  абсолютных координат точки цели (`cross(T, Z)`, `cross(A, T)` — так в exe); проверка линии от
  источника камеры; попадание дальше `range × множитель` по **горизонтальному** расстоянию
  отбрасывается;
- остальное: вперёд от дула на `range`, `DoDoomAiming` для ИИ с `bDoomAim`.

Общее: `f = (100 − m_nWeaponAccuracy) / accuracy`, у пригнувшегося игрока вдвое меньше; у
дробовиков `f = 0` и глобальный разброс дроби `0.05 / accuracy` (0xB7CD64). Отдача
`CPlayerPedData +0x2C += damage × 0.04` только при раскачке. Время раскачки
`t = время × π/500` (произведение округляется один раз), `sin`/`cos` x87. Константы берутся
по битам exe: π/180, π/500, 1/32767 и 10/11 в виде десятичных из дизассемблера дают другие float.
`pIgnoreEntity`: машина/прицеп по правилам каждой ветви (байт +0x42D бит 2), иначе сам стрелок
или прежнее значение. Не перенесено: стрелок-машина (0x7407C1), камера двух игроков (mode 49),
дробь (`SetUpPelletCol`, `ProcessColModels`), гильзы и вспышка (аргумент 8), брызги воды.

## Проверка

- `weapon_info_executable_comparison` (`-DSA_WEAPON_EXE=<gta_sa.exe> -DSA_WEAPON_DATA=<content/data>`):
  `tools/prepare_weapon_info_oracle.py` исполняет в Unicorn настоящие `CWeaponInfo::Initialise`
  (с `LoadWeaponData`) и `LoadMeleeData` на файлах пользователя и 299 мутациях (выброшенные,
  повторённые, переставленные токены, чужие навыки, группы, имена, обрезанные и лишние
  строки). Заменены: файловый ввод, `sscanf` (посимвольный %s/%d/%x/%f), `_stricmp` (C-локаль;
  CRT читает локаль потока через TLS-импорты), счётчик групп анимаций (118 стоковых, таблица
  0x8AA5A8 — статические данные) и `ms_modelInfoPtrs`. Сравниваются все 80 строк CWeaponInfo,
  21 aim-offset, записи `CWeaponModelInfo::m_weaponInfo`, 13 комбо и 7 уровней байт в байт:
  **0 расхождений из 300**. Случаи, где exe пишет за таблицы (неизвестная группа в `%`,
  14-е комбо), перевыбираются.
- `weapon_executable_comparison`: `tools/prepare_weapon_oracle.py` исполняет настоящие
  `CWeapon::Update`, `Fire`, `GiveWeapon`, `SetCurrentWeapon`, `ClearWeapon(s)`,
  `ProcessWeaponSwitch`/`MakeChangesForNewWeapon` на синтетическом CPed; пути выстрела, звук,
  речь, статы, pad, камера, поиск задач и ассоциаций, FX и модели заменены и записываются;
  перед каждой сценой стек x87 очищается (fninit). 6000 сцен (Update, Fire, операции со
  слотами): **0 расхождений** в слотах, возвращаемых значениях и порядке вызовов.
- `weapon_fire_executable_comparison`: `tools/prepare_weapon_fire_oracle.py` исполняет настоящую
  `FireInstantHit` с родными `Find3rdPersonCamTargetVector`, `TargetWeaponRangeMultiplier`,
  векторной математикой и `GetWeaponSkill`; заменены и записываются проверка линии (попадание
  сцены), `rand`, кости, птицы/тени, события выстрела, проверка пассажиров, `DoDoomAiming`,
  `DoBulletImpact` (его аргументы — результат) и вода (не сравнивается); `RwV3dTransformPoints`
  считается в одинарной точности (RwEngineInstance не инициализирован). 4000 сцен по всем пяти
  ветвям, 14 видов оружия, режимы камеры 4/53/55/65, активная камера 0 и 1: **0 расхождений**
  в линии, `pIgnoreEntity`, флагах, событиях, вызове `DoBulletImpact`, разбросе, отдаче и числе
  `rand`. Сцены без попадания для дробовиков (дробь не перенесена); игроки всегда с
  `CPlayerPedData`.
- `weapon_info_behavior`, `weapon_behavior`, `weapon_fire_behavior`: строки навыков, нулевые необязательные поля,
  группа и aim-offset, перезарядка 1000 мс, ENDWEAPONDATA, уровни и анимации melee, poor-пистолет
  нового CJ, обойма 17 из 50, стрельба без задержки, перезарядка и переключение на пистолет.

## Прицеливание: камера MODE_AIMWEAPON (53)

Ветка после слияния main (`agent/fixed-step`): камера, стрельба и урон считаются на шаге 30 Гц,
отрисовка камеры и прицела — между шагами (как follow-камера, `docs/notes/fixed-step.ru.md`).

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CCam::Process` в `MODE_AIMWEAPON` (цель со сглаживанием пада, цель «дерущегося» игрока, взгляд вперёд) | 0x526FC0 | `FollowCamera::ProcessAimFrame` / `ProcessTarget` |
| `CCam::Process_AimWeapon` (в gta-reversed не перенесена) | 0x521500 | `FollowCamera::ProcessAimWeapon` (`FollowCameraAimWeapon.cpp`) |
| `CCamera::HandleCameraMotionForDuckingDuringAim`, `SetColVarsAimWeapon`, `Find3rdPersonQuickAimPitch`, `ResetDuckingSystem` | 0x50D090, 0x50CBF0, 0x50AD40, 0x50CEF0 | там же |
| `CHud::DrawCrossHairs`, ветка свободного прицела (режимы 53/55/65) | 0x58E020 | `Hud::DrawCrossHairs` |
| `CPlayerPed::GetWeaponRadiusOnScreen` | 0x609CD0 | `WeaponRadiusOnScreen` (`WeaponFire.cpp`) |

Что делает камера (по exe): FOV плавно уходит к 50° у AK-47/M4 и 35° у винтовки (1°/шаг),
углы оси прицела берутся из `m_f3rdPersonCHairMultX/Y` (0.53, 0.4), `tan(FOV/2)` и
`CDraw::ms_fAspectRatio`; у оружия ближнего боя — сглаженные 20°/3° (`0.96^шаг`). Точка взгляда —
над педом на 0.5 м (+0.1 при зуме), сдвинута вправо по оси камеры на 0.2..0.3 м с поправкой
`1 − acos(dot)·2/π`. Мышь: `β += x·(−2.5)·FOV/80·m_fMouseAccelHorzntl`,
`α += y·4·FOV/80·m_fMouseAccelVertical` (вертикаль — своя чувствительность 0.0015, не
горизонтальная); стик — через скорости с `0.8^шаг`/`0.5^шаг`. Пределы тангажа и дистанция
`1 + 1.6·cos(α)` — из таблицы 0x8CC4C0 (4 строки: пешком, джетпак/байк, машина, ближний бой).
Камера поворачивает педа: `m_fCurrentRotation = m_fAimingRotation = курс − 0.05`,
`SetHeading(курс)` — кроме оружия «целится рукой» (пистолеты), если пед не присел; там же
`CPlayerPedData::m_fLookPitch`.

Особенности exe (порт повторяет):
- при сбросе (`ResetStatics`) с мышью α/β не трогаются — камера продолжает углы follow-камеры;
  с падом ставится β за педом и α по уклону земли (огнетушитель ещё −20°);
- ветка «доворот к курсу педа» (`0xB6EC44 == 0`) достижима пешком только до первого сброса;
  её же ветка с `0xB6EC44 == 1` каждый шаг пишет `0x8CC530 = −1001`;
- `Find3rdPersonQuickAimPitch` пишет в `CPlayerPedData` сущности `TheCamera.m_pTargetEntity`
  (0xB6F980), а не педа камеры;
- в режиме 53 `Using3rdPersonMouseCam` ложно, поэтому цель камеры всегда сглаживается как у пада.

Не перенесено (явно): пед в машине (типы прицела 1/2 и ветки `bInVehicle`), захват цели
(`m_pTargetedObject`: точка захвата 0xB70104, смена сторон 0xB700F8, смешение 0xB700F4),
`CTheScripts::fCameraHeadingStepWhenPlayerIsAttached`, ветка «правый вектор педа» при
`0x8CCE64 == 0` (байт данных всегда 1), `ImproveNearClip`. Прицел: только ветка свободного
прицела; снайперский/ракетный/от первого лица, маркер цели ближнего боя и скриптовый прицел — нет.

## Стрельба в хосте

- ПКМ = кнопка цели (правое плечо 1 в раскладке 0), ЛКМ = огонь (круг), колесо = смена
  оружия; все три — клавиши шага (`StepKeyList`), колесо больше не теряется между шагами.
- `CTaskSimplePlayerOnFoot::ProcessPlayerWeapon` (часть для огнестрельного оружия) и
  `CTaskSimpleUseGun` перенесены — раздел «Задача стрельбы» ниже. Каждый выстрел задачи:
  `CWeapon::Fire` (патроны, перезарядка, состояние) → `FireInstantHit` (ветка свободного прицела
  режима 53) с началом и дулом из `FireGun`, `m_nWeaponAccuracy` 95 у оружия с `CANAIM`, иначе
  100, отдачей `CPlayerPedData +0x2C` (`m_fAttackButtonCounter`, задача гасит её `0.96^шаг`).
- Линия проверяется по зданиям, объектам и дамми уровня (`CollisionWorld`), педов и машин в
  мире столкновений нет — по машине бутстрапа и по CJ пули не попадают.
- `CDraw::ms_fAspectRatio` = соотношение сторон окна Unreal (exe держит 4:3 и растягивает
  кадр; порт рисует без растяжения, поэтому луч прицела должен совпадать с нарисованным).
- Вспышка: `CPed::DoGunFlash` (задача вызывает его, когда оружие после `Fire` в состоянии
  FIRING) показывает кадр `gunflash` модели 2 шага; затухание `m_nWeaponGunflashAlpha` не перенесено.
- `DoBulletImpact` (урон, частицы, следы), урон педам и машинам, `CTaskSimpleFight`
  (ближний бой) — **не сделаны**, следующий шаг ветки.
- Прицел: квадранты `siteM16` в точке `(ширина·0.53, высота·0.4)`; точность x87 для HUD взята
  как в остальном `Hud.cpp` (умножения растяжения в double), с exe не сравнивалась.

## Проверка (прицел)

- `aim_camera_executable_comparison` (`-DSA_WEAPON_EXE`): `tools/prepare_aim_camera_oracle.py`
  исполняет в Unicorn настоящий `CCam::Process` в режиме 53 с `Process_AimWeapon`,
  `ResetDuckingSystem`, `HandleCameraMotionForDuckingDuringAim`, `CameraColDetAndReact`,
  `Find3rdPersonQuickAimPitch`, запросами `CPad`, CRT `tan/acos/asin/pow` (заглушки: инфо
  оружия, `IsTypeMelee`, задача драки, стрижка, `UpdateRpHAnim`, `SetHeading`/`UpdateRW` —
  записываются). 4000 случайных сцен + 30 последовательностей по 120 шагов (сброс при входе,
  мышь/стик, ходьба, присед): **0 расхождений** в состоянии камеры, статике функции, курсе,
  `SetHeading` и `m_fLookPitch`. Покрыты все достижимые пешком ветви; непокрытые — ветки
  машины/захвата/скрипта (не перенесены) и невозможные пешком (тангаж за пределом, взгляд
  назад). Там же 500 сцен `GetWeaponRadiusOnScreen`: **0 расхождений**.
  Рефакторинг `ProcessFrame` проверен прежним `follow_camera_executable_comparison`
  (10000 кадров, 0 расхождений).
- UE: игровая цель собирается. Offscreen-захват (`-SaWeapons=30:300,22:100 -SaWeaponSlot=5
  -SaPedAim -SaPedFire`, exe подложен в копию пакета p4 `build/package-weapons`): режим 53
  включается на 2-м шаге, AK-47 стреляет раз в ~133 мс (4 шага), после 30-го выстрела —
  пауза перезарядки ~1 с, пули попадают в здание в ~55 м; на кадре — камера над правым плечом,
  прицел из четырёх четвертей, иконка AK и патроны `210-28` на HUD.
- Не проверено: живой ввод мышью (только `-SaPedAim/-SaPedFire`), прицел на 30 и 300+ FPS,
  совпадение точки попадания с прицелом на кадре. (Описанный здесь прогон шёл на замене задачи
  стрельбы; настоящая задача — раздел «Задача стрельбы» в конце.)

## Урон: попадание пули и урон машине

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CWeapon::DoBulletImpact` | 0x73B550 | `DoBulletImpact` (`BulletImpact.h/.cpp`) |
| `CVehicle::InflictDamage`, `CanVehicleBeDamaged`, `CPhysical::CanPhysicalBeDamaged` | 0x6D7C90, 0x6D1280, 0x5448B0 | `InflictVehicleDamage`, `CanPhysicalBeDamaged` (`VehicleDamage.h/.cpp`) |

Обе функции отдают вызовы во внешние системы по порядку (`ImpactCallRecord` / `VehicleDamageEvents`),
хост их исполняет. Особенности exe (порт повторяет, gta-reversed местами иначе):
- объект с `m_nColDamageEffect < 200` после сдвига пулей **всё равно** получает
  `ObjectDamage(50)`; сила сдвига `−2`, при флагах `0xA0` — `−0.2` (замена, не умножение);
- кровь в голову — 32 при `health < 0` (не `<= 0`); освещённость эффекта попадания — по
  `lightingB` точки столкновения;
- статистика попаданий (`0x80`, `UpdateStatsWhenWeaponHit`) — только при
  `(стрелок-игрок && жертва != стрелок) || статус стрелка == PLAYER`; внутри проверки для машины
  вызывается `BurstTyre` (побочный эффект проверки, как в exe);
- `InflictDamage`: таймер взрыва `(rand & 0x7FF) + 1000`; урон своей машине игрока пропускается,
  если флаг «огонь/взрыв/пуля» и здоровье < 250; полный прогресс игры (`>= 100 %`) — половина урона;
  вертолёты/самолёты — 40 % от всего, кроме взрывчатки; двигатель (`SetEngineStatus(225)`) при
  переходе ниже 250 — только у автомобилей; отсутствующий стрелок равен отсутствующему игроку
  (сравнение указателей).

Хост: линия выстрела проверяет ещё и модель столкновения машины бутстрапа (список машин
`CWorld` с ближайшим попаданием как пределом); попадание → `DoBulletImpact` → `InflictDamage` по
здоровью физики машины. В офскрин-прогоне (`-SaVehicle=greenwoo -SaVehicleAt=2486,-1684.7,90
-SaPedCameraPitch=-1 -SaPedAim -SaPedFire`, AK-47): 72 попадания, по 30 (строка навыка poor),
двигатель «горит» с 220, `BlowUpCar` на 0. **Не перенесено** (только отмечается в логе):
пожар/взрыв машины, модель повреждений и `ApplyForce`, `BurstTyre`, `CObject::ObjectDamage`,
эффекты, звуки, следы пуль, стёкла. Поля объектов (`object.dat`: эффект урона, режимы разрушения)
в мире столкновений хоста нет — объекты считаются простыми (эффект 0, не статичные).
`-SaPedCameraPitch=n` — отсчёты мыши по y на каждый шаг первой секунды (захваты; вниз — минус).

Проверка: `vehicle_damage_executable_comparison` (`tools/prepare_vehicle_damage_oracle.py`:
настоящая `InflictDamage` с `CanVehicleBeDamaged`, `CanPhysicalBeDamaged`, `IsPlayer`,
матрицей газового бака в Unicorn) — 6000 сцен, **0 расхождений** (взрывы, проколы, события
пассажиров, преступления, розыск, таймер бомбы); `bullet_impact_executable_comparison`
(`tools/prepare_bullet_impact_oracle.py`: настоящая `DoBulletImpact`, заглушки записывают каждый
внешний вызов с аргументами) — 6000 сцен по всем жертвам (нет, здание, машина, пед, объект,
захваченная цель), **0 расхождений** в последовательности вызовов.

## Ближний бой — не сделан

`CTaskSimpleFight` в gta-reversed не реверснут вовсе (vtable 0x86D684, `ProcessPed` 0x629920,
`ControlFight` 0x61C5E0, удар/попадания 0x61D0B0 и функции 0x61A3xx..0x620E30), плюс
`CTaskSimpleFightingControl` и боевой ввод `CTaskSimplePlayerOnFoot`. Это отдельная задача
порядка нескольких тысяч инструкций с анимациями и оракулом; `melee.dat` уже загружается
(`MeleeData`). Урон педам от педов (`CWeapon::GenerateDamageEvent` 0x73A530 и ветви
`ComputeDamageResponse` для источника-педа) тоже не перенесён — в бутстрапе нет других педов.

## Урон педу от педа (раунд 3)

`ComputeDamageResponse` / `AffectsPed` теперь принимают педа-источник (`DamageSource::Ped`),
подробности — `docs/notes/ped-damage.ru.md`. Сверка: `ped_damage_executable_comparison`,
20 000 сцен с нападающим + прежние 20 000, 0 расхождений.

Не сделано и почему (карта для следующего шага):
- `CWeapon::GenerateDamageEvent` (0x73A530): конструктор калькулятора и `CEventDamage`, `AffectsPed`,
  `ComputeDamageResponse`, затем выбор анимации — `CEventDamage::ComputeDeathAnim` (0x4B3A60) или
  `ComputeDamageAnim` (0x4B3FC0), добавление ассоциации (0x4D4610 / 0x4D3AA0), событие в группу
  событий педа; отдельный крупный кусок без реверса в gta-reversed. Без него `DoBulletImpact`
  в хосте по педам не стреляет (в бутстрапе других педов и нет).
- Реакция на событие урона (`CEventHandler` → падение/подъём, анимации попадания, смерть) — ждёт
  `GenerateDamageEvent` и ИИ педов.
- Ближний бой: `CTaskSimpleFight` не реверснут в gta-reversed (vtable 0x86D684: `ProcessPed`
  0x629920, `MakeAbortable` 0x6239F0; `ControlFight` 0x61C5E0; удар и попадания — функции
  0x61A390..0x620E30, в т.ч. 0x61D0B0), плюс `CTaskSimpleFightingControl` и боевой ввод
  `CTaskSimplePlayerOnFoot`. `melee.dat` загружается (`MeleeData`), урон удара пойдёт через
  `GenerateDamageEvent`, т. е. порядок: GenerateDamageEvent → анимации урона → CTaskSimpleFight.

## Анимации урона и смерти (раунд 4)

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CEventDamage::ComputeDeathAnim` | 0x4B3A60 | `ComputeDeathAnim` (`DamageAnim.h/.cpp`) |
| `CEventDamage::ComputeDamageAnim` | 0x4B3FC0 | `ComputeDamageAnim` |

Особенности exe (порт повторяет): ближний бой при смерти — сначала выбор нокаута по направлению,
потом множитель силы (адреналин ×5, иначе `GetFatAndMuscleModifier(4)`), мега-удар ×20 через
врезку кода 0x406365; переехал/сбит — по части тела 5/6 выбор стороны падения; порог здоровья
для сбивания кулаком — 15 и у игрока-источника тоже 15 (`10·0.5 + 10`); `rand & 0xFFFF` и
`GetRandomNumberInRange` для повторного выбора анимации части тела (левая рука —
`0xAB − ftol(r·(1/32768)·−3)`); задержка анимации попадания игрока —
`ftol(float(время) + 1500/2500)` с округлением суммы до float; позиция отсутствующего источника
— нули (exe читает нулевую страницу). Сверка: `damage_anim_executable_comparison`
(`tools/prepare_damage_anim_oracle.py`), 20 000 сцен, **0 расхождений**, все варианты анимаций,
сбивания, толчки, повторные выборы и таймеры игрока встречаются.

Не сделано (порядок): `CEventHandler::ComputeDamageResponse` (0x4C0170, ~800 инструкций,
≈40 вызовов: `CTaskComplexDie`, `CTaskComplexFallAndGetUp`, `CTaskSimpleBeHit`, удушье,
стелс-убийство, сбивание с байка, `CTaskComplexFallToDeath::CalcFall`, реакция по характеру),
затем `CWeapon::GenerateDamageEvent` (0x73A530) целиком и `CTaskSimpleFight`. В хосте ответ на урон
пока показать не на ком: педы улиц из main стоят в позе привязки без анимаций и физики.

## Задача стрельбы: CTaskSimpleUseGun (ветка `agent/use-gun`)

Замены «выстрел раз в интервал, пока держится кнопка» больше нет: игрок стреляет настоящей задачей
`CTaskSimpleUseGun` (vtable 0x86D724, 0x3C байта), которую запускает и которой командует часть
`CTaskSimplePlayerOnFoot::ProcessPlayerWeapon` для огнестрельного оружия. Всё перенесено с
дизассемблера exe; `ProcessPed` в gta-reversed не реверснут вовсе.

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CTaskSimpleUseGun` конструктор, деструктор | 0x61DE60, 0x61DF30 | `UseGunTask` (`UseGun.h/.cpp`) |
| `ProcessPed` | 0x62A380 | `UseGunTask::ProcessPed` |
| `StartAnim`, `SetMoveAnim`, `RemoveStanceAnims` | 0x624F30, 0x61E3F0, 0x61E8E0 | там же (закрытые методы) |
| `AimGun`, `FireGun`, `SetPedPosition` | 0x61ED10, 0x61EB10, 0x624ED0 | там же |
| `MakeAbortable`, `ControlGun`, `ControlGunMove`, `PlayerPassiveControlGun`, `StartCountDown`, `ClearAnim`, `AbortIK`, `FinishGunAnimCB` | 0x624E30, 0x61E040, 0x61E0C0, 0x61E0A0, 0x61E160, 0x61E190, 0x61DFA0, 0x61F3A0 | там же |
| `CPedIK::PointGunInDirection`, `MoveLimb` (обе), `RotateTorsoForArm` | 0x5FDC00, 0x5FDA60, 0x5FDB60, 0x5FDF90 | `PointGunInDirection`, `MoveLimb`, `MoveLimbBlended`, `RotateTorsoForArm` (`UseGun.cpp`) |
| `RtQuatRotate` (rwCOMBINEPOSTCONCAT) | 0x7EB7C0 | `RtQuatRotatePostConcat` |
| `CTaskSimplePlayerOnFoot::ProcessPlayerWeapon`, ветки оружия `INSTANT_HIT` и `AREA_EFFECT` | 0x6859A0 | `ProcessPlayerGun` |
| `PlayerControlZeldaWeapon` (один игрок, без привязки) | 0x687C20 | хост, `UpdatePed` |
| `IKChain_c::Init`, `SetupBones`, `Update`, `MoveBonesToTarget`, `IsFacingTarget` | 0x618370, 0x617CA0, 0x6184B0, 0x6178B0, 0x617E60 | `IkChain` (`IkChain.h/.cpp`) |
| `BoneNode_c::Init`, `InitLimits`, `QuatToEuler`, `EulerToQuat`, `Limit`, `CalcWldMat`, `BlendKeyframe` | 0x6177B0, 0x617490, 0x617080, 0x6171F0, 0x617650, 0x616CD0, 0x616E30 | `IkBoneNode`, `IkQuatToEuler`, `IkEulerToQuat`, `IkBlendKeyframe` |
| `CTaskSimpleIKChain::ProcessPed`, `BlendOut`; `CTaskSimpleIKPointArm` конструктор, `CreateIKChain`, `UpdatePointArmInfo` | 0x633C80, 0x633C40, 0x634150, 0x6342F0, 0x634370 | `IkPointArmTask` |
| `RtQuatConvertFromMatrix`, `RtQuatTransformVectors`, `RtQuatSetupSlerpCache` + `RtQuatSlerp`, `RwMatrixMultiply` (обычная 0x7F12F0), `RwV3dTransformVector/Point`, `RwSqrt` | 0x7EB5C0, 0x7EBBB0, 0x7EC220, 0x7F18B0, 0x7ED880, 0x7ED730, 0x7EDB30 | `IkChain.cpp`, `RwSqrt` (`ClothesBuilder`) |
| `IKChainManager_c::PointArm`, `IsArmPointing`, `AbortPointArm`, `IsFacingTarget`; `CTaskSimpleIKManager::ProcessPed` | 0x618B60, 0x6182B0, 0x6182F0, 0x618330, 0x6338E0 | хост (`FSaPedGunHost`, `ProcessPedArmTasks`, `UpdatePedArmChains`) |

### Как это работает (по exe)

- Команды `eGunCommand`: −1 нет, 0 none, 1 aim, 2 fire, 3 fire burst, 4 reload, 5 pistol whip, 6 end
  leisure, 7 end now. `ControlGun` поднимает `m_NextCmd` до большей; `ProcessPed` в конце кадра
  сбрасывает её (кроме reload после fire) и `m_IsInControl`. Без команд 255 кадров задача живёт,
  затем кончается; игрок завершает её раньше через `PlayerPassiveControlGun` (end leisure).
- Группа анимаций — `CWeaponInfo::m_dwAnimGroup` строки навыка. `StartAnim` смешивает (8.0)
  клип 0xE0 fire (0xE1 при приседе с флагом `CROUCHFIRE`), 0xE2/0xE3 reload, для удара пистолетом —
  клип 0xD6/0xD7 группы `m_aComboData[12]`. Клип стоит на `m_fAnimLoopStart` при aim и идёт между
  `LoopStart` и `LoopEnd` при fire; выстрел — кадр, когда время перешло `m_fAnimLoopFire`
  (у `TWINPISTOL` второй — `(End − Start)/2 + Fire`, левая рука), у `CONTINUOUSFIRE` — каждый кадр
  петли. Выстрел только помечается (`+0xD`, бит 0 правая, бит 1 левая) и делается в
  `SetPedPosition` после обновления матриц костей: `FireGun` берёт позицию кисти (24 / 34),
  `origin.z = (0.15 + fireOffset.z) + hand.z`, дуло — `m_vecFireOffset` в матрице кисти, зовёт
  `CWeapon::Fire`, и если оружие осталось FIRING — `DoGunFlash(250, рука)`.
- `SetMoveAnim`: оружие без `AIMWITHARM` стоит в `GUN_STAND` (0x31) и ходит клипами `GUNMOVE_*`
  (0x32..0x35) по вектору `ControlGunMove` (шаг `0.07·timeStep` на ось), скорость клипа
  `m_fMoveSpeed·|вектор|`; с `AIMWITHARM` остаётся обычная походка (idle группы педа, у банд и
  копов `GANG_GUNSTAND`).
  Ветка «стоим» (`|x| + |y| < 0.1`) обнуляет вектор, поэтому в exe пед трогается, только если
  один шаг `0.07·timeStep` ≥ 0.1 (FPS ≤ ~35); выше этого FPS стоковый exe так не стрейфит
  (сверка с трассой — `docs/notes/trace-parity.ru.md`, «Стрейф в прицеле»). Порт идёт шагами
  30 Гц (timeStep 50/30) и в обычной игре этого не замечает.
- `AimGun`: оружие с `AIMWITHARM` (не в приседе) ставит `CPedIK::bUseArm` и наводит руку цепочкой IK
  (`PointArm` правой, у `TWINPISTOL` и левой) на точку `Find3rdPersonCamTargetVector(20 м)` при
  свободном прицеле (режимы 53 и 65), иначе на `m_TargetPos` или на точку «2 м по оси y кости
  плеча»; `RotateTorsoForArm` доворачивает шею и корпус, когда цель левее 45° или правее 60°.
  Остальное оружие ставит `bEverythingUsed` и крутит корпус: игрок —
  `PointGunInDirection(m_fCurrentRotation, m_fLookPitch, false, blend клипа)`.
- `m_SkipAim` (+0xE) считается только при `bUseArm`: цель за пределами +115° / −130° от курса
  (у мёртвой цели-педа пределы на 40° уже и ещё проверка «ниже −0.8 по оси up») или правая рука
  упёрта (`bRightArmBlocked` без приседа). Тогда `AimGun` не зовётся, а `FireInstantHit` идёт по
  матрице кисти; HUD не рисует прицел.
- IK руки: `CTaskSimpleIKPointArm` держит цепочку кисть → предплечье → плечо → ключица с опорой на
  шею (BONE_NECK); вес растёт к 1 за `blendTime` мс (`blend += (target − blend)·min(1, шаг / (время
  до цели − шаг))`), `IKChain_c::Update` каждый кадр считает матрицы цепочки от опоры, для каждой
  кости от кисти вверх поворачивает её на `speed·acos(dot)·m_Speed` вокруг `cross(к кисти, к
  цели)`, переведённого в оси родителя, зажимает углы Эйлера таблицей `ms_boneInfos` (0x8D26D0:
  ключица и кисть заперты, плечо и предплечье ходят) и слерпом RenderWare вмешивает результат в
  ключ анимации.

### Где exe расходится с gta-reversed (порт следует exe)

- `FireGun`: ветка с костями идёт, когда `bCalledPreRender` **установлен**; `IsFacingTarget`
  спрашивается, только когда `bUseArm` установлен (в gta-reversed оба условия перевёрнуты).
- `AimGun`: точка цели-педа берётся по `m_nTargetBone` / `m_vecTargetBoneOffset` из
  `CPlayerPedData` **стрелка**; пед без данных игрока целится по `CPed +0x73C`, а не по
  `m_fCurrentRotation`; ветка «своё плечо» передаёт сущностью самого педа.
- `ProcessPed`, упёртая рука: клипу ставится флаг 4 (`BLEND_AUTO_REMOVE`), не «заморозить кадр».
- `RemoveStanceAnims`: после смешивания ходьбы функция возвращается, idle не смешивается.
- `StartAnim`: fire-клип смешивается с дельтой 8.0; reload без оставшихся `m_BurstShots` сбрасывает
  команду в none.
- `ProcessPlayerWeapon`, кнопка огня: во время перезарядки команда aim даётся, только если
  зажата кнопка цели, есть цель или уже свободный прицел; иначе блок пропускается.
- `CTaskSimpleIKPointArm`: смещение кисти `(0.05, 0, 0)`, не `(0, 0.05, 0)`.
- `CTaskSimpleIKChain::ProcessPed`: цепочка удаляется при `m_Duration != −1 && время > m_EndTime`.
- `BoneNode_c::EulerToQuat` делит на сумму квадратов (без корня); `QuatToEuler` — `atan2` с делением
  на `sqrt(1 − s²)`.
- `IKChain_c::IsFacingTarget`: направление на цель считается от позиции кисти (`m_OffsetPosWS −
  позиция корневой кости`), скалярное произведение с осью кисти ≥ 0.95 и вес > 0.98.
- `RotateTorsoForArm`: левый доворот — `diff − 45°`, не больше 45°; правый — `diff + 60°`, не меньше
  −20°; с шеей (байт 0x8D2354 = 1) угол делится пополам между шеей и корпусом.

### Хост

- Порядок шага педа — как в exe: `SetMoveState(STILL)`, управление (`PlayerControlZelda`, а при
  задаче с оружием без `AIMWITHARM` — `PlayerControlZeldaWeapon` → `ControlGunMove`),
  `ProcessPlayerGun`, `ProcessPed` задачи (вторичный слот атаки), задачи IK рук, поворот курса и
  энергия бега; после физики — `IKChainManager::Update` (цепочки рук по матрицам кадров клампа),
  снимок позы, затем `SetPedPosition` (выстрелы по костям новой позы).
- Блок анимаций оружия (`python`, `colt45`, `rifle`, `shotgun`, …) читается из
  `content/anims/<блок>.glb`, когда задача впервые нужна (в exe его грузит стриминг вместе с моделью).
- Камера режима 53 включается, когда `ProcessPlayerGun` просит `SetNewPlayerWeaponMode(53)`;
  `m_bFreeAiming` — бит 3 `m_nPlayerFlags`; `m_fLookPitch` приходит из `Process_AimWeapon`.
  Получили настоящие значения: `WeaponOwner::hasTaskUseGun` и клип перезарядки, `PlayerControlInputs::
  taskUseGun`, `FollowCameraPed::useGunTurnsWithWalkStick`, `ShotShooter::useGunSkipAim` с матрицей
  кисти, `Hud` `useGunSkipAim`, входы `ProcessWeaponSwitch`, отдача = `m_fAttackButtonCounter`.
- `-SaPedSideCamera=<м>` рисует кадр сбоку от педа (только отрисовка), для проверки позы.
- Звук: события `CWeapon::Fire` (0x91 после выстрела) и `CWeapon::Update` (0x92 / 0x93 по времени
  клипа перезарядки) уходят в `FSaAudio::PlayerWeaponAudio` — `CAEPedWeaponAudioEntity::AddAudioEvent`
  (0x4E69F0): безоружный слот молчит, 0x91 зовёт `CAEWeaponAudioEntity::WeaponFire(тип активного
  оружия, пед, событие)` общего `AudioEngine::Weapons()` (стрелок — педальный источник игрока).
  В логе на каждое событие строка `Weapons: audio event 0x91 of <оружие>, gun sounds requested`.
  Бензопила и стелс-убийство в ядре не перенесены.
- Звук перезарядки: 0x92 / 0x93 зовут `CAEWeaponAudioEntity::WeaponReload` (0x503690) —
  `AudioPlanWeaponReload` + `AudioWeaponEntity::WeaponReload` (`AudioEntities.h/.cpp`). События
  приходят из `CWeapon::Update` в состоянии RELOADING, поэтому звук одинаков для перезарядки по
  пустой обойме и для любой другой (смена оружия, команда reload задачи): первый звук — когда клип
  перезарядки проходит `RLoadA` мс, второй — `RLoadB` (`weapon.dat`, для приседа свои; без клипа — по
  таймеру от начала перезарядки). Что делает функция:
  - без педа — ничего; банк 143 в слоте 5 не загружен — просит загрузку (если не играет мелодия
    загрузки) и молчит;
  - звук банка оружия по таблице 0x503838 (типы 22..34), первый / второй:
    пистолет и с глушителем 55 / 66, Desert Eagle 55 / 51, дробовик и боевой дробовик 71 / 72,
    обрез 69 / 70, Micro Uzi, MP5 и Tec-9 84 / 85, AK-47 и M4 31 / 32, снайперская 55 / 32,
    охотничья винтовка — только первый, звук 32, на 6 дБ тише; у остальных типов звука нет;
  - громкость — строка события в `EventVol.dat` (своя у 0x92 и 0x93) плюс смещение; спад 0.66,
    скорость 1.0 без разброса частоты, доплер 1.0, флаг 0x80 (звук живёт, пока жив пед), звук
    привязан к педу и начинается в его позиции.
  В логе на каждое событие строка `Weapons: reload sound 0x92 of <оружие>: bank slot 5 sound 31 at
  <n> dB requested` (или причина молчания). Сценарий `gun-reload` в `tools/scenarios.json`.

### Проверка

- `use_gun_executable_comparison` (`-DSA_USE_GUN_EXE=<gta_sa.exe>`; без опции тест не создаётся):
  `tools/prepare_use_gun_oracle.py` исполняет в Unicorn настоящие функции задачи поверх настоящих
  `CAnimManager` (`CreateAnimAssocGroups`, `BlendAnimation`, `AddAnimation`) и
  `RpAnimBlendClumpUpdateAnimations`; клипы — имена стоковых определений с выдуманной длиной и
  одной корневой дорожкой, `CWeaponInfo` — выдуманные строки в таблице 0xC8AAB8, пед — блок
  памяти. Заменены и записываются: менеджер цепочек IK в сценах задачи, `Say`, позиции костей,
  `CWeapon::Fire`, `DoGunFlash`, навык, задача приседа, пад, удар пистолетом (`CTaskSimpleFight`).
  Нужен только exe.
  - 400 сцен задачи, 50 904 кадра, 215 760 вызовов (update, ControlGun, ControlGunMove, passive,
    countdown, abort, clear, ProcessPed, SetPedPosition): состояние задачи, поля педа, все ассоциации
    клампа с обратными вызовами и запись внешних вызовов — **0 расхождений**.
  - 3000 случаев `PointGunInDirection`, 3000 `RotateTorsoForArm`, по 2000 `QuatToEuler` /
    `EulerToQuat`, `Limit` и `BlendKeyframe` (с вырожденными кватернионами) — **0 расхождений**.
  - 600 цепочек руки (`CTaskSimpleIKPointArm` + `IKChain_c`, 9903 кадра: цель в мире, сущность с
    матрицей, кость сущности, смена цели, `BlendOut`): поля задачи, ориентации и позиции костей,
    ключи анимации, `IsFacingTarget`, `m_OffsetPosWS` — **0 расхождений**. Один кадр из набора не
    сравнивается: `acos` CRT от скалярного произведения чуть ниже −1 уходит в обработчик ошибки
    области через ОС (порт возвращает NaN, как и для x87 без обработчика).
  - Покрытие инструкций exe (трассировка блоков): не исполнены только ветки «у педа нет матрицы»,
    пролог `StartAnim` с живым клипом (из `ProcessPed` недостижим), зажим до 1 в `SetMoveAnim`,
    отказы `IKChain_c::Init`, `m_Duration == −1` и пропавшая сущность цели, мёртвые ветки слерпа.
- `use_gun_behavior`: M4 на выдуманных клипах — кнопка цели создаёт задачу и просит камеру 53, огонь
  стреляет раз за петлю, корпус наводится каждый кадр, отпускание кнопок завершает задачу.
- UE: `SaUnreal Win64 Development` собирается. Без окна (`-RenderOffscreen`, пакет main с новым exe,
  `-SaNoScripts -SaPedAt=2488.5,-1667,90 -SaPedAim -SaPedFire`): M4 (`-SaWeapons=31:150
  -SaWeaponSlot=5`) — стойка `GUN_STAND`, ствол горизонтально в сторону прицела (у нового CJ навык
  poor, группа `riflebad`: клип `RIFLE_fire_poor`, стрельба от бедра), выстрел раз в 4 шага, вспышка
  у дула, после 50 патронов команда reload; с `-SaPedCameraPitch=-6` корпус наклоняется, ствол
  следует прицелу. Пистолет (22) — рука вытянута к прицелу цепочкой IK (без неё клип `colt45_fire`
  держит пистолет стволом вверх у головы), вспышка у дула, 13 выстрелов за 4 с. Дробовик (25) —
  ствол к прицелу, отдача вверх, 5 выстрелов за 4 с.

- Звук без окна (`-SaAudioLog -SaAudioWav=<файл>`): M4 — 31 выстрел, 31 событие 0x91, микс
  поднимается с −45 до −13.6 dBFS RMS (25–36 звуков); пистолет — 12 выстрелов, 12 событий,
  −18.5 dBFS. На слух не проверялось.
- Звук перезарядки: `weapon_audio_executable_comparison` (`-DSA_WEAPON_AUDIO_EXE=<gta_sa.exe>`; без
  опции тест пропускается). `tools/prepare_weapon_audio_oracle.py` исполняет в Unicorn настоящую
  `WeaponReload` (0x503690) для типов 0..46, событий 0x92, 0x93, 0x91, 0x9C, без педа / с педом с
  матрицей / без матрицы, с загруженным и незагруженным банком, с мелодией загрузки и без, с тремя
  таблицами громкости событий; записываются вызовы `IsSoundBankLoaded`, `LoadSoundBank`,
  `IsLoadingTuneActive`, 14 аргументов `CAESound::Initialise`, `RegisterWithPhysicalEntity`,
  `RequestNewSound`. 6768 случаев, 588 звуков, 1128 запросов банка — **0 расхождений** побитово.
  `tools/mutation_check.py` с `tests/data/weapon_audio_mutations.json`: 20 из 20 поломок пойманы.
  Оракул сверяет решение (`AudioPlanWeaponReload`); то, что звук привязан к педу и стартует в его
  позиции, проверено в exe самим оракулом, а в порте это две строки `AudioWeaponEntity::WeaponReload`
  без сравнения. `SaUnreal Win64 Development` собирается. В игре не запускалось: моменты звука
  относительно клипа, сценарий `gun-reload` и звучание на слух не проверены.

### Не перенесено (явно)

- Захват цели: `m_pTargetedObject`, `FindWeaponLockOnTarget`, `Compute3rdPersonMouseTarget`
  (цель под прицелом мыши), `PlayerHasJustAttackedSomeone`, события `CEventGunAimedAt`, взгляд на
  цель из `ProcessPlayerWeapon`. Ветки задачи с сущностью-целью перенесены и сверены, но хост цели
  не даёт; `CPedIK::PointGunAtPosition` (0x5FDE20) — только вызов хосту.
- Цепочка взгляда (`CTaskSimpleIKLookAt`, `IKChainManager_c::LookAt` / `AbortLookAt`): вызовы
  задачи принимаются и ничего не делают — голова CJ не поворачивается к прицелу.
- Стрельба из машины и drive-by, оружие от первого лица (снайперская винтовка, ракетницы,
  камера: `MODE_SNIPER` и др.), метание (`CTaskSimpleThrowProjectile`), очки, детонатор.
- Ближний бой: `CTaskSimpleFight`, стелс-убийство; удар пистолетом доходит до проверки попадания
  (0x6240B0) и отдаётся хосту пустым вызовом; `RequirePistolWhip` (0x61E200) всегда ложь — педов рядом нет.
- Остальное в `CAEWeaponAudioEntity` (не мелочь: у каждого свои петли, состояние и банки, и у порта
  нет самих механик): `Terminate` 0x503480, `Reset` 0x503490 (в порте без полей минигана и
  бензопилы), `PlayGoggleSound` 0x503500, `ReportChainsawEvent` 0x503910, `ReportStealthKill`
  0x503B20, `PlayCameraSound` 0x5046F0, `PlayMiniGunFireSounds` 0x5047C0, `PlayMiniGunStopSound`
  0x504960, `PlayChainsawStopSound` 0x504AA0; в `WeaponFire` — огнестрельные типы, детонатор и
  оружие с областью поражения (огнемёт, баллончик, огнетушитель и холостая петля огнемёта —
  `area-effect.ru.md`, «Звук»). `CAEGlobalWeaponAudioEntity::AddAudioEvent` (0x4DFAA0,
  перезарядка оружия не у педа) хостом не вызывается.
- `FireAreaEffect` (огнемёт, баллончик, огнетушитель): задача целится и «стреляет», путь выстрела пуст.
- Присед: `CTaskSimpleDuck` не подключён, ветки приседа задачи сверены, но в игре недостижимы;
  `bRightArmBlocked` / `bLeftArmBlocked` теперь считаются (баг 250, ниже «Упор рук»).
- `IKChainManager_c::CanAccept`: проверки «пед на экране» и дальности до камеры не считаются
  (игрок рядом с камерой всегда); `m_nWeaponGunflashAlpha` не затухает; `CPed::Say` задачи.
- Не проверено: живой ввод мышью и клавишами (только `-SaPedAim/-SaPedFire`), отпускание кнопок в
  игре (только в `use_gun_behavior`), ходьба с оружием (`GUNMOVE_*`) на кадрах, пистолеты «по-македонски»
  (`TWINPISTOL`, навык pro) в игре, совпадение позы с оригиналом кадр в кадр.

## Урон машинам и педам от выстрелов (баги 26, 27)

Причина багов: линия выстрела (`FShotWorld`) проверяла мир столкновений уровня и одну машину
бутстрапа. Машин трафика и педов в ней не было, поэтому пули проходили сквозь них. Попадание в педа
в `BulletImpactOfShot` не разбиралось, а `CWeapon::GenerateDamageEvent` в ядре не было.

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CWeapon::GenerateDamageEvent` | 0x73A530 | `GenerateDamageEvent` (`DamageEvent.h/.cpp`) |

Особенности exe (порт повторяет):
- пинок трупа: здоровье `<= 0` (константа 0x858B50 = 0.0), кровь и «добивание» включены, простейшая
  задача — `TASK_SIMPLE_DEAD` (0xDA): `BlendAnimation(0, FLOOR_HIT_F/FLOOR_HIT по ассоциации с
  флагом 0x800, 8.0)`, `SetCurrentTime(0)`, флаги `(f & ~8) | 1`; событие не создаётся;
- мёртвый (`!IsAlive`) — возврат true без события; `!AffectsPed` — false;
- клип урона/смерти считается здесь только для `GetWeaponInfo(тип, 1)->m_nWeaponFire == 0` или
  падения (0x36) на объект, и только пешему. Exe не проверяет, что тип — оружие: у взрыва, падения,
  машин строка weapon.dat нулевая (melee), и для них клип тоже выбирается (gta-reversed с
  исправлениями — нет). Смерть — при здоровье `<= 0` после ответа. Клипы 28..31 — частичные
  (взять или добавить ассоциацию, blendAmount 0), 191 — ничего, 192 — возврат false, но событие
  всё равно добавляется;
- бит «стелс» (+0x25 бит 4) — источник-пед с активной задачей 0x403 или тип 0x17 (пистолет с
  глушителем); бит 3 конструктор ставит всегда;
- живой пед в машине с активной задачей 0x3FE события не получает.

Хост (`SaBootstrapShotDamage.cpp`): списки машин и педов для `ProcessLineOfSight` — все машины мира
педов (`PedVehicleEntities`: бутстрап, трафик, машины скриптов; машина игрока, если он в ней,
пропускается) и сферы костей каждого пешехода (`MakeFightPedHitModel`, двенадцать сфер
`AnimatePedColModelSkinnedWorld`, часть тела — из сферы). Ближайшее попадание по всем спискам
выбирается так же, как в exe; обход секторов не повторяется. Попадание в машину:
`DoBulletImpact` → `ShootVehicle` (`CVehicle::InflictDamage` → пожар двигателя → `BlowUpCar` и взрыв,
как раньше для машины бутстрапа). Попадание в педа: `DoBulletImpact` → `GenerateDamageEvent` →
`AffectsPed`, `ComputeDamageResponse`, событие в группу педа (`AddDamageEvent` с угрозой «игрок»).
Смерть, клип и тело дальше дают уже существующие `CEventHandler::ComputeDamageResponse` →
`CTaskComplexDie` → `CTaskSimpleDie` пешеходов, без рэгдолла. Лог: `Shot damage: ped …`.

Отклонения и что не перенесено:
- сферы педа считаются сразу в мировых координатах и проверяются с единичной матрицей; exe
  проверяет локальную модель `AnimatePedColModelSkinned` в матрице педа (округление может отличаться);
- проверяются все пешеходы с физикой, в том числе мёртвые (exe — с `bUsesCollision`, прикреплённые
  и, при `bIncludeDeadPeds`, мёртвые); `bIncludeBikers`, шины (`SetUpWheelColModel`) и
  `CheckForShootingVehicleOccupant` не перенесены;
- `CCrime::ReportCrime(CRIME_DAMAGED_PED)` не перенесён; `m_bFreeAiming` игрока — «режим камеры 53»
  (захвата цели нет); `CLocalisation::Blood/KickingWhenDown` — true (сборка US);
- `TASK_SIMPLE_DEAD` в порте пешеходов нет, поэтому пинка трупа в игре не бывает: выстрел по
  мёртвому возвращает true без события, как в exe для `!IsAlive`.
- В `FireInstantHit` проверка «попала в сущность» теперь `id != -1` (раньше `id >= 0`): у педов
  хоста отрицательные id.

Проверка: `damage_event_executable_comparison` (`tools/prepare_damage_event_oracle.py`: настоящие
`GenerateDamageEvent`, конструкторы калькулятора и `CEventDamage` и деструктор события в Unicorn,
остальное — заглушки с записью вызовов) — 20 000 сцен, **0 расхождений** (1105 клипов смерти,
1603 пинка, 663 добавленных частичных клипа, 11 659 событий). `tools/mutation_check.py` с
`tests/data/damage_event_mutations.json`: 16 из 16 поломок пойманы. `weapon_fire`,
`bullet_impact` — без изменений, проходят. Сценарии `shoot-ped` и `shoot-car` (`tools/scenarios.json`).

Без окна (`tools/run_scenarios.ps1 -Only shoot`; свой `SaUnreal.exe` + cooked-контент пакета
основного чекаута; оба сценария прошли):
- `shoot-ped`: пешеход -1000 в 4 м, AK47 — пуля в голову (часть 9) при свободном прицеливании
  убивает с одного выстрела (правило exe для игрока-источника), здоровье 100 → 0, `CTaskComplexDie`
  (0xD9), следующий выстрел по телу — «no event» (`!IsAlive`), «dead at» после клипа смерти; тело
  остаётся лежать.
- `shoot-car`: Greenwood в 7.7 м, 95 попаданий по 30, пожар двигателя, через ~5 с `BlowUpCar`,
  взрыв типа 4.
Не проверено: машины трафика и пешеходы улиц в живой игре (путь тот же — список `PedVehicleEntities`
и все пешеходы с физикой, — но сценарий бьёт по машине бутстрапа и тестовому педу), кадр смерти
на экране, частицы и звуки попаданий.

## Оружие при посадке в машину и выходе (баг 178, ветка `agent/drive-weapon`)

Адреса: `CPed::RemoveWeaponWhenEnteringVehicle` 0x5E6370, `CPed::ReplaceWeaponWhenExitingVehicle`
0x5E6490. Порт: `sa::PedWeapons::RemoveWeaponWhenEnteringVehicle` / `ReplaceWeaponWhenExitingVehicle`,
поле `savedWeapon` (`CPed::m_nSavedWeapon`, +0x70C, по умолчанию 55 = `WEAPONTYPE_UNIDENTIFIED`).

Как в exe:

- Флага «drive-by» в `CWeaponInfo` нет: функция сравнивает типы в слотах с константами.
- При входе ставится бит 0x800 `CPlayerPedData::m_nPlayerFlags` (`m_bInVehicleDontAllowWeaponChange`);
  `ProcessWeaponSwitch` с этим битом не листает оружие. При выходе бит снимается.
- Если `m_nSavedWeapon` уже задан — выход. Игрок (тип педа 0/1) с `CPlayerInfo::m_bCanDoDriveBy`
  (+0x153, по умолчанию 1, скрипт 0x0501) оставляет в руке слот 4, если там Micro SMG/UZI или Tec-9
  с патронами (`m_nAmmoTotal > 0` как int32), а при аргументе 0 — ещё и MP5. Текущее оружие запоминается
  в `m_nSavedWeapon`, активным становится слот 4 (`SetCurrentWeapon(slot)`).
- Иначе убирается только модель из руки (`RemoveWeaponModel`), активный слот остаётся: со снайперкой CJ
  едет без оружия в руке, иконка HUD прежняя.
- Аргумент 1 передаёт только реактивный ранец (0x68025A): тогда MP5 не считается, а при обрезе
  (слот 3) или пистолете (слот 2, только `WEAPONTYPE_PISTOL`) с патронами активным становится слот 2 —
  при обрезе тоже слот 2, каким бы оружие там ни было (0x5E6418). Причуда сохранена.
- Все места посадки (`CTaskSimpleCarGetIn` 0x64DB4D, `CTaskSimpleCarSetPedInAsDriver` 0x64BCA3,
  `...AsPassenger` 0x64B876, скриптовая посадка 0x49721C) передают 0: **пассажир при посадке получает то же,
  что водитель**. Утверждение «пассажир держит больше» по exe не подтверждается для посадки; в оригинале
  пассажир может стрелять в drive-by (`CTaskSimpleGangDriveBy`), что не перенесено.
- Выход: если `m_nSavedWeapon` задан (и пед — игрок), возвращается сохранённое оружие и поле сбрасывается
  в 55; иначе модель текущего оружия снова в руке (`AddWeaponModel`).

Хост: `PedWeaponsEnterVehicle` / `PedWeaponsLeaveVehicle` (`SaBootstrapWeapons.cpp`), вызываются из задач
машины в `SaBootstrapVehicle.cpp` там, где exe зовёт эти функции: конец анимации посадки (машина и байк),
`SetPedInAsDriver` после закрытия двери и после пересаживания, выход через дверь, выпрыгивание, сход с байка,
падение с байка. `m_bCanDoDriveBy` хранится в `bPlayerCanDoDriveBy`, читается и пишется в сохранение
(блок 15). Лог: `Weapons: CTaskSimpleCarGetIn: <было> -> <стало>, ...`.

Не перенесено (лог один раз): стрельба из машины — `CTaskSimpleGangDriveBy`, прицел из машины игрока;
оставленное оружие видно в руке, но не стреляет. Скрипт 0x0501 `SET_PLAYER_CAN_DO_DRIVE_BY` не перенесён.
Старты сразу в машине (`-SaDrive`, маршруты, повторы) оружие не трогают — это отладочные варпы.
Посадка игрока пассажиром в хосте не перенесена.

Проверка: оракул `tools/prepare_weapon_oracle.py` получил четвёртый вид сцен (`op=enter` / `op=exit`,
1500 из 6000): exe-функции выполняются в Unicorn без изменений, `GetPlayerInfoForThisPlayerPed`
подменён. `weapon_executable_comparison` совпадает бит в бит; из 5 намеренных поломок порта
(MP5 при аргументе 1, слот 3 вместо 2 для обреза, `>= 0` для патронов, без сброса `savedWeapon`,
без бита 0x800) оракул поймал все 5. Unreal-цель собрана; в игре не запускалось.

## Смена оружия при посадке в машину (баг 210)

`CPlayerPed::ProcessControl` (0x60F2B0..0x60F2DB) вызывает `ProcessWeaponSwitch` только при
`CPed::IsPedShootable` (0x5DEFD0: `m_nPedState < 47`), состоянии не `ANSWER_MOBILE` (36) и без
радиоуправляемой машины. Задачи не проверяются: подход, выравнивание, открытие двери и посадка
(`CTaskComplexEnterCar`) идут в пешем состоянии, колесо мыши меняет оружие, пока
`CTaskSimpleCarSetPedInAsDriver` не поставит `DRIVING` (50). Порт: `PedWeapons::PlayerMaySwitchWeapon`,
`PedWeaponSwitch` вызывается и в ветке задач машины, пока игрок не в машине. Порт не хранит
`DRIVING` для водителя машины, поэтому `PlayerInVehicle` считается состоянием 50. Радиоуправляемых
машин нет (`m_pRemoteVehicle` всегда пуст). Проверено: тест `weapon_behavior` (условие); в игре не
проверено.

## Упор рук (баг 250)

Пользователь: из узи почти в упор не попасть в голову. Сферы попадания педа (таблица 0x8A6308,
голова — кость 5, x 0,05, r 0,15) в порте совпадают с exe, `FireInstantHit` сверен оракулом. Разница —
в том, откуда идёт выстрел. При свободном прицеливании линия начинается в проекции точки у кисти на
луч камеры (`Find3rdPersonCamTargetVector`); когда голова цели ближе этой точки, линия начинается
внутри или за сферой головы, и попадания нет. В exe до этого не доходит: задача стрельбы каждый кадр
ставит `bTestForBlockedPositions` (`CTaskSimpleUseGun::ProcessPed`, 0x62A49E), и `CPed::ProcessEntityCollision` (0x5E2530) сталкивает
педа не с `ms_colModelPed1`, а с `ms_colModelPed2` (0x968E20, построена в 0x5BACC6..0x5BAF5A: три
сферы тела и шесть спереди — руки, кусок 6 и 5, на y 0,35/0,5, z 0,75, r 0,13; правая рука в приседе,
кусок 8; «живот», кусок 4). Касания передних сфер (кусок > 2) ставят `bRightArmBlocked` 0x10000,
`bLeftArmBlocked` 0x20000, `bDuckRightArmBlocked` 0x40000, `bMidriffBlockedForJump` 0x80000 и
удаляются из списка точек — педа они не толкают (0x5E31F1..0x5E32F0). Другой пед не блокирует
«живот», упавший (`bFallenDown`) — ничего, присевший — руки. Игрок, целящийся в MODE_AIMWEAPON
оружием «целится рукой», на время коллизии повёрнут по курсу камеры (0x5E25D3, обратно — 0x5E3366).
`CPed::ProcessControl` снимает `bTestForBlockedPositions` до задач (0x5E92CD) и флаги упора после
`UpdatePosition` (0x5E930C). С упёртой правой рукой задача ставит `m_SkipAim`, и `FireInstantHit` идёт
по матрице кисти от самой кисти — так в упор и попадают.

Порт: `PedPhysicsWorld::MakePedColModel2`, ветка в `ProcessEntityCollision`
(`PedPhysicsCollision.cpp`), `PedPhysicsState::blockedTestHeading`,
`PedPhysicsFrameInput::testForBlockedPositions` (задача игрока у хоста идёт до `ProcessControl`, флаг
возвращается после снятия, как `fallenDown`). Тест `ped_physics_behavior` (`BlockedPositions`): стена
в 0,55 м блокирует обе руки и «живот», не толкает педа, флаги снимаются следующим кадром, поворот по
камере и обратно. Не перенесено: упор у пешеходов с оружием (их задачи стрельбы хост не передаёт в
`testForBlockedPositions`); оракула по `ProcessEntityCollision` с `ms_colModelPed2` нет, значения сфер
и порядок прочитаны из инструкций. В игре не проверено.

## Альфа-части оружия в руке (баг 266)

Симптом (снимок 3, пакет 8831637e): кастет в руке полупрозрачный, светлее тела, сквозь кольца
виден фон. Причина — в хосте, не в контенте: `weapons/brassknuckle.glb` верен (одна текстура
`gun_brass_knuckle_texture`, DXT3 32×32, альфа 0/68/170/255 — вырез колец; материал `BLEND`, потому
что у растра есть альфа). Хост же рисовал любую `BLEND`-часть оружия мировым `M_GtaWorld_Alpha`:
прозрачный материал без записи глубины (кольца и задние грани в неверном порядке) со светом мира
(вершинный цвет педа плюс ещё раз `Ambient` мира — светлее тела).

Exe: `CVisibilityPlugins::RenderWeaponPedsForPC` (0x732F30) — свет педа, z-тест и запись глубины,
туман, `SRCALPHA / INVSRCALPHA`, порог альфа-теста 20 (состояние 0x1E).

Порт: альфа-части, кроме `gunflash`, идут через `M_GtaPedVertex_AlphaTest` (свет педа по вершинам,
маска 20/255, alpha to coverage) — отклонение ADR 0133; ключ `-SaWeaponAlphaBlend` берёт прозрачный
`M_GtaPedVertex_Alpha` (смешивание без глубины). Материалы делает `tools/ue_ped_vertex_material.py`;
без них хост пишет предупреждение один раз и рисует как раньше. Затронуты кастет и цветы
(`flowera`); у остального оружия `BLEND` только у вспышки, она не менялась.

Не проверено: Unreal не собирался, кадры не снимались (сценарии `weapon-knuckles`,
`weapon-knuckles-blend`); кадра оригинала с кастетом нет. Не разобрано: фильтр текстуры — glb
помечает текстуры оружия `nearest` (флаги TXD), хост ставит билинейный для всех; пикап кастета
(`pickups.ru.md`) по-прежнему рисуется `M_GtaWorld_Alpha`, это другой путь (`CObject`), не
`RenderWeaponPedsForPC`.
