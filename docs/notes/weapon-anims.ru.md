# Группа движения игрока по оружию в руке (баг 25)

Ветка `claude/weapon-anims-45efb2`. Источник истины — gta_sa.exe 1.0 US; gta-reversed `ProcessAnimGroups`
не перенесла (`plugin::CallMethod`), порт сделан по дизассемблеру.

## Как это устроено в exe

В SA у оружия две разные вещи:

- `CWeaponInfo::m_eAnimGroup` (поле `animGroup` в weapon.dat: colt45, python, rifle, flame…) —
  клипы прицеливания, выстрела и перезарядки. Их уже берёт `CTaskSimpleUseGun` в порту
  (`UseGun.cpp`, `BlendAnimation(info.animGroup, …)`), здесь ничего не менялось.
- `CPed::m_nAnimGroup` игрока — клипы ходьбы, бега, спринта, стойки и старта ходьбы. Его каждый
  кадр выбирает `CPlayerPed::ProcessAnimGroups` (0x6098F0), вызываемая из
  `CPlayerPed::ProcessControl` (0x60F2E7) сразу после `ProcessWeaponSwitch`, после
  `CWeapon::Update` и только если пед не мёртв/не умирает. В порту этого вызова не было:
  `PedAnimGroup` ставился один раз при создании CJ. Это и есть баг 25.

Выбор (по `CWeaponModelInfo::m_weaponInfo` модели **в руке**, `m_pWeaponObject`, а не по типу
текущего оружия):

| Оружие в руке | Группа | Адрес |
| --- | --- | --- |
| ракетницы 35, 36 | 0x39 playerrocket (+жир/мышцы) | 0x609A13 |
| (задача jetpack) | 0x46 playerjetpack, без смещения | 0x609998 |
| бита, лопата, кий 5, 6, 7 | 0x3F playerbbbat (+) | 0x609A0C |
| бензопила 9, огнемёт 37, миниган 38 | 0x42 playercsaw (+) | 0x609A05 |
| дробовик 25, SPAS 27, АК 30, M4 31, винтовка 33, снайперка 34 | 0x3C player2armed (+) | 0x6099FE |
| (балаклава в слоте special) | 0x45 playersneak, без смещения | 0x6099F0 |
| всё остальное, без модели | 0x36 player (+) | 0x6099F7 |

«+» — плюс `GetDefaultPlayerMotionGroup() − 0x36` (обычный / толстый / мускулистый). Ракетница
проверяется раньше jetpack, jetpack раньше остального. Для `m_nPedType == 1` (второй игрок) при
группе 0x36 берётся `m_nAnimType` модели, если он не 0x36 (0x609A1F).

**Пистолеты, SMG, ножи, гранаты оставляют обычную группу player.** То есть CJ с пистолетом и в
оригинале идёт обычной походкой, пистолет опущен в руке; вскинутое оружие при ходьбе есть только
у двуручного (walk_armed), ракетницы, биты, пилы/огнемёта/минигана. Снимок пользователя с
опущенным пистолетом, скорее всего, соответствует оригиналу — нужен кадр оригинала, чтобы
закрыть баг; с M4/дробовиком/ракетницей/битой разница теперь должна быть.

Если `m_fFPSMoveHeading` (CPlayerPedData +0x50) вне (−50°, 50°) (сравнения fcomp, NaN тоже
«вне»), включена мышиная камера 3-го лица (`CCam::Using3rdPersonMouseCam`) и
`CanStrafeOrMouseControl` — группа не пересчитывается, а остаётся текущей, но **ещё раз
сдвигается** на `default − 0x36` (0x609A3B), если она не 0x36. Для толстого/мускулистого CJ
это растёт с каждым кадром — так в exe, порт повторяет (в порту ветка недостижима, см. ниже).

При смене группы `CPlayerPed::ReApplyMoveAnims` (0x609650): для клипов 0, 1, 2, 3, 5 (walk, run,
sprint, idle, walkstart), которые есть на клампе, если `m_hashKey` иерархии не совпадает с
клипом новой группы, — `AddAnimation(group, id)`, новому копируются `m_BlendDelta` и
`m_BlendAmount` старого, старому `|= BLEND_AUTO_REMOVE`, `m_BlendDelta = −1000`.

**Бита, лопата, кий почти не меняют походку.** Имена клипов группы playerBBBat в exe (таблица
0x8A8B7C): `walk_player`, `run_player`, `run_player`, `IDLE_STANCE`, `roadcross`, `walk_start` —
от группы player (0x8A8AA4) отличается только спринт (`run_player` вместо `SPRINT_civi`). Поэтому
при ходьбе с битой `ReApplyMoveAnims` и в exe ничего не заменяет (`0 move clips replaced` — верно);
заменяется только клип спринта, если он на клампе. Сценарий `weapon-anims` держит спринт (клавиша
32) на обеих сменах группы биты, чтобы проверять именно его.

Держание модели одной/двумя руками в exe отдельно не задаётся: модель привязана к кадру правой
руки, а положение второй руки дают клипы группы (player2armed, rocket…) и клипы прицеливания из
`m_eAnimGroup`.

## Что перенесено

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CPlayerPed::ProcessAnimGroups`, первая половина (выбор группы) | 0x6098F0..0x609A54 | `ProcessPlayerAnimGroup` (`PlayerAnimGroups.h/.cpp`) |
| `CPlayerPed::ReApplyMoveAnims` | 0x609650 | `ReApplyMoveAnims` (там же) |
| `CPedClothesDesc::GetIsWearingBalaclava` | 0x5A7950 | `PedClothesDesc::GetIsWearingBalaclava` (`Clothes.h/.cpp`) |

Строка "balaclava" — 0x86718C (exe кладёт её через защищённую заглушку 0x403887, в
дизассемблере видна только `GetUppercaseKey`; совпадает с gta-reversed).

Хост: `SaBootstrapWeaponAnims.cpp`, `UpdatePedAnimGroup` вызывается из `UpdatePedWeapons` после
`CWeapon::Update` (в порту переключение идёт до Update, как и было; порядок exe — Update,
потом переключение — не трогался, это файл другой сессии). Новая группа подгружает блок через
`EnsurePedAnimGroup`, затем `ReApplyMoveAnims` на клампе CJ; `PlayerControl` и `UseGun` читают
`PedAnimGroup` как и раньше. Лог `LogSaWeaponAnims`: строка на каждую смену группы и один раз
список неперенесённого.

## Что не перенесено (лог один раз)

- `CPlayerPedData::m_fFPSMoveHeading` в порту нет (всегда 0), поэтому ветка «мышиный
  стрейф» не достигается; хост передаёт `false` для камеры и стрейфа.
- Задача jetpack не перенесена (`jetPack = false`).
- Вторая половина `ProcessAnimGroups` (0x609A59..): ссылки на анимационные блоки стиля боя
  для оружия ближнего боя (`CPlayerPedData +0x48/+0x4C`, `AddAnimBlockRef`/`RemoveAnimBlockRef`,
  `CStreaming::RequestModel`). Порт грузит блоки при первом использовании (`EnsurePedAnimGroup`),
  счётчиков ссылок нет.
- Толстый/мускулистый CJ: `defaultPlayerMotionGroup` хоста всегда 0x36 (так было и до этой
  ветки), смещения +1/+2 в игре пока не проявляются.
- Балаклава: одежда CJ — только новая игра (`SetNewGameClothes`), гардероба нет.

## Проверка

- `player_anim_groups_executable_comparison` (`-DSA_PLAYER_ANIM_GROUPS_EXE=<gta_sa.exe>`):
  `tools/prepare_player_anim_groups_oracle.py` исполняет настоящую `ProcessAnimGroups` в Unicorn
  на синтетическом CPlayerPed; заменены `Using3rdPersonMouseCam`, `CanStrafeOrMouseControl`,
  `GetClumpModelInfo` (поддельная модель с `GetModelType` и `m_weaponInfo`), `GetTaskJetPack`,
  `GetIsWearingBalaclava`, `GetDefaultPlayerMotionGroup`; `ReApplyMoveAnims` записывается.
  Вторая половина идёт по не-melee ветке без вызовов (вызов функций блоков роняет прогон).
  6000 сцен (текущая группа, курс у границ ±50° и соседние float, NaN, ±inf, типы оружия, тип
  модели не 4, jetpack, балаклава, тип педа, тип анимации модели, тело): **0 расхождений** в
  группе и вызове `ReApplyMoveAnims`.
- Мутации (`tests/mutations/player_anim_groups.json`, `tools/mutation_check.py`): 8 из 8
  пойманы, 6 из них — только оракулом (поведенческие проверки проходили).
- `player_anim_groups_behavior`: выбор групп по оружию, порядок проверок, балаклава, стрейф,
  второй игрок; `ReApplyMoveAnims` на стоковых группах 0x36 → 0x3C с синтетическими клипами
  (замена walk и idle, копия смешивания, затухание старого).
- `ReApplyMoveAnims` оракулом exe не сверялась (только поведенческая проверка по дизассемблеру).
- `SaUnreal Win64 Development` компилируется; ядро (`build/headless`, Release) собирается целиком. Сценарий `weapon-anims` в
  `tools/scenarios.json` (бита → пистолет → M4 → ракетница) добавлен, но **не запускался**;
  игра и пакет не проверялись.
