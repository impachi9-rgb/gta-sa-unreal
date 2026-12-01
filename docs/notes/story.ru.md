# Сюжет: где останавливаются миссии

Ветка `claude/frosty-aryabhata-97d9a0`. Список «миссия → где стоит → чего не хватает». Адреса
миссий — VM-адреса блока миссии (`python tools/scm_decode.py <main.scm> <commands.tsv> --mission N
--names <gta-reversed>/source/game_sa/Enums/eScriptCommands.h`; `--names` добавлен этой веткой и
печатает имена команд рядом с опкодами).

Номера миссий в `main.scm` (их видно по SCRIPT_NAME): 2 INTRO («In the Beginning»), 11 INTRO1
(«Big Smoke»), 12 INTRO2 («Ryder»), 13 SWEET1 («Tagging Up Turf»), 14 SWEET1B («Cleaning the
Hood»), 15 SWEET3, 16 SWEET2.

## Миссии

| Миссия | Где стояла | Что сделано | Что ещё мешает |
|---|---|---|---|
| INTRO | 0x0333A3: `IS_CHAR_IN_CAR` игрока и BMX — хост всегда отвечал «нет» | игрок в машине скрипта (актор машины игрока = актор машины скрипта), позиция игрока в машине = позиция машины (LocateCharCommand 0x486D80) | — : проверено в игре (сценарий `story-intro-pilot`): CJ садится на BMX, `intro ends at 26183 ms`. Как и в оригинале, «In the Beginning» кончается посадкой на велосипед (LOCATE 30×30×3 у места BMX в машине); дорога к Grove Street — уже свободная игра до INTRO1 |
| INTRO1 | — (в игре не запускалась) | IS_CHAR_ON_ANY_BIKE, GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS, GET_CLOSEST_CAR_NODE (+ флаг сравнения) | **банда едет через `TASK_CAR_DRIVE_TO_COORD` (27 мест)**: у хоста нет ИИ водителя (CTaskComplexDriveToPoint, CAutoPilot, CCarCtrl::SteerAICar*), велосипеды банды стоят. Групповых команд в INTRO1 нет |
| INTRO2 | — | IS_PLAYER_WEARING (ключ текстуры одежды) | CREATE_OBJECT/ATTACH_OBJECT_TO_OBJECT (хоста объектов скрипта нет), FX-системы, двери/интерьеры |
| SWEET1 | ждала бы 100 % тегов: GET_PERCENTAGE_TAGGED_IN_AREA отвечал 0 | CTagManager целиком, распыление баллончиком (CWorld::SprayPaintWorld) | альфа тега на экране не рисуется; CGarages::TriggerMessage (TAG_ONE/TAG_ALL) — только в лог |
| SWEET1B | после первой цели | — | группы педов: CTaskComplexBeInGroup, CPedGroupIntelligence, следование строем (0x696940), атака группы |

Групповые задачи (CPedGroupIntelligence, CTaskComplexFollowLeaderInFormation) в INTRO, INTRO1,
INTRO2 и SWEET1 не нужны: ни одной команды групп в этих миссиях нет. Первая миссия с группами —
SWEET1B (SET_GROUP_MEMBER, рекрутинг).

## Баг 226: «за CJ не едет машина балласов и ребята на великах»

Это INTRO1 («Big Smoke»), не INTRO: в INTRO нет ни банды, ни балласов (её машины — полицейская
машина 596 по записям 706/707 и случайные машины фона, TASK_CAR_DRIVE_TO_COORD 0x032472). В INTRO1:
- BMX банды 37/76/77/78 (модель 481): цепочки TASK_CAR_DRIVE_TO_COORD (ped −1 — в последовательности,
  режим 0, стиль 2, скорость 8..25), SET_CAR_STRAIGHT_LINE_DISTANCE 30; позже записи 205/206;
- Voodoo балласов 51 (412): запись 201, затем TASK_CAR_MISSION (миссия 29, цель — велосипед CJ 69),
  TASK_CAR_DRIVE_TO_COORD к точке за CJ, TASK_DRIVE_BY пассажира 52.
Нужен ИИ водителя (не перенесён, в gta-reversed не разобран):
CCarCtrl::SteerAICarWithPhysics 0x437C20 → _OnlyMission 0x436A90 (switch по
CAutoPilot::m_nCarMission +0x3BA) → SteerAICarWithPhysicsFollowPath 0x434900 (узлы +0x3A4/+0x3A6,
полосы, PickNextNodeAccordingStrategy, светофоры) и SteerAICarWithPhysicsHeadingForTarget 0x433280
(FindAngleToWeaveThroughTraffic для стилей 2/5/6, FindMaxSteerAngle, FindSpeedMultiplier);
задачи CTaskComplexCarDriveToPoint / CTaskComplexCarDriveMission; CTaskSimpleCarDriveBy.
Порядок переноса: (1) CAutoPilot + HeadingForTarget с помощниками и оракулом, хост кормит
руль/газ/тормоз в физику машины скрипта — педы скрипта поедут по прямой к точкам;
(2) FollowPath и выбор узлов; (3) задачи TASK_CAR_DRIVE_TO_COORD / TASK_CAR_MISSION; (4) drive-by.

## CTagManager (ядро `TagManager.h`, хост `SaBootstrapTags.cpp`)

| Функция | Адрес |
|---|---|
| CTagManager::AddTag / SetAlpha(CEntity&) / UpdateNumTagged | 0x49CC90 / 0x49CEC0 / 0x49CDE0 |
| SetAlphaInArea / GetPercentageTaggedInArea / GetNearestTag | 0x49CFE0 / 0x49D0B0 / 0x49D160 |
| CWorld::SprayPaintWorld | 0x565B70 |
| case 0x0702 / 0x0703 (прямоугольник), 0x07A6 | в 0x496E00: 0x498BE0 / 0x498CA4 / 0x498D79 |

- Тег — здание с флагом IDE IS_TAG (0x100000), до 150 штук; «закрашен» — альфа > 228.
- Прямоугольник команд: пары x и y меняются местами, только если первая строго больше;
  границы включены.
- Процент: FILD/FIDIV/FMUL 100.0f при точности x87 24 бита, затем `_ftol`. Ни одного тега в
  области — 0/0 = NaN, `_ftol` через FISTP qword даёт младшую половину неопределённого целого: 0.
- SetAlpha показывает TAG_ONE (n из всех) или TAG_ALL, только когда тег перешёл порог 228 и
  широкоэкранных полос нет. SET_TAG_STATUS_IN_AREA: ненулевой статус — альфа 255.
- Баллончик: +8 альфы за срабатывание (int16 0x8CDEF0), предел 255; результат 2 — тег
  дошёл до 255, 1 — тег найден, 0 — нет. outDir — forward последнего тега.
- Хост: теги читаются при первом обращении (скрипт или баллончик) из `maps/default.dat`,
  `maps/gta.dat` (IDE, затем базовые IPL) и потоковых IPL из `maps/streaming.json`.

Отклонения и не перенесено:
- Порядок тегов — базовые IPL, затем потоковые; в exe — порядок загрузки IPL-хранилищем. От
  порядка зависит только выбор из двух равноудалённых тегов в GetNearestTag.
- SprayPaintWorld в exe берёт первые 15 объектов CWorld::FindObjectsInRange (здания в порядке
  секторов, не только теги); порт смотрит только теги в порядке массива. Расходится, лишь когда
  в радиусе распыления больше 15 зданий.
- Альфа тега на экране (баг 287): `CTagManager::RenderTagForPC` (0x49CE40) ставит второму
  материалу атомика (`materials[1]`, слой Грув поверх тега чужой банды) альфу цвета
  `(u8)(a * a / 255)` от user value атомика (= альфа тега). На новой игре все теги 0 (AddTag),
  слой не виден. Хост (`DrawTags`) отдаёт альфу каждого тега стримеру
  (`FSaWorldStreamer::SetLayerAlpha` по модели и позиции из IPL); стример рисует такую расстановку
  отдельным компонентом, у которого слот 1 — MID с `BaseColorFactor.a` = альфа. Раньше слой
  рисовался непрозрачным, и теги выглядели закрашенными. Теги теперь читаются на первом кадре.
  Не проверено: каким материалом импортирован слот 1 у `tag_*` (если не `M_GtaWorld_Alpha` —
  предупреждение в лог, альфа тогда только обрезает); без стримера теги рисуются как в карте.
  CGarages::TriggerMessage — в лог, как у пикапов.
- GET_NEAREST_TAG_POSITION без тегов: в exe чтение перед массивом, порт отвечает 0,0,0 и пишет
  предупреждение.

Проверки: `tags_behavior` (вручную: 32 срабатывания до 255, TAG_ONE/TAG_ALL, полосы, границы,
0/0) и `tags_executable_comparison` (оракул `tools/prepare_tags_oracle.py`, Unicorn, 6000
случаев: процент, ближайший тег, альфа в области, SetAlpha с сообщением) — совпадают все.
Пять намеренных поломок: `>` → `>=` у порога, `<` → `<=` в GetNearestTag, сообщение под
полосами, границы прямоугольника не включены — пойманы (4); замена float на double в проценте
не поймана: на наборах до 30 тегов результаты совпадают (точность проверена только чтением
кода). SprayPaintWorld оракулом не покрыт (FindObjectsInRange — секторы мира).

## Другие команды

- IS_CHAR_IN_CAR / IS_CHAR_SITTING_IN_CAR / STORE_CAR_CHAR_IS_IN для игрока: машина скрипта,
  чей актор — машина игрока. IS_CHAR_SITTING_IN_CAR в exe ещё исключает посадку и высадку —
  у игрока порта флаг «в машине» ставится по окончании посадки, так что разницы нет.
- IS_CHAR_ON_ANY_BIKE (0x047A): машина — мотоцикл или BMX.
- GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS (0x04C4): матрица педа × смещение (TransformPoint). Для
  игрока в машине — матрица машины (в exe — матрица сиденья; матрица педа порта за машиной не
  следует). Для педа скрипта — поворот на его курс.
- IS_PLAYER_WEARING (case 0x48C7D7): `m_anTextureKeys[part] == GetUppercaseKey(label)`
  (смещение 0x28 в CPedClothesDesc — ключи текстур, не моделей).
- GET_CLOSEST_CAR_NODE (case 0x47FBDE, номер case подтверждён таблицей переходов 0x480F10):
  z ≤ −100 — земля; FindNodeClosestToCoors(машины, 999999.88, выключенные узлы тоже) и
  FindNodeCoorsForScript; флаг сравнения — найден ли узел, без узла 0,0,0. Отклонение: в exe
  последний аргумент 0 добавляет поиск по областям интерьеров 0x40..0x47 — в порту их нет.
  Нужен потоковый мир (`Streamed->Paths`); без него — предупреждение и «не найдено».

- HAS_CHAR_GOT_WEAPON для игрока — слоты CJ (`PedWeaponSlots`: баллончик из пикапа SWEET1
  виден скрипту); GIVE_WEAPON_TO_CHAR игроку кладёт оружие в слот (CPed::GiveWeapon), что case
  делает с текущим оружием — не прочитано, пишется в лог один раз.

## Автопилот сюжета `-SaStoryPilot`

Тестовый игрок для прогонов за кадром, не игровая система (`FSaScriptWorld::FStoryPilot`):
- скрипт миссии 3 с спрашивает `IS_CHAR_IN_CAR` игрока и машины скрипта → игрок ставится в
  1,5 м от машины и нажимается кнопка посадки (дальше — обычная задача посадки игры);
- `LOCATE_CHAR_*` игрока ложен 5 с, машин не ждут, управление у игрока → игрок (или его машина)
  переносится в центр самой маленькой такой области, на землю;
- игрок в машине скрипта дальше 60 м от такой области сначала едет туда сам: пилот даёт ему
  `TASK_CAR_DRIVE_TO_COORD` (режим 0, скорость 16, стиль 2), машину ведёт ИИ, как у задач вождения
  игрока; перенос — только если поездка кончилась, а область всё ещё нужна (раз на область). Так
  происходит то, что миссия делает по дороге: в INTRO1 — погоня балласов (баг 257, ADR 0127).
Каждое действие пишется в лог строкой `Story pilot: ...` — видно, что пропущено. Вопрос, не
заданный 0,5 с, забывается; между действиями не меньше 3 с. Считаются только вопросы скрипта
миссии (`ScriptVm::CurrentScript()->isMission`): фоновые потоки (аэропорт, краны, триггеры)
опрашивают позицию игрока постоянно, и первый вариант автопилота таскал CJ по их областям.

## Проверки в игре

- `story-intro-pilot` (новая игра, пропуск PROLOG1 на 3 с, `-SaStoryPilot`): прошёл, INTRO
  кончается на 26 с после посадки на BMX.
- `run_scenarios.ps1 -Changed` (19 сценариев) на пакете ветки: 15 прошли; fight-kick и
  shoot-ped упали при выходе движка (assert ModuleManager, код 777003) и на повторе прошли;
  shop-ammu-menu падает так же на пакете main (не эта ветка).

## INTRO1: задачи скрипта для игрока (баг 233)

Начало INTRO1 (миссия 11, 0x31293…0x314EA): CLEAR_CHAR_TASKS + CLEAR_CHAR_TASKS_IMMEDIATELY
игрока, SET_CHAR_COORDINATES к машине Смоука (peren, локальная 41), TASK_ENTER_CAR_AS_DRIVER
игрока и TASK_ENTER_CAR_AS_PASSENGER Смоука ($130), ожидание обоих в машине (0x31483), затем
TASK_CAR_DRIVE_TO_COORD игроку (10.0, режим 0, стиль 2) до конца диалога (локальная 86 = 4).

- `-SaLaunchMission` запускает INTRO1, когда CJ ещё на BMX из INTRO. CLEAR_CHAR_TASKS_IMMEDIATELY
  в exe высаживает педа сразу: CTaskSimpleCarDrive::MakeAbortable (0x63C670) при приоритете
  IMMEDIATE создаёт CTaskSimpleCarSetPedOut к двери ComputeTargetDoorToExit и выполняет его
  ProcessPed. Хост (`ScriptSetPlayerOutOfVehicle`) ставит CJ у этой двери на землю;
  PositionPedOutOfCollision не портирован. Раньше CJ оставался на BMX и пилот не мог сесть.
- TASK_ENTER_CAR_AS_DRIVER игроку — собственная задача входа игрока (как по кнопке) с машиной
  скрипта вместо ближайшей. Предел времени задачи (после него exe сажает педа сразу) не портирован.
  TASK_ENTER_CAR_AS_PASSENGER игроку — не портирован (лог).
- TASK_CAR_DRIVE_TO_COORD / TASK_CAR_MISSION игроку в машине задачи: CTaskComplexCarDrive ведёт
  её ИИ скриптовых машин (`SteerScriptCar`), управление SteerAICarWithPhysics заменяет пад в шаге
  машины игрока. Статус машины игрока остаётся STATUS_PLAYER хоста. Игроку вне машины — не
  портировано (лог).

## Не проверено

- SWEET1 в игре: автопилот не распыляет баллончик, теги в кадре не проверены; CTagManager
  проверен оракулом и тестами ядра.
- Задачи групп (SWEET1B) и ИИ водителя (INTRO1) — не начаты.

## Headless-автопилот сюжета (`script_vm_main --pilot`, `tests/script_story_pilot.h`)

Тестовый игрок без движка, правила как у `-SaStoryPilot`: машина, которую миссия ждёт 3 с, —
игрок садится; область 5 с — переносится; теги — распыляет; объект — стреляет; пед с вражеской
меткой (или в машине с ней) — убит; пустая машина под `NOT IS_CAR_DEAD` — взорвана; группа игрока
ходит и ездит с ним (задачи групп не перенесены); TASK_PLAY_ANIM — 2 с; интерьеры — настоящий
`EntryExitManager` ядра по enex из IPL `gta.dat`; GET_AREA_VISIBLE 5 с — вход в ближайший маркер.
Каждое действие — строка `pilot ...`. `PILOT_DEBUG=1` печатает ожидания, `--print-global <offset>`
печатает глобал в конце (стадия миссии).

Время пилота как у игрока (иначе миссии ломаются на таймерах подсказок и диалогов): перенос в
область — не раньше времени пути (не меньше 5 с; 20 м/с в машине, 7 м/с пешком), из интерьера —
сначала выход через его маркер; в одну и ту же область — не чаще раза в 60 с (боковые проверки
вроде Pay 'n' Spray в SWEET4 иначе тянут к себе); цель с вражеской меткой убивается через 10 с
вопросов и забывается только через 15 с без них (SWEET4 спрашивает о банде раз в ~9 с); вход в
интерьер по GET_AREA_VISIBLE — только когда миссия больше ничего не ждёт; машину игрока, о
которой спрашивают NOT IS_CAR_STOPPED / IS_CAR_STOPPED 3 с без обратного вопроса, он трогает
или останавливает (drive-by SWEET4 на ходу). Мир odd-jobs (`ScriptOddJobs`) у пилота свой.

SWEET4: стадия 5 стояла из-за модели камеры пилота, не из-за порта. Банды 2-4 (педы 419..430)
создаются, только когда точка банды не на экране и игрок дальше 25 м (0x033DD8: NOT
IS_POINT_ON_SCREEN точки 455/473/491 радиус 4.0 и NOT LOCATE_CHAR_ANY_MEANS_3D радиус lvar 85 =
25.0), а `IsSphereVisible` пилота отвечал «видно» всегда. Теперь камера пилота
(`State::SphereVisible`): у игрока, смотрит туда, куда он последний раз переместился, ±43°
по горизонтали (FOV 70 при 4:3); пока он никуда не перемещался — видит всё. Порт команды не
менялся (0x00C2 в exe — TheCamera.IsSphereVisible, у пилота нет камеры). Хост отвечает настоящей
камерой; в игре это не проверено. Отладка: `--print-local <n>` печатает локальную миссии.

| Миссия | Результат | ctest |
|---|---|---|
| SWEET1 | пройдена (SWEET_1) | scenario_story_sweet1 |
| SWEET1B | пройдена | scenario_story_sweet1b_pass |
| SWEET3 | пройдена (SWEET_3) | scenario_story_sweet3 |
| SWEET2 | пройдена (SWEET_2) | scenario_story_sweet2 |
| SWEET4 | пройдена (SWEET_4) | scenario_story_sweet4 |
| SMOKE_1 (TWAR7, №27) | пройдена | scenario_story_smoke1 |
| RYDER_1 (GUNS1, №24) | ночь, маска, вход в дом проходят; после ~165 с цикл ящиков (0x037250…) пилоту ничего не спрашивает, к рассвету провал RYD1_96 (ящиков ≤ 3) | — |
| SWEET_5 / RYDER_3 / SMOKE_2 | стоят на неперенесённых 08FB / 03F4 / 077C | — |

Перенесено (`ScriptCommandsStorySweet.cpp`, case-адреса в комментариях): 04FC, 03BF, 01F3; для
SWEET4: 08EA, 099E, 072C, 0335, 0407, 0657, 0697, 0698, 04E1, 0672, 0637, 06E3, 05DB, 06C7.
00C2 01C1 03C0 0495 04AD 0509 056C 0602 после слияния с main — у `ScriptCommandsOddJobs.cpp`
(регистрируется позже); наши копии удалены. Замечание к ним: IS_CAR_STOPPED (exe:
`m_fMovingSpeed <= 0.01f * min(ms_fTimeStep, ms_fOldTimeStep)`, 0x4861F0) и IS_CAR_ON_FIRE
(`m_pFire` или автомобиль с GetEngineStatus >= 225, или `m_fHealth < 250.0f`, 0x48AF33) там
отданы хосту целиком — формулу лучше держать в ядре. Хост: ничего нового; новые новые методы мира — нейтральные умолчания с логом (физики скриптовых
машин, панелей, огня, камеры-сферы, переключателей популяции на хосте нет). 03C0 без машины
даёт −1 (в exe — GetRef(null)). Тесты: script_vm_behavior (мутации: 5 из 5 пойманы для первой
партии; команды SWEET4 тестами поведения не покрыты). `tools/exe_case.py` — листинг case по опкоду.
Не проверено: Unreal-сборка, игра.

### После SWEET4 (`ScriptCommandsStoryLs.cpp`, мир `ScriptStory` в `ScriptWorldStory.h`)

Номера миссий для `--launch`: SWEET_5 = HOODS5 (18), SWEET_6/7 = 19/20, RYDER_1 = GUNS1 (24),
RYDER_3/2 = 25/26, SMOKE_1 = TWAR7 (27), SMOKE_2/3/4 = 28/29/30.

Перенесено (case-адреса в комментариях): 00BF, 08F5, 08F6, 0294, 07EE, 06DB, 0951, 060F, 09F5,
03A1, 03FE, 087D, 0940, 06AE, 074A, 075B, 0826, 01F7 и для SMOKE_1 0563, 0172, 0221, 02CB, 0364,
0470, 051C, 05B9, 0648, 0667, 072B, 0816, 091D, 09E0, 0A35, 0A36, 09F4. В ядре: GET_TIME_OF_DAY
(часы, минуты байтами), GET_CHAR_HEADING (×57.295776, ±360 как в exe), сортировка углов 091D,
земля для DRAW_SPHERE при z ≤ −100, SET_GROUP_FOLLOW_STATUS (`PedGroups::Group::
membersEnterLeadersVehicle`, CPedGroup +4), SET_RADAR_ZOOM / DISPLAY_HUD (`ScriptStory::radarZoom`,
`displayHud` — CTheScripts 0xA444A3 / 0xA444A0). 074A — тот же код, что 0709 (общий
AddCharDecisionMakerEventResponse). Остальное — методы `ScriptStory` с нейтральными умолчаниями
и логом; хост их не реализует (кроме GET_TIME_OF_DAY: часы `Mode.Clock`). ID маркера DRAW_SPHERE в
exe — адрес скрипта + IP; в порту — (слот скрипта << 24) ^ IP.

Пилот: часы `GameClock` (1000 мс/мин с 12:00, SET_TIME_OF_DAY их ставит); TASK_PLAY_ANIM и
TASK_ENTER_CAR_* / TASK_WARP_CHAR_INTO_CAR_AS_PASSENGER внутри последовательности выполняются, когда
педа до них доходит (анимация 2 с, остальные задачи по 1 с); HAS_CHAR_SPOTTED_CHAR — ближе 50 м;
IS_CHAR_ON_SCREEN — камера пилота. Тесты: script_vm_behavior (StoryLsCommands; мутации: 4 из 4).

Для RYDER_1 ещё перенесено: 0174, 01E4, 0360, 0361, 03B1, 0397, 04E7, 059C (таймер ядра), 05C2,
05C8, 05D9 (время −2 → −1, −1 → 50000), 0635, 0737, 07E7 (режим 0 → −1, 1 → 415), 0855, 08E9, 0972,
0A31. Пилот: одежда вне магазина (IS_PLAYER_WEARING), окно подсказки (5 с, PRINT_HELP_FOREVER — до
CLEAR_HELP), кнопка пада 0, которую миссия читает 2 с, нажимается на 100 мс; объект, о котором 3 с
спрашивают IS_CHAR_HOLDING_OBJECT, игрок берёт и носит; машины, в которых сидел игрок, пилот не
взрывает. Где стоит RYDER_1, не разобрано до конца: декодер `scm_decode.py` печатает параметры
массивов (тип 8) сырыми, адреса переходов в цикле ящиков проверить по трассе.
