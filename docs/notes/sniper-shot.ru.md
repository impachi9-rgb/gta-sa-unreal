# Выстрел снайперской винтовки из прицела (баги 31, 114, 134)

Источник истины — gta_sa.exe 1.0 US; gta-reversed — карта имён (`CBulletInfo::Update` и
`CWeapon::FireSniper` там не перенесены). Ядро: `Source/SaGameCore/Public/BulletInfo.h`,
`Private/BulletInfo.cpp`; хост — `Source/SaUnreal/Private/SaBootstrapSniper.cpp`, путь выстрела —
`FirePedWeapon` в `SaBootstrapWeapons.cpp`, ветка оружия от первого лица — `ProcessPlayerGun`
(`UseGun.cpp`).

## Что перенесено

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CWeapon::FireSniper` | 0x73AAC0 | `sa::FireSniper` |
| `CBulletInfo::Initialise` / `AddBullet` / `Update` | 0x735FD0 / 0x736010 / 0x7360D0 | `sa::BulletInfos` |
| вызов в `CWeapon::UpdateWeapons` (после `CProjectileInfo::Update`) | 0x73A36F | `StepSniperBullets` после `StepThrownProjectiles` |
| `ProcessPlayerWeapon`: оружие от первого лица вне своей камеры | 0x685A9F | `ProcessPlayerGun` (пассивная задача, `bHaveTargetSelected = 0`) |
| `ProcessPlayerWeapon`: прицеливание в камере от первого лица | 0x686EBC | `ProcessPlayerGun` (задача `CTaskSimpleUseGun`, команда Aim) |
| `CCamera::Using1stPersonWeaponMode` | 0x50BFF0 | хост: режимы 7, 34, 8, 51, 45, 46, 65 |

### FireSniper

- Игрок в фокусе стреляет только из камер 34, 7, 46, 8, 51, 42, 39, 40, 52 (иначе 0); не игрок —
  из любой камеры (exe и для него берёт активную камеру TheCamera).
- «Луна»: `front.x*0 + (front.z*0.145 − front.y*0.9894) > 0.997` → счётчик 0x8D4B60 `(+1) & 7`.
- Пуля: из `Cams[активная].m_vecSource`, скорость `normalize(front)*16` (каждая компонента —
  float-умножение), урон `GetWeaponInfo(type, 1)->m_nDamage`, живёт до `(float)(int)(now + 1000)`.
- Тряска `StartShake_Distance(240, 128, позиция игрока)` и `CamShakeNoPos(0.2)` — по `+0x598`
  стрелка ∈ {0, 1}, этот dword читается при любом типе сущности.
- `ReportCrime(1, стрелок, стрелок или водитель машины)`.
- `CEventGunShot(start, start + velocity*40)` (640 м: умножается скорость, а не направление),
  затем `Normalise` и `CEventGunShotWhizzedBy(start, start + dir*40)`; «без звука» — тип 23 или 17.

### CBulletInfo::Update

- Создатель-пед, которого нет в пуле (`IsPointerValid`), забывается — у каждого слота, даже пустого.
- Время жизни: `now > destroyTime` (FILD unsigned) делает пулю неактивной, но этот кадр она ещё
  летит и проверяется.
- Шаг `timeStep*0.5*velocity` (16 м/шаг при шаге 1 → 8 м). Вне `(−3000, 3000)` по x или y пуля
  гаснет без проверки (NaN проходит).
- Линия: здания, машины, педы, объекты, dummy, shoot-through; `pIgnoreEntity` = создатель,
  `bIncludeDeadPeds`, `bIncludeCarTyres`, `bIncludeBikers`. Сущность сбрасывается в 0 внутри
  `ProcessLineOfSight`.
- Каждое попадание сначала проходит `CheckForShootingVehicleOccupant` (0x73F480): голова водителя
  или пассажира на линии подменяет машину — так водитель гибнет от выстрела в голову.
- Пед (не умирающий 0x36, не мёртвый 0x37, не создатель): `GetLocalDirection(позиция − точка)`,
  `GenerateDamageEvent(пед, создатель, тип, урон, pieceB, направление)`, `ReportCrime(5 у копа,
  иначе 4)`, конец = точка. Затем с `CLocalisation::Blood` — `AddBlood(точка, нормаль, 8,
  яркость)`, мёртвому — анимация 0x27 (есть ассоциация с флагом 0x800) или 0x24, конец = точка.
- Машина (если создатель не прицеплен к ней, `+0xFC`): pieceB 13..16 → `BurstTyre(piece, true)` и
  `AddTyreBurst`; иначе `InflictDamage(создатель, тип, (float)урон, точка)` и для огнемёта (37)
  `StartFire`, иначе при видимой сфере 1 м — `AddBulletImpact(…, surfaceB, 8, освещение)`.
- Остальное: сначала `AddBulletImpact` при видимой сфере, затем (если создатель не прицеплен):
  объект — эффект ≥ 200: режим 1 → `ObjectDamage(151)`, режим 2 → `ObjectDamage(smash*151)`;
  эффект < 200 без бесконечной массы и с колл. множителем < 99.9: статичный с uproot ≤ 0 —
  `SetIsStatic(false)`, `AddToMovingList`; нестатичному — `ApplyMoveForce(−7.5*нормаль)`; всегда
  `ObjectDamage(50)`. Здание — `CPlayerPedData +0x9C` = модель (у педа-создателя с данными игрока).
- Снайперская пуля: звук попадания `ReportBulletHit(сущность, surfaceB, точка, asin(−dot)*57.3)`
  при `dot(нормаль, направление) < 0`, порядок сложения x + z + y; затем всегда
  `CGlass::WasGlassHitByBullet`, после цикла — `CHeli::TestSniperCollision(start, end)` на каждом
  шаге полёта.
- Вызовы exe действуют сразу: `BulletWorld::OnCall` даёт хосту применить их немедленно (второй
  снаряд того же кадра видит объект, уже сдвинутый с места).
- Порт: id сущностей хоста могут быть отрицательными (педы), «нет сущности» — −1.

### Хост

- `ProcessPlayerGun` создаёт в прицеле задачу пистолета/винтовки (Aim), выстрел даёт кнопка огня
  (0x68628D) → задача → `CWeapon::Fire` → `FirePedSniper` (`m_PlayerWeaponMode` = 7).
- Мир пули — те же списки, что у выстрела `FireInstantHit` (`ShotHitsVehiclesAndPeds` с колёсами,
  мир коллизий), попадания — в те же хосты: `ShootVehicleOccupant`, `ShootAmbientPed`,
  `ShootVehicle`, `AddBlood`, `WeaponImpactFx`, `BurstTyre`.
- Игрок в прицеле не рисуется: `CCamera::CamControl` (0x52B545…0x52B5F2) при активной камере
  17 или с педом-целью в режимах 16, 7, 34, 46, 45, 8, 51 снимает у игрока `bIsVisible` (и у
  удерживаемого объекта), в остальных ставит обратно; `CPed::Render` (0x5E7680) без флага не рисует
  ни педа, ни оружие. В порту — `PlayerDrawHidden` (вместе со скрытием на катсцену). Без этого в
  прицеле были видны куски лица, а с задачей прицеливания — руки и винтовка (баг 134).
- HUD-спрайты оружия (значок, прицел) — адресация Clamp: в exe перед Render2dStuff действует
  clamp, который ставит `CPostEffects::Render` (0x7046E0), а `CSprite2d` меняет только растр.
  С Wrap внешний чёрный край текстуры прицела брал белый внутренний — «полупрозрачная рамка» (134).

## Не перенесено (лог один раз)

- `CPad::StartShake_Distance`, `CCamera::CamShakeNoPos` выстрела; `CCrime::ReportCrime`;
  `CEventGunShotWhizzedBy`, `CInterestingEvents::Add`.
- Анимация попадания в мёртвое тело; `AddTyreBurst`; `StartFire` (огнемёт пулей не стреляет в
  стоковых данных); `ObjectDamage`, `SetIsStatic`/`ApplyMoveForce` объектов (у объектов мира нет
  полей object.dat — как в `BulletImpactOfShot`); `ReportBulletHit`; `CGlass`;
  `CHeli::TestSniperCollision`; ветка ветрового стекла `CheckForShootingVehicleOccupant`.
- `FireM16_1stPerson` (режимы 34/45 пешком в стоке не встречаются): лог, выстрела нет.
- Вход в камеру от первого лица из `ProcessPlayerWeapon` (0x685A9E) — по-прежнему хост
  (`UpdatePedFirstPersonMode`).

## Проверка

- Оракул `tools/prepare_sniper_hud_oracle.py` (CMake `SA_SNIPER_HUD_EXE`), тест
  `sniper_hud_executable_comparison`: 2000 случаев `FireSniper`+`AddBullet` и 2000 `Update` (с
  подменой сущности проверкой водителя, создателями-педами/машинами, прицепленными создателями,
  объектами всех режимов, временем вокруг 2^31) совпадают побитно. Мутации
  (`tests/mutations/bullet_info.json`): 6 из 6 пойманы.
- `use_gun_executable_comparison` проходит после изменения `ProcessPlayerGun`.
- Сценарий `sniper-driver` (без окна): прицел, наведение на голову водителя тестовой машины,
  выстрел, `Occupant shot … SNIPERRIFLE … piece 9 … killed`.
- Кадры оригинала (`tools/capture_original.ps1`, сцена `sniper free`): в прицеле нет ни лица, ни
  винтовки. В сцене без `free` плагин каждый кадр после `CGame::Process` писал в матрицу игрока, а
  `CamControl` следующего кадра видел флаг снятым не там — куски лица появлялись и у оригинала;
  кадр без вмешательства — эталон.
