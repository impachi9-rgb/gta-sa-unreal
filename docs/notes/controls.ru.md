# Управление игрока (CControllerConfigManager, CPad)

Баги 16 и 17. Источник — gta_sa.exe 1.0 US; имена из gta-reversed (только карта имён).

## Что перенесено

Ядро, `Source/SaGameCore`:

- `ControllerConfig.h/.cpp` — таблица действий `CControllerConfigManager` (59 действий × 4 типа
  привязки: клавиша, вторая клавиша, мышь, джойстик; код и порядок):
  `InitDefaultControlConfiguration` 0x530640 (с французской и немецкой раскладкой, `m_nPrefsLanguage`
  0xBA67C8), `InitDefaultControlConfigMouse` 0x52F6F0, `SetControllerKeyAssociatedWithAction`
  0x530490, `SetMouseButtonAssociatedWithAction` 0x52F590, `ClearSettingsAssociatedWithAction`
  0x52FD70, `ResetSettingOrder` 0x52F5F0, `MakeControllerActionsBlank` 0x530500,
  `ClearSimButtonPressCheckers` 0x52DD90, `LoadSettings` 0x530530 и `SaveSettings` 0x52D200
  (таблица в `gta_sa.set`), `GetIsKeyboardKeyDown` 0x52DDB0, `GetIsMouseButtonDown/Up` 0x52EF30 /
  0x52F020, `AffectPadFromKeyBoard` 0x531140 и `AffectPadFromMouse` 0x5314A0 со всеми
  `AffectControllerStateOn_ButtonDown_*` (0x52F7B0, 0x52F9E0, 0x52FA20, 0x52FAB0, 0x52FCA0,
  0x52FD20) и `ButtonUp_All_Player_States` 0x52FD40; `CPad::ReconcileTwoControllersInput` 0x53F530 и
  сведение устройств `CPad::Update` 0x541C40 (`PadStateFromDevices`);
  `CPlayerInfo::EvaluateCarPosition` 0x56DAD0 (выбор машины для посадки).
- `PadQueries.cpp` — недостающие запросы `CPad`: `CycleWeaponLeft/RightJustDown` 0x540610 / 0x540640,
  `GetExitVehicle` 0x5400D0, `GetMeleeAttack` 0x540340, `MeleeAttackJustDown` 0x540390,
  `GetEnterTargeting` 0x5406B0, `ShiftTargetLeft/RightJustDown` 0x540850 / 0x540880,
  `GetDisplayVitalStats` 0x5408B0, `SniperZoomIn/Out` 0x540B30 / 0x540B80,
  `GetGroupControlForward/Back` 0x541190 / 0x5411B0, `ConversationYes/NoJustDown` 0x5411D0 /
  0x541200, `GroupControlForward/BackJustDown` 0x541230 / 0x541260, смена камеры 0x540530
  (`CycleCameraModeJustDown`, безымянная в gta-reversed; флаг DisablePlayerControls не проверяет),
  `HornJustDown` 0x53FF30, `GetHydraulicJump` 0x53FF70, `GetCarGunUpDown/LeftRight` 0x53FC10 /
  0x53FC50, `GetCarGunFired` 0x53FF90, `CarGunJustDown` 0x53FFE0. Новые поля `CPad`:
  `bDisablePlayerFireWeaponWithL1` +0x11C, `bDisablePlayerCycleWeapon` +0x11D,
  `bDisablePlayerDisplayVitalStats` +0x11F.

Хост, `Source/SaUnreal/Private/SaBootstrapControls.cpp` (категория лога `LogSaControls`):

- Каждый шаг (`StepControls`, в `CGame::Process` перед игроком) клавиши и кнопки мыши шага переводятся
  в коды exe, проходят `AffectPadFromKeyBoard` / `AffectPadFromMouse` и `PadStateFromDevices`
  (джойстика нет). Получившееся состояние — `NewState` пада игрока пешком, в машине и в поезде;
  с `-SaTraceInput` его заменяет записанное состояние оригинала.
- Таблица при запуске: умолчания exe и мыши (три кнопки и колесо, как `Input::Initialise`), затем
  таблица из `sa_unreal.set` (файл настроек порта в формате `gta_sa.set`, `SaUserFiles::SettingsFile`, или `-SaSettings=`),
  `LoadSettings` с проверками exe: текст «THIS FILE IS NOT VALID YET» и версия ниже 6 (знаковое сравнение,
  0x57C981) — умолчания без чтения таблицы; номер действия не по порядку — таблица не применяется. Как в
  `CMenuManager::LoadSettings` (0x57C990), таблица читается до проверки маркеров меню: файл с битыми
  маркерами (`T`, 0x1D, `_`) настроек меню не даёт, а таблицу клавиш даёт. Строка лога `Controls:` говорит,
  откуда таблица («the player's table from <путь>» или «the executable's defaults (<причина>)»), и
  перечисляет основные привязки. `-SaControlsDefault` — только умолчания.
- Переключение оружия — `CPad::CycleWeaponLeft/RightJustDown` в уже перенесённом
  `CPlayerPed::ProcessWeaponSwitch` (раньше хост читал только колесо мыши).
- Удар ногой — `CPad::MeleeAttackJustDown(GetTarget())`; посадка — `GetExitVehicle` с фронтом и
  проверкой `GetTarget` (0x5702B6); сбор пикапа — левое плечо 1 (`CollectPickupJustDown`, Tab);
  поезд — крест и квадрат.
- `-SaKeyPress=s:key[:ms]` — нажатие клавиши exe по времени для проверок без окна.

## Почему F не сажал за руль (баг 17)

Причина не в кнопке: F и раньше давал треугольник и `EnterPressed`. Хост позволял сесть только в
одну заранее выбранную машину — ту, что задана `-SaVehicle` (в `Play.cmd` это Greenwood у начала
уровня), а машина скрипта (BMX INTRO) становилась «машиной игрока», только если `-SaVehicle` не было.
После INTRO CJ стоит у BMX и других машин, а Greenwood далеко: F рядом с любой другой машиной ничего
не делал. В exe `CPlayerInfo::Process` при нажатии ищет ближайшую машину
(`FindClosestCarSectorList` с `EvaluateCarPosition`: ближе и больше впереди — лучше, в пределах 10 м).
Теперь хост при нажатии оценивает той же функцией свою машину и все припаркованные машины скриптов и
делает лучшую машиной игрока; прежняя остаётся припаркованной среди машин, которые можно взять.
Кроме того, как в exe, посадка и выход не срабатывают, пока зажата кнопка прицела (в машине это
ручной тормоз — правое плечо 1).

## Все действия

«Пешком» / «в машине» — кнопка пада, которую действие нажимает (в 1-м лице — камеры 0x10, 7, 8, 0x33,
0x22, 0x2E). «Порт» — есть ли в порте то, что эту кнопку читает.

| # | Действие | Клавиша / 2-я / мышь по умолчанию | Пешком | В машине | Порт |
| --- | --- | --- | --- | --- | --- |
| 0 | PED_FIRE_WEAPON | Num0 / LCtrl / ЛКМ | круг | — | да (стрельба, драка, ныряние) |
| 1 | PED_FIRE_WEAPON_ALT | `\` / — / — | L1 | — | да: то же, что Tab (L1): огонь при прицеливании, окно статов, сбор пикапа |
| 2 | PED_CYCLE_WEAPON_RIGHT | E / Num Enter / колесо вниз | R2 (3-е лицо) | — | да |
| 3 | PED_CYCLE_WEAPON_LEFT | Q / Num . / колесо вверх | L2 (3-е лицо) | — | да |
| 4 | GO_FORWARD | ↑ / W / — | стик Y −128 | — | да |
| 5 | GO_BACK | ↓ / S / — | стик Y +128 | — | да |
| 6 | GO_LEFT | ← / A / — | стик X −128 | — | да |
| 7 | GO_RIGHT | → / D / — | стик X +128 | — | да |
| 8 | PED_SNIPER_ZOOM_IN | PgUp / X / колесо вверх | квадрат (1-е лицо) | — | да (зум снайпера и фотокамеры, FirstPersonCamera) |
| 9 | PED_SNIPER_ZOOM_OUT | PgDn / Z / колесо вниз | крест (1-е лицо) | — | да |
| 10 | VEHICLE_ENTER_EXIT | Enter / F / — | треугольник (3-е лицо) | треугольник | да; в 1-м лице кнопки нет, как в exe |
| 11 | CAMERA_CHANGE_VIEW_ALL_SITUATIONS | V / Home / — | select | select | да: смена вида (`CameraZoom.h`, follow-camera.ru.md); кинокамера (зум 5) нет (лог) |
| 12 | PED_JUMPING | LShift / RCtrl / — | квадрат (3-е лицо) | — | да |
| 13 | PED_SPRINT | Пробел / — / — | крест (3-е лицо) | — | да |
| 14 | PED_LOOKBEHIND | Num1 / — / СКМ | R3 (3-е лицо) | — | да (`CCam::LookBehind`) |
| 15 | PED_DUCK | C / — / — | L3 | — | да |
| 16 | PED_ANSWER_PHONE | Tab / — / — | L1 (3-е лицо) | — | да: окно статов, огонь при прицеливании, сбор пикапа; телефон нет (звонки — скрипты) |
| 17 | PED_WALK | LAlt / — / — | walk | — | да |
| 18 | VEHICLE_FIRE_WEAPON | RCtrl / LAlt / ЛКМ | — | круг | запрос есть; оружие машин нет (лог) |
| 19 | VEHICLE_FIRE_WEAPON_ALT | LCtrl / Num0 / — | — | L1 | да (прыжок BMX) |
| 20 | VEHICLE_STEERLEFT | A / ← / — | — | стик X −128 | да |
| 21 | VEHICLE_STEERRIGHT | D / → / — | — | стик X +128 | да |
| 22 | VEHICLE_STEERUP | ↑ / — / — | — | стик Y −128 | да |
| 23 | VEHICLE_STEERDOWN | ↓ / — / — | — | стик Y +128 | да |
| 24 | VEHICLE_ACCELERATE | W / — / — | — | крест | да |
| 25 | VEHICLE_BRAKE | S / — / — | — | квадрат | да |
| 26 | VEHICLE_RADIO_STATION_UP | Ins / 4 / колесо вверх | — | D-pad вверх | да (радио) |
| 27 | VEHICLE_RADIO_STATION_DOWN | Del / R / колесо вниз | — | D-pad вниз | да (радио) |
| 28 | VEHICLE_RADIO_TRACK_SKIP | F5 / — / — | — | radioTrackSkip | нет (лог): пропуск трека есть только у станции пользовательских треков, её нет |
| 29 | VEHICLE_HORN | CapsLock / H / — | — | L3 | да (звук) |
| 30 | TOGGLE_SUBMISSIONS | 2 / Num + / — | — | R3 | шасси самолёта да; подмиссии нет (лог): скрипты читают кнопки пада командами `IS_BUTTON_PRESSED`, их нет; гидравлика нет (CAutomobile) |
| 31 | VEHICLE_HANDBRAKE | Пробел / RCtrl / — | — | R1 | да |
| 32 | PED_1RST_PERSON_LOOK_LEFT | Num4 / — / — | правый стик X −128 | — | да (камера прицела) |
| 33 | PED_1RST_PERSON_LOOK_RIGHT | Num6 / — / — | правый стик X +128 | — | да |
| 34 | VEHICLE_LOOKLEFT | Q / — / — | — | L2 | да (`CCam::LookRight`, вид влево) |
| 35 | VEHICLE_LOOKRIGHT | E / — / — | — | R2 | да (`CCam::LookRight`) |
| 36 | VEHICLE_LOOKBEHIND | — / — / СКМ | — | L2 + R2 | да (`CCam::LookBehind`) |
| 37 | VEHICLE_MOUSELOOK | — / — / ПКМ | — | mouseLook | да (камера машины) |
| 38 | VEHICLE_TURRETLEFT | Num4 / — / — | — | правый стик X −128 | камера да; турели нет (лог) |
| 39 | VEHICLE_TURRETRIGHT | Num6 / — / — | — | правый стик X +128 | камера да; турели нет |
| 40 | VEHICLE_TURRETUP | Num2 / End / — | — | правый стик Y +128 | камера да; турели нет |
| 41 | VEHICLE_TURRETDOWN | Num8 / Del / — | — | правый стик Y −128 | камера да; турели нет |
| 42 | PED_CYCLE_TARGET_LEFT | `[` / — / — | ничего (в exe не обрабатывается) | — | как в exe; смена цели идёт через L2 (Q), не перенесена (лог) |
| 43 | PED_CYCLE_TARGET_RIGHT | `]` / — / — | ничего | — | то же, R2 (E) |
| 44 | PED_CENTER_CAMERA_BEHIND_PLAYER | `#` / — / — | L1, только при управлении джойпадом | — | да (`GetForceCameraBehindPlayer`) |
| 45 | PED_LOCK_TARGET | Del / CapsLock / ПКМ | R1 | — | да |
| 46 | NETWORK_TALK | — | chatIndicated | chatIndicated | нечего читать |
| 47 | CONVERSATION_YES | Y (Z в немецкой) / — / — | D-pad вправо | D-pad вправо | нет (лог): `CConversations` и их скриптовые команды не перенесены |
| 48 | CONVERSATION_NO | N / — / — | D-pad влево | D-pad влево | нет (лог): то же |
| 49 | GROUP_CONTROL_FWD | G / — / — | D-pad вверх | — | нет (лог): группы педов игрока (`CPedGroups`, вербовка) не перенесены |
| 50 | GROUP_CONTROL_BWD | H / — / — | D-pad вниз | — | нет (лог): то же |
| 51 | PED_1RST_PERSON_LOOK_UP | Num2 / — / — | правый стик Y, только с джойпадом | — | да |
| 52 | PED_1RST_PERSON_LOOK_DOWN | Num8 / — / — | то же | — | да |
| 53–58 | служебные (NUM_OF_1ST_PERSON_ACTIONS, TOGGLE_DPAD, отладка, снимок, курсор) | — | ничего | ничего | в exe не обрабатываются |

У французской раскладки (язык 1): вперёд Z, влево Q, оружие влево A, зум W, в машине влево Q,
смотреть влево A, газ Z, радио `` ` ``, подмиссии `é`. У немецкой (2): «да» — Z, зум — Y.

## Чего нет (лог один раз)

- Разговоры, команды группе, смена цели, перемотка трека, подмиссии/гидравлика, турели и оружие
  машин: запросы перенесены и проверены оракулом, их потребители — нет. Первое нажатие каждого
  пишет `Controls: ... is not ported`. Почему каждое осталось (баг 58):
  - разговоры «да/нет» — их читает `CConversations` (диалоги с педами из скриптов), не перенесён
    вместе со скриптовыми командами разговоров;
  - команды группе — `CPedGroups` и вербовка педов в группу игрока не перенесены;
  - смена цели (L2/R2 при захвате, `[`/`]` в exe не обрабатываются) — нужен
    `CPlayerPed::FindNextWeaponLockOnTarget` и захват целей, это отдельная работа;
  - подмиссии — скрипты читают кнопки пада командой `IS_BUTTON_PRESSED` и её роднёй, в ВМ
    скриптов чтения пада нет; гидравлика — `CAutomobile` гидравлики нет;
  - перемотка трека — только у станции пользовательских треков, которой нет;
  - оружие машин и турели — `CVehicle` оружие и drive-by не перенесены;
  - телефон (`PED_ANSWER_PHONE`) — звонки делают скрипты.
- Смена вида V перенесена (баг 58), кроме кинокамеры зума 5 и вида из салона мотоцикла и лодки:
  `docs/notes/follow-camera.ru.md`, раздел «Смена вида».
- Посадка в машину трафика с водителем перенесена отдельно: `docs/notes/carjack.ru.md`.
- Из `FindClosestCarSectorList` не перенесены: проверка высоты относительно габарита машины,
  двери при выборе машины (дверь выбирает `GetNearestCarDoor` уже после выбора, carjack.ru.md), пед внутри
  габарита, краны, флаги «можно сесть». Хост оставляет свой предел 3 м по высоте. Кандидаты — машина игрока,
  припаркованные машины скриптов и машины трафика.
- Джойстик (`UpdateJoy_ButtonDown`, `InitDefaultControlConfigJoyPad`), экран переназначения клавиш в меню
  (`RedefineScreenUserInput`: экран открывается, Esc закрывает, клавиши не меняются), тексты клавиш
  (`GetControllerSettingText*`), отладочные действия. Сохранение настроек меню (`SaveMenuSettings`) пишет
  таблицу клавиш такой, какой она была в файле: переназначить её в порте нечем.
- Пропуск катсцены по-прежнему читает Enter, пробел и ЛКМ напрямую.

## Отклонения

- Символ клавиши. `Win::GTATranslateKey` берёт символ через `MapVirtualKey` активной раскладки
  Windows; хост сопоставляет клавиши Unreal символам US-раскладки. Привязка к символу другой раскладки
  не срабатывает, лог перечисляет такие действия.
- У Unreal одна клавиша Enter, поэтому Enter цифрового блока (`rsPADENTER`, вторая привязка «оружие
  вправо») не читается.
- Ушли прежние отклонения хоста: стрелки рулили только самолётом и вертолётом, Num8/Num2 наклоняли
  машину, G было шасси, F/Enter, Q/E, H жёстко. Теперь всё по таблице exe: стрелки рулят любой
  машиной, наклон — ↑/↓, шасси — 2 или Num +.
- Колесо мыши (баги 227, 252, `sa::MouseWheelNotches`). В exe `CPad::UpdateMouse` (0x53F3C0) берёт
  `lZ` DirectInput за кадр (сумма с прошлого опроса) и ставит `wheelUp` при `lZ > 0`, `wheelDown` при
  `lZ < 0`; по таблице это L2/R2, а `CycleWeaponLeft/RightJustDown` (0x540610/0x540640) и
  `ProcessWeaponSwitch` (0x60D850) реагируют только на фронт. Задержек, очереди и лимитов после смены
  в exe нет: одна смена на фронт, не больше одной за кадр, и смена сразу видна (оружие меняется в руке
  в том же кадре, отдельной анимации смены нет). Щелчки в соседних кадрах — одна удержанная кнопка,
  несколько щелчков в одном кадре — тоже одна. Эталон пользователя идёт без лимита кадров (сотни
  FPS), там два щелчка почти никогда не попадают в один или соседние кадры: каждый щелчок — смена,
  сразу, и смены кончаются вместе с колесом.
  Порт (отклонение от правила exe на частоте шага, ради эталона): кнопка колеса шага ставится по знаку
  суммы щелчков шага, как в `UpdateMouse` для кадра (радио, зум и прочие запросы видят её так), а
  `PedWeaponSwitch` после обычной смены по фронту делает ещё по смене на каждый остальной щелчок шага
  в ту же сторону (`sa::WheelExtraCycles`; сторону даёт таблица действий). Всё — в том же шаге: без
  очереди, без хвоста после остановки колеса. Прежний вариант 932033b (щелчок = шаг с нажатым
  колесом, затем шаг с отпущенным, очередь до 6) растягивал быструю прокрутку на 0,4 с после колеса.
  Неточность: если в одном шаге фронт R2/L2 дала и клавиша E/Q, и колесо в ту же сторону, учитывается
  один щелчок меньше. Q/E (клавиши) не менялись: удержание — одна смена, как в exe.

## Проверено

- Оракул `tools/prepare_controls_oracle.py` (Unicorn, сам exe) → `tests/controls_comparison.cpp`,
  CMake `SA_CONTROLS_EXE`: 7894 строки — коды клавиш и кнопок мыши (сняты с самого
  `GetIsKeyboardKeyDown`), умолчания для 4 языков × 8 наборов кнопок мыши, правки таблицы, чтение
  и запись `gta_sa.set` (в том числе битые, короткие, старые и «THIS FILE IS NOT VALID YET»),
  клавиатура и мышь в состоянии пада в разных камерах, в машине и без управления, `CPad::Update`,
  24 запроса `CPad`, `EvaluateCarPosition`. Всё совпадает побитово.
- Порча порта (`tools/mutation_check.py`, списки `tests/data/controls_mutations.json` и
  `pad_queries_mutations.json`): оракул поймал 31 из 31 и 16 из 16 поломок. Одна поломка (сброс
  кандидата в `ResetSettingOrder`) оказалась равносильной исходному коду и убрана из списка.
- Второй прогон оракула с другим зерном (13094 строки) — тоже без расхождений.
- После правки `LoadSettings` (сообщает, что прочитано: таблица, «не готов», старая версия, плохая таблица)
  оракул снова сходится (7894 строки); три поломки чтения из списка пойманы. `MenuSettings` теперь
  сравнивает версию со знаком (поведенческая проверка: версия −1 — старая).
- Сборка `SaUnreal Win64 Development`.

## Не проверено

- Игра не запускалась: ни сценарий `controls` (`tools/scenarios.json`: Q/E/колесо меняют оружие, F
  сажает в Greenwood), ни посадка после INTRO, ни чтение таблицы из настоящего `gta_sa.set` игрока.
- Что найденная машина совпадает с выбором оригинала в тех же местах (нужна трасса оригинала).

## Tab: окно статов и огонь левым плечом 1 (баги 59, 60)

Tab по умолчанию — `PED_ANSWER_PHONE` пешком (`\` — `PED_FIRE_WEAPON_ALT`), то есть кнопка пада
«левое плечо 1» (L1). В exe её читают, кроме сбора пикапа (`CollectPickupJustDown` 0x540A70):

- `CPad::GetDisplayVitalStats(ped)` (0x5408B0): L1 в раскладках 0..3, если у педа нет
  `TASK_SIMPLE_USE_GUN` и простейшая задача не `TASK_SIMPLE_GANG_DRIVEBY` (0x3FE).
  `CHud::Draw` (0x58FC00..0x58FC4A) тогда вне машины рисует вместо радара
  `CHud::DrawVitalStats` (0x589650): окно «FEH_STA» (`CMenuManager::DrawWindow`, чёрный 190) от 40 до
  170·sx + 40, строки шрифтом 1 (0.35·sx × 0.9·sy) с полосами `DrawBarChart` 70 × 10 (серые 200,
  с чёрной рамкой): уважение (стат 64, «STAT068»), затем объём лёгких (225, «STAT225») при плавании
  или навык оружия («CURWSKL», типы 22..32, TEC-9 как микро-SMG: целые шаги `StatReactionValue`
  [12 + i]·[46 + i] к 1000, после 999 — полная), выносливость (22), мускулы (23), жир (21),
  сексуальность (25); ниже день недели «DAY_n» шрифтом pricedown справа. Окно на строку выше, если
  есть строка навыка или лёгких. Все множители — float, позиции строк усечены до int16, как в exe.
  Ядро: `Hud::DrawVitalStats` (`Hud.cpp`), окно — `DrawMenuWindow` (`FrontendMenu.h`).
- `CPad::GetWeapon(ped)` (0x540180) и `CPad::WeaponJustDown(ped)` (0x540250): в раскладках 0 и 1
  к кругу (огню) добавляется L1, если у педа есть `TASK_SIMPLE_USE_GUN` (игрок целится: ПКМ),
  простейшая задача — `TASK_SIMPLE_GANG_DRIVEBY` или пед к чему-то прикреплён, и не выставлен
  `bDisablePlayerFireWeaponWithL1`; в раскладке 2 огонь — крест, в 3 — правое плечо 1; ничего при
  `bDisablePlayerFireWeapon` (+0x11B). Поэтому в оригинале ПКМ + Tab стреляет. Ядро:
  `PadInput::GetWeapon/WeaponJustDown(WeaponPed)` (`PadQueries.cpp`); хост передаёт их задаче
  оружия (`ProcessPlayerGun`: `GetWeapon(игрок)` и `GetWeapon(nullptr)`) и броску
  (`ProcessPlayerThrow`) вместо прямого чтения круга; `PlayerWeaponPed` хоста — пед с задачей
  оружия. Ныряние в воде — `WeaponJustDown(ped)` плавающего педа без задачи оружия, то есть
  только круг, как и было.

Хост: строка `Controls: the vital stats window (CHud::DrawVitalStats) opens.` при открытии окна;
сценарии `tab-vital-stats` (Tab 2 с) и `tab-aim-fire` (пистолет, ПКМ 4 с, Tab 2 с: ждёт
`Weapons: shot time=` без ЛКМ).

Проверено: оракул `tools/prepare_camera_zoom_oracle.py` (строки `W`, 3000 случаев:
`GetWeapon`, `WeaponJustDown`, `GetDisplayVitalStats` с педом с задачей оружия, задачей 0x3FE и
другими, прикреплённым, без педа, все флаги, раскладки 0..4 и −1) — всё совпадает; порча
`tests/data/camera_zoom_pad_mutations.json` — 9 из 9 поймано. Оракул управления (7894 строки)
сходится. `DrawVitalStats` перенесён по дизассемблеру, оракулом не проверен (рисование); кадр
оригинала с окном для сравнения не снимался.

Не перенесено (связано с L1 и огнём):

- `CPlayerPed::ProcessControl`: щелчок пустого оружия от первого лица (`AE_FRONTEND_FIRE_FAIL_*`
  у снайперской винтовки и ракетниц по `WeaponJustDown(ped)`) и звук патронов миниган
  (`GetWeapon(ped)`) — их потребителей нет.
- `CTaskSimplePlayerOnFoot::ProcessPlayerWeapon` 0x6859A0: `PlayerHasJustAttackedSomeone` по
  `WeaponJustDown` при захваченной цели — захвата целей (`m_pTargetedObject`) нет.
- Прикрепление педа (`m_pAttachedTo`) и `TASK_SIMPLE_GANG_DRIVEBY`: в хосте их нет, `WeaponPed`
  их не выставляет.
- `CollectPickupJustDown` хост считает по L1 только в раскладке 0 (другие раскладки на PC без
  джойстика не выбираются).

После багов 58–60 в столбце «порт» остаются «нет»: оружие машины (18), перемотка трека (28),
подмиссии и гидравлика (30), турели (38–41), смена цели (42, 43), разговоры (47, 48), команды
группе (49, 50), телефон (16) и кинокамера зума 5 (11) — причины в разделе «Чего нет».
