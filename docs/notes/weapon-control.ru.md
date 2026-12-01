# Управление оружием игрока: сверка с exe (баги 18, 60)

Источник — gta_sa.exe 1.0 US; имена из gta-reversed (только карта). Задача: пройти весь ввод оружия
пешего игрока и найти, где порт расходится с exe. Камера (f56b6ec) и колесо (баг 227, 932033b) не
менялись.

## Что сверено и совпадает

| Функция exe | Адрес | Где в порту | Итог |
| --- | --- | --- | --- |
| `CTaskSimplePlayerOnFoot::ProcessPed` (выбор управления) | 0x688810 | хост, `UpdatePed` | совпадает: присед → `PlayerControlDucked`, задача оружия без `AIMWITHARM` (бит 1 флагов) → `PlayerControlZeldaWeapon`, иначе `PlayerControlZelda`; затем `ProcessPlayerWeapon` |
| `CTaskSimplePlayerOnFoot::ProcessPlayerWeapon`, огнестрел | 0x6859A0 | `ProcessPlayerGun` | совпадает построчно: огонь (`GetWeapon(ped)`, удар пистолетом, aim во время перезарядки), перезарядка (присед: `GetCrouchReloadAnimationID` 0x685700 = 0xE3 при CROUCHFIRE и RELOAD, байт 0x8D2FE8 = 1), кнопка цели, отпускание (±50 по стику → end now), `m_nWeaponAccuracy` 95/100 |
| точка прицела `UpdateAimingCoors` | 0x686DB2 | `ProcessPlayerGun` | совпадает: `FSIN` не округляется по PC 24, сумма с `forward.z` и умножение на 5 — округляются |
| `CPad::GetWeapon` / `WeaponJustDown` с L1 (Tab) | 0x540180 / 0x540250 | `PadQueries.cpp` | уже было (баг 60): ПКМ + Tab стреляет, оракул camera_zoom |
| `CPlayerPed::ProcessWeaponSwitch` | 0x60D850 | `PedWeapons::ProcessWeaponSwitch` | совпадает, кроме входа минигана (ниже) |
| `CTaskSimpleUseGun` (темп огня — петля клипа, `m_fAnimLoopFire`; удержание) | 0x62A380 и др. | `UseGun.cpp` | без изменений; оракул use_gun |
| `CWeapon::Fire`, `Update` | 0x742300, 0x73DB40 | `Weapon.cpp` | без изменений; оракул weapon |

### Захват цели (lock-on) против свободного прицела

`FindWeaponLockOnTarget` (0x60DC50) вызывается из exe один раз — 0x68693A в `ProcessPlayerWeapon`,
и только при `CCamera::m_bUseMouse3rdPerson == 0` (джойпад). С мышью (PC по умолчанию) ветка
оружия с CANAIM без свободного прицела зовёт `ClearWeaponTarget` и ставит `m_bFreeAiming` (бит 3);
у оружия без CANAIM при свободном прицеле — `Compute3rdPersonMouseTarget` (уже перенесён,
`mouse-target.ru.md`). `FindNextWeaponLockOnTarget`, `DoesTargetHaveToBeBroken`,
`PedCanBeTargettedVehicleWise` достижимы только с целью `m_pTargetedObject`, то есть тоже с
джойпадом. Порт джойпада не поддерживает (`controls.ru.md`), поэтому для клавиатуры и мыши это не
расхождение; захват остаётся неперенесённым вместе с джойпадом.

## Расхождения и что исправлено

1. **Автосмена пустого минигана** (`ProcessWeaponSwitch`, 0x60D9E7). exe не переключает оружие без
   патронов, если это миниган и нажат огонь — `CPad::GetWeapon(this)`. Порт передавал вместо этого
   `CPad::GetTarget` (ПКМ): с пустым миниганом CJ, держа прицел, не менял оружие, а стреляя без
   прицела — менял. Поле `SwitchInputs::targeting` переименовано в `firing`, хост передаёт
   `GetWeapon(PlayerWeaponPed())`. Оракул weapon и раньше подставлял 0x540180 (`GetWeapon`) под
   ключом `targeting`, поэтому ядро совпадало, ошибка была только в хосте.
2. **`PlayerControlZeldaWeapon` (0x687C20) был написан в хосте** и терял ветку оружия от первого
   лица: у ракетниц, снайперской винтовки и фотоаппарата exe читает стик только в камере этого
   оружия (`Using1stPersonWeaponMode`) и через перегрузки с педом `CPad::GetPedWalkUpDown/LeftRight(ped)`
   (0x540E20 / 0x540DC0: проверка `m_bUseMouse3rdPerson || byte_B73403` и `m_pAttachedTo`, без
   проверки `Mode`; `byte_8CD782` = 1 и нигде не пишется — всегда левый стик). Вне камеры пед с
   задачей такого оружия стоит; хост же двигал его стиком (например, в кадре выхода из прицела
   снайперки). Теперь это ядро: `sa::PlayerControlZeldaWeapon` (`UseGun.h/.cpp`) и
   `PadInput::GetPedWalkUpDown/LeftRight(attached, mouse)` (`PlayerControl.h/.cpp`); хост только
   передаёт вектор в `ControlGunMove` (или `ControlGunMoveStep` при `-SaTraceHighFpsAimWalk`).

## Не перенесено (явно)

- Ветка двух игроков `PlayerControlZeldaWeapon` (`IsPlayerUse2PlayerControls`, 0x442020 — в образе
  заглушка защиты): курс из стика, `IsPlayerAllowedToGoInThisDirection`, курс на цель захвата.
  Ядро в этом случае ничего не делает и выставляет `twoPlayerNotPorted`.
- Захват цели джойпадом (см. выше), `PlayerHasJustAttackedSomeone` (0x60D5A0: при
  `WeaponJustDown` и цели мыши `m_pPlayerTargettedPed` — реакция прохожих на нападение),
  взгляд на цель (`IKChainManager_c::LookAt` из `ProcessPlayerWeapon`) — как в `weapons.ru.md`.

## Проверено

- Оракул `tools/prepare_zelda_weapon_oracle.py` (Unicorn, настоящие 0x687C20 и запросы пада
  0x53FD30 / 0x53FC90 / 0x540E20 / 0x540DC0 / 0x540720 на выдуманном паде; подменены задачи,
  камера, `CanPedDuck`, `SetTaskDuckSecondary`) → `tests/zelda_weapon_behavior.cpp`, CMake
  `SA_USE_GUN_EXE`, тест `zelda_weapon_executable_comparison`: 6000 случаев (5171 вызов `ControlGunMove`, 626 запросов приседа) — **0 расхождений** побитово.
- Порча порта (`tests/data/zelda_weapon_mutations.json`, `pad_walk_ped_mutations.json`):
  10 из 10 поломок пойманы (две после правки текста мутации, чтобы она собиралась под `/WX`).
- `weapon_executable_comparison` (с переименованным полем): проходит; `weapon_behavior`, `use_gun_behavior`, `use_gun_executable_comparison` тоже. Исправление минигана в хосте (что хост передаёт `GetWeapon`) оракулом не проверяется — только чтением кода.

## Не проверено

- Сборка `SaUnreal` и игра не запускались (по правилу «пишем сейчас, проверяем раз»). Ощущение
  управления против оригинала (баг 18) по-прежнему нужно сверить в игре.
