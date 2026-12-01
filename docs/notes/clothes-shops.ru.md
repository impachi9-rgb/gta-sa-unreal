# Магазины одежды, парикмахерские, тату-салоны, гардероб

Ветка `claude/intelligent-knuth-43b0f9`. Источник истины — дизассемблер `gta_sa.exe` 1.0 US.
Задача: Binco, ProLaps, SubUrban, Victim, Zip, Didier Sachs, парикмахерские, тату-салоны и
гардероб в убежищах, как в exe.

## Что уже было перенесено (проверено перед работой)

- `CPedClothesDesc`, `CClothes`, `CClothesBuilder` (тело CJ из частей, текстуры, татуировки) —
  `docs/notes/clothes.ru.md`, оракул `clothes_executable_comparison` (вся сборка exe в Unicorn).
- `CShopping` (цены, магазины, покупка одежды/стрижки/тату с заменой статов старого предмета,
  уважение и сексуальность ×10 в статах 0x42/0x50, бюджеты 0x0E/0x1F/0x1E) и `CMenuSystem` —
  `docs/notes/shops.ru.md`, оракул `shops_executable_comparison` (535 покупок с одеждой).
- Влияние на статы: `CStats::UpdateRespectStat` (стат 66 ×0.03) и `UpdateSexAppealStat` (стат 80
  ×0.5) — `docs/notes/stats.ru.md`, хост зовёт их каждый шаг (`SaBootstrapStats.cpp`).
- Все команды `clothes.scm`, `barber.scm`, `tattoo.scm`, `wardrobe.scm` есть в ядре:
  `tools/scm_script_coverage.py … clothes.scm barber.scm tattoo.scm wardrobe.scm --per-script`
  даёт 0 непортированных из 112/114/121/98. BUILD_PLAYER_MODEL пересобирает тело в хосте
  (`docs/notes/script-brains.ru.md`).
- Запуск: поток MAIN `INTMAN` по имени входа (094B/08F9): `CSCHP`, `CSEXL`, … → `clothes.scm`;
  `BARBERS`, `BARBER2/3` → `barber.scm`; `TATTOO`, `TATTO2/3` → `tattoo.scm`; `CHANGER`
  (комната-гардероб убежища, main.scm 0x25E61) → стримовый скрипт 63 (`wardrobe.scm`).

## Что мешало: анимации CJ из скриптов

Все четыре скрипта ставят CJ в кабинку/кресло командой TASK_PLAY_ANIM_NON_INTERRUPTABLE
на игрока (`CLO_IN`, `CLO_POSE_IN/LOOP/OUT`, `CLO_BUY`, `CLO_OUT` блока CLOTHES; `TAT_SIT_*_P`,
`TAT_BACK_SIT_*_P` блока TATTOOS; `BRB_SIT_LOOP` и др. блока HAIRCUTS) и ждут, пока
GET_CHAR_ANIM_CURRENT_TIME игрока станет 1.0 (`clothes.scm` 0x0D24..0x0D42). Хост не выполнял
скриптовые задачи игрока («the player's scripted tasks are not ported»), поэтому магазин
вставал на входе в кабинку, меню не открывалось.

### Ядро (`Source/SaGameCore/Public/ScriptNamedAnim.h`)

| Функция | Адрес | Что |
| --- | --- | --- |
| `PlayAnimScriptFlags` | 0x1569513..0x1569576 (`CRunningScript::PlayAnimScriptCommand`) | флаги клипа: всегда partial (0x10); looped при loop или при времени > 0 без lockFinal; lockX → 0x40, lockY → 0x80; без lockFinal — 0x8 (удалить в конце); 0x0A1A → 0x400 |
| `PlayAnimScriptInterruptable` | 0x1569485, 0x15694CC | только 0x0812 снимает «прерываемость» |
| `FindAssociationByName` | 0x4D6870 `RpAnimBlendClumpGetAssociation(clump, name)` | первая ассоциация по `GetUppercaseKey` имени |
| `AnimProgress` | 0x4917DC | `currentTime / totalTime` в float |
| `AbortNamedAnimImmediately` | 0x61A790 `CTaskSimpleAnim::MakeAbortable`, приоритет 2 | флаг 4 (BLEND_AUTO_REMOVE), partial — дельта −1000 |
| `ReleaseNamedAnim` | 0x61A6F0 `~CTaskSimpleAnim` | флаг 4; без удержания последнего кадра и при blend > 0, delta ≥ 0 — дельта −4 |

### Хост (`Source/SaUnreal/Private/SaScriptPlayerAnim.cpp`)

- TASK_PLAY_ANIM(_NON_INTERRUPTABLE) на игрока: блок читается сразу (`RequestAnimation`, как у
  скриптовых педов), клип ставится на `PedClump` через `CAnimManager::BlendAnimation` (0x4D4410)
  с флагами `PlayAnimScriptFlags` и дельтой скрипта; предыдущий клип задачи отпускается
  (`ReleaseNamedAnim`). Клип обновляется вместе с остальными клипами CJ в `UpdatePed` (шаг 30 Гц).
  Строка журнала `Scripts: the player plays <clip> of <block> (flags 0x…, delta …)`.
- CLEAR_CHAR_TASKS(_IMMEDIATELY) на игрока: `AbortNamedAnimImmediately`.
- IS_CHAR_PLAYING_ANIM / GET_CHAR_ANIM_CURRENT_TIME на игрока: любой клип клампа CJ с этим
  именем (как exe), раньше всегда «нет».

## Что не перенесено (пишется в лог один раз)

- Время задачи (`CTaskSimpleRunNamedAnim::ProcessPed` 0x61BF20 не прочитан): клип с временем > 0
  играет без него. В этих четырёх скриптах время всегда −1.
- Девятый аргумент `CTaskSimpleRunNamedAnim` (удержание последнего кадра, 0x61A9B4) кладётся в
  защищённой части PlayAnimScriptCommand, которая не прочитана: принят lockFinal (допущение).
- CLEAR_CHAR_TASKS (не немедленный) хост и раньше вёл как немедленный; для игрока так же.
- Полный (не partial) клип при отмене: exe смешивает ANIM_IDLE группы движения на 1000; скрипты
  дают только partial, хост пишет в лог.
- Скриптовые объекты хоста: CREATE_OBJECT(_NO_OFFSET), DELETE_OBJECT, SET_OBJECT_HEADING,
  PLAY_OBJECT_ANIM / IS_OBJECT_PLAYING_ANIM / GET_OBJECT_ANIM_CURRENT_TIME — у хоста нет объектов,
  созданных скриптом (только объекты карты). Значит, нет шторки/двери кабинки (`clothes.scm`,
  `wardrobe.scm`, анимации `CLO_POSE_*_O`) и кресла тату-салона с мастером на нём
  (`tattoo.scm`, ATTACH_CHAR_TO_OBJECT, `TAT_*_O`). Скрипты проверяют DOES_OBJECT_EXIST и идут
  дальше без них. Для exe: CREATE_OBJECT (0x46976F) при z ≤ −100 берёт землю
  (`FindGroundZForCoord`), прибавляет `GetDistanceFromCentreOfMassToBaseOfModel` (0x536BE0: −min.z
  коллизии), тип объекта 2 (миссия) или 6 (внешний скрипт); 0x029B (0x47F4F1) — без прибавки.
- Спрайты тату-салона (LD_TATT, DRAW_SPRITE/DRAW_RECT), DISPLAY_RADAR — значения по умолчанию.
- Скриптовые педы (не игрок) по-прежнему ставят клип с флагами Playing|Looped
  (`SaScriptPeds.cpp`), а не `PlayAnimScriptFlags`; перевод их на флаги exe меняет уже проверенный
  `shop-ammu-buy` и оставлен отдельной задачей.
- `CWanted::ClearWantedLevelAndGoOnParole` после одежды/стрижки (`docs/notes/shops.ru.md`).

## Проверки

- `script_anim_behavior` (без exe): флаги вызовов скриптов (`CLO_IN`, `CLO_POSE_LOOP`), поиск без
  учёта регистра, прогресс 1.0 в конце, отмена и отпускание клипа.
- `script_anim_executable_comparison` (`-DSA_SCRIPT_ANIM_EXE=…/gta_sa.exe`,
  `tools/prepare_script_anim_oracle.py`): блок флагов exe в Unicorn на 540 сочетаниях
  (3 команды × loop 0/1/7 × lockX × lockY × lockFinal 0/1/2 × время −2/−1/0/1/2500) —
  0 расхождений. Мутации «время ≥ 0», «lockX/lockY местами», «0x400 для 0x0812», «0x8 только
  без loop» — пойманы все 4 (12, 270, 360, 120 расхождений).
- Сценарии (не запускались, ждут партии): `shop-binco-changing-room` (вход CSCHP в Ganton,
  кабинка, `the player plays CLO_IN`, меню открыто) и `shop-binco-buy` (HESOYAM, четыре Space,
  `CLO_BUY`, пересборка тела). Тайминги нажатий подобраны по `shop-ammu-buy`, не проверены.
- Не проверено: сборка Unreal (по брифу не собиралась), игра, как поза CJ выглядит под partial
  клипом поверх idle.
