# Статистика игрока — CStats

Основа ветки: `main` на `61f015935f3ab45d931bec0f309febcf1865e992`.
Реализация `Stats.cpp` прочитана из инструкций локального `gta_sa.exe` 1.0 US;
тела функций gta-reversed не являются эталоном. Ничего из установки GTA или
пользовательских сохранений не записывается в репозиторий и не изменяется.

## Эталон и карта имён

- SHA-256 exe: `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
- gta-reversed: `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`, только имена, адреса и
  соответствие полей. SHA-256 `source/game_sa/Stats.cpp`:
  `2ba4fbaddc008704504e41d01a68b49c4237a3846c3ed64940da24a8ed64b5dd`;
  `Stats.h`: `06ea5fa42ae006428bd2d2fe505f68e7f2506cd207f46d6b96f57c930abf1e44`.
- `ar_stats.dat`: `3f8a184d088dc25e166ff0bb067286b5dcac2398de21d3bb4e00b43956d31d25`.
- `statdisp.dat`: `e16ec576f165882c82524e12d05a3ca42f321a17f53675f44ef031a6f2613f72`.

## Адреса и перенесённое состояние

| Адрес | Функция / данные |
|---|---|
| `0x55C0C0` | Init |
| `0x558E30`, `0x558E40`, `0x55A070` | IsStatFloat, GetStatValue, SetStatValue |
| `0x55C180`, `0x559FA0`, `0x55D090` | IncrementStat, DecrementStat, ModifyStat |
| `0x559630`, `0x55B900`, `0x559730` | IsStatCapped и реакции изменения |
| `0x559860`, `0x5599B0` | LoadStatUpdateConditions, LoadActionReactionStats |
| `0x559760`, `0x55B980`, `0x5595F0` | CheckForStatsMessage, DisplayScriptStatUpdateMessage, порог уважения |
| `0x55C470`, `0x55C660`, `0x55C6F0` | жир/мышцы/здоровье от активности, спринт, бег |
| `0x55C780`, `0x55C990` | велосипед, плавание и подводное дыхание |
| `0x55CAC0`, `0x55CC00`, `0x55CD60` | автомобиль, полёт, мотоцикл |
| `0x55CEB0`, `0x55CFA0` | попадания оружием, Fighting |
| `0x55CFC0`, `0x55D030` | Respawn, AddToHealth |
| `0x559AF0` | все 16 GetFatAndMuscleModifier и ветка default |
| `0x55BC50`, `0x55BF20` | формула уважения и финальная формула сексапильности |
| `0x559080`, `0x5591E0`, `0x559A50` | число криминального рейтинга, процент прохождения, допустимый размер группы |
| `0x559540`, `0x559560` | ConvertToMins / ConvertToSecs |
| `0x5D3B40`, `0x5D3BF0` | Save / Load |
| `0xB79380`, `0xB79000` | StatTypesFloat[82], StatTypesInt[223] — int ID начинается с 120 |
| `0xB78200`, `0xB794D0` | 128 условий сообщений и количество загруженных строк |
| `0xB78F10` | 59 float из ar_stats.dat |
| `0xB794D8..0xB79514`, `0xB79534` | 16 счётчиков активности и фаза сообщения о теле |
| `0x8CDEC8`, `0x8CDEC4` | предыдущий результат и порог сообщений уважения |
| `0xB78E90`, `0xB78A00`, `0xB78E58`, `0xB78CC8` | убитые типы педов, последняя миссия, радио, попытки миссий |

Перенос сохраняет порядок float-операций x87 с PC=24. Integer-статы хранятся как
int32, но Set и величина Increment/Decrement проходят через младшие **int16**
после native ftol. Init устанавливает MaxHealth=569 и Stamina=100, а не нули для
всех полей; он сбрасывает только девять из шестнадцати счётчиков. Сброс текущих
миллисекунд CTimer вынесен в хост перед Clock::Initialise.

Проверка порога накопления выполняется **до** прибавления времени, со строгим
`counter > seconds * 1000`. Велонавык округляет прибавку вверх через `0x823820`:
при timestep 50/30 прибавка 49,5 становится 50. Это не заменено округлением к
нулю. Реакции на изменение стамина/лёгких проверяют младший байт ID; потеря
жира на 23 срабатывает при **отрицательной** Energy. При Respawn native код
увеличивает MaxHealth, хотя передаёт в HUD признак уменьшения. Эти особенности
сохранены и проверены.

## Потребители

- `PedWeaponOwner` передаёт реальное значение ID 69..79 в уже перенесённый
  GetWeaponSkill. Tec9 использует тот же стат, что Micro Uzi. Строки weapon.dat
  для poor/gangster/hitman выбирают анимации, двойное оружие, магазин, точность
  и параметры выстрела существующей UseGun. Смена навыка проходит через
  существующую native проверку смены WeaponInfo; таймеры вручную не сбрасываются.
- CWeapon::Fire сообщает статистику использованных боеприпасов. DoBulletImpact
  получает настоящие счётчики выстрелов/попаданий и возвращает StatIncrement и
  WeaponHitStat; промаху опыт попадания не начисляется.
- FSaCheats::IncrementStat/SetStatValue работают с той же таблицей. Поэтому
  TimesCheated, PROFESSIONALKILLER, stamina/fat/muscle и навыки транспорта меняют
  геймплейные данные. MAXRESPECT/MAXSEXAPPEAL читаются формулами обновления, как
  флаги exe, а не заменяются отдельной подстановкой при обработке чита.
- PlayerControl читает настоящий максимум энергии; прыжок/лазание — модификаторы
  тела; плавание — энергию и воздух; PedPhysics и HUD — здоровье и дыхание;
  ближний бой и DamageAnim — скорость и силу удара. VehicleFrameInput получает
  модификаторы вождения/велосипеда и процент прохождения. BuildCjBody принимает
  текущий жир и мышцы при построении тела.
- Флаги statsRunning/statsSprinting из PlayerControl вызывают накопление навыка.
  В плавании callback расположен в конце ProcessSwimAnims: `0x68A178..0x68A1A7`,
  после ранних выходов, только при moveBlendRatio>0,5 или подводном спринте.
  У велосипеда читается фактический boost-флаг CBike `+0x614 & 0x20`.
- ScriptGame подключает IncrementStat, SetIntStat, SetFloatStat, GetIntStat,
  GetProgressPercentage, ShowUpdateStats и три команды установки totals.
  REGISTER_MISSION_PASSED (`0x480D75`) пишет ключ последней миссии, увеличивает
  ID 147, переносит 176 в 177 и очищает 176. PickupEvent::IncrementStat и
  ExplosionWorld::FiresStartedStat больше не теряются.
- События сообщений передаются в существующие HelpBox::SetHelpMessage и
  SetHelpMessageStatUpdate. Значение полосы берётся из текущего CStats;
  звуковые события окна проходят обычным путём HelpBox → FSaAudio::MenuEvents.

CheckForStatsMessage проверяет pad+0x117, ShowUpdates, widescreen, replay,
HelpMessageDisplayed и меню. DisplayScriptStatUpdateMessage имеет свои условия
(без replay), сбрасывает messageDisplayed при подавлении и не показывает рост
уже достигшего cap стата. Текстовые и полосовые события проверяются оракулом.

## Голод и тело (CPlayerInfo, CClothes)

Ежедневного убывания жира/мышц/выносливости как отдельной функции в exe нет:
DecrementStat с ID 21/23 зовут только `CPlayerInfo::WorkOutEnergyFromHunger`
(0x56E610), реакции CStats и банды/Darkel (уважение). Убывание тела — это голод.

`Stats::WorkOutEnergyFromHunger` перенесён по инструкциям 0x56E610..0x56E824:

- выход при чите NeverGetHungry (0x969174); при первом вызове запоминается час
  (статики 0xB9B8F0..F4 — `HungerState`, не сохраняются, Init их не трогает);
- выход при DisablePlayerControls (+0x10E, слово), меню CMenuSystem, широком
  экране, CCutsceneMgr::ms_running, co-op, радиоуправляемой машине, без педа и
  при прикреплённом педе (+0xFC). Заблокированный час не теряется: его
  засчитывает первый свободный вызов;
- новый час: `m_nNumHoursDidntEat` (+0x144, **int16**, переполнение как в exe)
  +1; при нуле часов сбрасывается `lastHungry`;
- до 48 часов включительно — только сброс флага сообщения. Дальше в каждый новый
  час: CPed::Say(0x151) и CPad::StartShake(400, 110, 0); первый такой час —
  CHud::SetHelpMessage(NOTEAT, quick=1, permanent=0, brief=1); следующие —
  жир > 0: −25 и полоса (DisplayScriptStatUpdateMessage), `lastHungry` =
  младший байт часов + 24 (беззнаковое сравнение MOVZX со знаковым словом);
  мышцы > 0 и (часы > lastHungry или lastHungry = 0): −25 и полоса; иначе, если
  жир не тратился, здоровье педа −2.0 (FLD/FSUB/FSTP float). NaN и 0 жира/мышц
  ветки пропускают (TEST AH,0x41).

Еда (CShopping::Buy → `IncrementStat` калорий 245 / здоровья 335) уже обнуляла
часы и лечила в ядре, но хост не передавал здоровье педа ни туда, ни обратно:
теперь `modifyStat` магазинов читает здоровье до изменения и пишет его в педа
после. junkfud.scm (Burger Shot, Pizza Stack, Cluckin' Bell) покупает через
BUY_ITEM (0790), его команды все есть в порте; анимации еды (TASK_PLAY_ANIM
EAT_*) хост не исполняет (граница мозгов/задач, docs/notes/script-brains.ru.md).

Тело: `CClothes::RebuildPlayerIfNeeded` (0x5A8390) exe зовёт из
CEntryExit::TransitionFinished (0x44070A, до ветки «food date»), из
RestorePlayerStuffDuringResurrection (0x44236B) и из катсцен. Хост:
`RebuildCjBodyIfNeeded` сравнивает жир/мышцы CStats с полями
`PedClothesDesc` (float ==) и вызывает `RebuildCjBody`; `BuildCjBody` теперь
записывает жир и мышцы в описание игрока, как CClothes::RebuildPlayer (иначе
сравнение не с чем). Подключено в переходе входа/выхода и в воскрешении;
катсценная ветка — у сессии одежды (SaCutscene). Ветка особой модели игрока при
воскрешении (SetTextureAndModel + RebuildPlayer) у хоста не возникает.

Воскрешение: при здоровье ≤ 0 RestorePlayerStuffDuringResurrection (0x442060) вызывает `UpdateStatsOnRespawn` (0x55CFC0);
поднятое MaxHealth доходит до педа через модификатор 9 позже, как в exe.

Спортзал: тренажёры — мозги объектов (gymbike/tread/bench/dumb.scm); их стат-
команды 0623/0624/0626/0629/062A/0652/0653/0A1F перенесены, BUILD_PLAYER_MODEL
они не зовут — тело меняется при выходе из зала через RebuildPlayerIfNeeded.
Скрипты ждут анимаций тренажёров (TASK_PLAY_ANIM*, IS_CHAR_PLAYING_ANIM),
которые хост не исполняет: тренировка в игре до них не дойдёт. Это граница
задач педов, не формул статов.

Длительность спринта: `PlayerControl::HandleSprintEnergy` (0x60A550),
ResetSprintEnergy и модификатор 7 (TimeCanRun) уже были перенесены и
используются бегом, велосипедом и плаванием; эта ветка их не меняла.

Проверка голода: операция `hunger` оракула (`prepare_stats_oracle.py`,
настоящая 0x56E610 в Unicorn, Say/StartShake/SetHelpMessage — заглушки с
записью аргументов) — 901 вызов на случайных часах, блокировщиках, жире/мышцах
(0, −0, 24..26, отрицательные), часах 0..32767; сравниваются статы, здоровье,
часы, статики, события. Итог набора: **8741 операций, 0 расхождений**.
Намеренные поломки порта (−1 вместо −2 здоровья, `>=` вместо `>`, +23 вместо
+24, порог 47, без раннего выхода в тот же час) оракул поймал **5 из 5**
(сравнение `>=` — всего 2 расхождения: ветка редкая). Без exe —
`stats_hunger_behavior` (`stats_behavior --hunger`). Сценарии `stats-hunger` и
`stats-hunger-respawn-body` записаны, не запускались; сценария еды и спортзала
нет (нет координат стойки/маркера Burger Shot без запуска INTMAN, и тренажёры
упираются в анимации). Unreal-цель в этой ветке не собиралась.

## Сохранение

Блок 16 содержит ровно **1940 байт**, без C++ padding:
82 float, 223 int32, 32 int32 убитых типов, 8 байт ключа миссии, 14 int32 радио,
100 int32 попыток миссий и 128 байт displayed-флагов. Определения сообщений
читаются из statdisp.dat, не из сохранения. Счётчики тренировки, реакции,
порог уважения и showUpdates в этот блок не входят.

Save сохраняет native побочный эффект 176→177 и очистку 176. Хост передаёт
список времени прослушивания из AudioRadio; после Load он восстанавливает
счётчики аудио из этого списка. Это граница интеграции: полный Load блока
CAEAudioUtility/радиотреков хост пока не вызывает, его непрочитанные байты
сохранения остаются непрозрачными, как до этой ветки. При отключённом аудио
сохранённый список CStats сохраняется.

SaveGame::SaveStats/LoadStats используют этот блок. После загрузки обновляются
геймплейные модификаторы, а навыки оружия заново читаются следующим кадром.
Перед сохранением восстановлены native обнуление голода, ResetSprintEnergy,
увеличение safehouse visits и days passed. Остальные блоки SaveGame не
объявляются полностью перенесёнными.

## Границы переноса и оставшиеся константы

- ID 82..119 и ID>=343 не являются допустимыми записями таблиц: exe обращается
  к чужой памяти. Публичный API проверяет границы (assert в debug, ноль/отказ
  вне таблиц в release). Более 128 сообщений, слишком длинный ключ сообщения и выход индекса
  реакции из таблицы отклоняются с ошибкой вместо порчи соседних объектов.
- В формуле Respect хост пока передаёт ноль для доли территорий и процента
  закрашенных тегов (`GetPercentageTagged 0x49CDA0`): этих систем у хоста нет.
  Остальные слагаемые читаются из таблиц и денег игрока. Финальная формула
  SexAppeal и её cheat-флаг перенесены; поиск/кэш ближайшей машины и взвешивание
  её состояния/класса ещё не перенесены, weightedVehicleAppeal хоста равен нулю.
- Число рейтинга и размер группы перенесены, строка звания/страница статистики,
  recruiting NPC и последствия уважения в ИИ — нет. groupMembers хоста пока 0.
- Fighting доступна ядру и проверена; хост не придумывает вызов Fighting
  каждый кадр задачи (прямых вызовов этой функции в reviewed exe нет).
  UpdateStatsOnRespawn вызывается из воскрешения (см. «Голод и тело»).
- RegisterFastestTime/BestPosition/SetNewRecord, создание строк всего меню
  статистики, дополнительные спортивные/сюжетные подсистемы и метрики
  расстояния/миссий, не сообщаемые существующими системами хоста, не добавлены.
- Оставшиеся читатели на константах: AudioRadio выбирает передачи/сюжетные
  реплики по старому предположению о новой игре; SaCutscene строит одежду с
  жиром/мышцами 0 (это область сессии одежды).
  Неподключённые последствия для ИИ/группы не имитируются.
- Хост обновляет транспортную статистику после шага управляемого транспорта;
  полный CPlayerInfo::Process со всеми расстояниями, голодом и записями здесь
  не перенесён. Полёт получает базовый тип 0 CAutomobile (CPlane задаёт subtype
  4 в конструкторе `0x6C8E6F`, не переписывая base type).
- Отрисовка второй модели оружия в левой руке остаётся границей старого
  оружейного хоста; статистика выбирает native twin-флаг и работу UseGun.

## Проверка

`SA_STATS_EXE` — необязательный путь к reviewed exe. Пустой путь пропускает
только `stats_executable_comparison`. Для сравнения нужны Python с Unicorn /
Capstone и `content/data/{ar_stats,statdisp}.dat` рядом с exe. Нет зависимости
игрового ядра или готовой игры от Unicorn/exe.

```powershell
cmake -S . -B build/stats-core -A x64 -DSA_STATS_EXE="%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/stats-core --config Release --target stats_behavior save_game_comparison
ctest --test-dir build/stats-core -C Release -R '^(stats_executable_comparison|save_game_behavior)$' --output-on-failure
```

Оракул исполняет оригинальные x86 инструкции, включая loader, реакции и Save /
Load. Границы: файловый ввод/CRT, pad/player/vehicle, текст и вызовы CHud,
список радио и GetPercentageTagged. Изменения таблиц, счётчиков, условий
сообщений, здоровья/голода, возвращаемые значения, события и байты Save
сравниваются после каждой операции. PC x87=24. Ни адреса самих CStats-функций,
ни их арифметические ветки хуками не заменяются.

Базовый набор: **7722 операций, 0 расхождений**. Покрыты Init, все допустимые
Get ID, случайные Set/Increment/Decrement/Modify с int16-переходами, 17 веток
модификаторов, бег/спринт/плавание/велосипед/транспорт/попадания, сообщения на
границах, уважение/рейтинг, здоровье, Save/Load. Отдельно обе копии native
GTASAsf1/8 читаются через SaveGame и дают по **8030 операций, 0 расхождений**;
в первой копии навык пистолета 8,8. Полный файл проходит Write/Parse/LoadStats.
Исходные пользовательские файлы не изменялись. Тесты и fixture — в build/.

Сборка CMake и целевой save_game_behavior проходят. В исходном main отсутствовал
закрывающий endif после SA_FIGHT_EXE; восстановлена только эта скобка CMake.
Проверена и отдельная конфигурация с пустым SA_STATS_EXE: тест отмечен Skipped.

UE-цель `SaUnreal Win64 Development` собрана успешно через Build.bat UE 5.8,
`-WaitMutex -MaxParallelActions=3` (лог `build/stats-ue-final.log`). Повторная
сборка дождалась освобождения общего сборщика. Полный ctest, упаковка/cook и
запуски с видимым окном не выполнялись.

Проверка без окна использовала собственный exe и уже приготовленный Content
через junction в игнорируемом `build/stats-run/Windows`; готовые ассеты не
перепаковывались. Первый запуск:

```text
-RenderOffscreen -unattended -NoSplash -ResX=640 -ResY=360
-SaContentRoot="%SA_GAME_DIR%/content"
-SaNoScripts -SaNoAmbientPeds -SaPed -SaPedAt=2490,-1673.5,180,13
-SaWeapons=22:500 -SaWeaponSlot=2 -SaPedAim -SaPedFire
-SaCheat=PROFESSIONALKILLER -SaCheatAt=2 -SaSaveAt=5
-SaSaveFile=<свой build/stats-run/trained.b> -SaBootstrapSmokeSeconds=7
```

Результат `build/stats-run/cheat.log` при SimHz=30: сначала
`skill=poor stat=0.000 accuracy=0.7500`, затем на 2633 мс
`skill=hitman stat=1000.000 accuracy=1.2500`. Между обычными выстрелами
366/367 мс; после первого переходного выстрела hitman чередуются 166/234 мс (167/233 в первом прогоне — другая фаза
33/33/34 мс фиксированного шага).
Это работа twin-анимации UseGun, без ручного изменения таймеров.
FireInstantHit получает именно выбранную строку weapon.dat: её accuracy
меняется 0,75→1,25; исходный коэффициент `(100−95)/accuracy` уменьшается
6,6667→4, дальше применяется существующий native расчёт разброса/покачивания
камеры. Строки лога содержат и фактические линии выстрелов.

Сохранён файл 202752 байта с корректной checksum; все ID 69..79 равны 1000,
TimesCheated=1, stamina=100. Второй запуск без чита с `-SaLoadFile=<этот файл>`
и `-SaBootstrapSmokeSeconds=3` подтвердил те же значения сразу после Load
и через секунду; первый кадр оружия снова `skill=hitman`, выстрел использует
accuracy=1,25 (`build/stats-run/load.log`). Из этого файла дополнительно извлечён
блок 16: **8030 операций против exe, 0 расхождений**. Проверка логов записана
в `build/stats-run/validation.json`. Пользовательские сохранения для этого
прогона не использовались.

## Прямые queries CStats, issue #192

Новые методы и уточнение арифметики начинаются с `gtasa-pc-matching`, revision
`b9840f3f9d4783aeb12f178732f70dabe4159495`, `src/Game/Core/Stats.cpp` (GPL-3.0),
согласно ADR 0181. Затем прочитаны инструкции проверенного выше EXE 1.0 US и
`gta-reversed`, revision `7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Stats.cpp`. Его Plugin-SDK attribution сохранён в Stats.cpp.

| Адрес | Прямо проверяемый контракт |
| --- | --- |
| `0x558DE0` | GetStatID: `stat_f_` при ID < 82, иначе `stat_i_`, decimal uint16 ID |
| `0x558E30` | IsStatFloat (имя GetStatType в matching): uint16 comparison с 82 |
| `0x558E70` | GetTimesMissionAttempted: только младший байт int32 счётчика |
| `0x558E80` | RegisterMissionAttempted: INC с wrap, sentinel -1 не меняется |
| `0x558EA0` | RegisterMissionPassed: записывает -1 |
| `0x558F90` | GetFullFavoriteRadioStationList: изменяемый view на 14 int32 текущего Stats |
| `0x559080` | FindCriminalRatingNumber: точные FILD/FIADD входы, PC=24 после арифметики, native _ftol |
| `0x5591E0` | GetPercentageProgress: FDIV, FMUL 100, верхний clamp 100, расширенная экспонента промежуточного результата |
| `0x559540` | ConvertToMins: отрицательное время даёт 0 |
| `0x559560` | ConvertToSecs: абсолютное значение остатка, NEG(INT32_MIN) сохраняет INT32_MIN |
| `0x559590` | SafeToShowThisStat: low-byte ID и явный GermanGame |
| `0x5595F0` | CheckForThreshold: строгие границы +/-40; unordered не меняет stored |
| `0x559630` | IsStatCapped: 32 перечисленных ID, проверены все uint16 значения |

GetStatID возвращает копию текста вместо указателя на общий gString. Индексы mission helpers
имеют предусловие 0..99 — размер существующего native массива; чтение за его пределами
не моделируется. Состояние, сериализация и размеры массивов Stats остаются существующими.
Новый lifecycle/host framework не вводится; ADR для повторения этих паттернов не нужен (ADR 0212).

### Что исправлено и кто вызывает

- Прежний GetPercentageProgress сохранял результат деления в float до FMUL. Прямой EXE oracle
  нашёл расхождение на `made=1`, `total=FLT_MAX`: ожидалось `0x02C80002`, получалось
  `0x02C80000`. Теперь используется существующий `pedphys::Round24` с расширенной экспонентой.
- Прежний FindCriminalRatingNumber округлял int32 через GetStatValue до float перед арифметикой.
  На helicopters destroyed = 16777217 и остальных нулях EXE даёт 503316512, порт давал 503316480.
  Теперь вход FILD точен до самой операции; порядок операций подтверждён disassembly.
  Это важно, даже когда выражение matching выглядит иначе: его compiler inline GetStatValue
  оставляет FILD на стеке, а source GetPercentageProgress записан как multiply/divide при
  фактическом FDIV/FMUL. В порте сохранены именно инструкции и ширины EXE.
- CheckForThreshold в gta-reversed использует отрицание попадания в диапазон и потому обновляет
  stored при NaN. У EXE unordered-ветви возвращают false без записи; matching и порт сохраняют
  это поведение. Getter попыток в matching объявлен uint8, в gta-reversed — int8; native MOV AL
  возвращает только байт. Порт следует uint8 matching, не расширяет весь int32 счётчик.
- SafeToShowThisStat заменил локальную German-таблицу в ConstructStatLine; radio view используется
  PopulateFavoriteRadioStationList. CheckForThreshold заменил эквивалентную lambda UpdateRespectStat.
- Действующие потребители: `SaScriptWorld.cpp::GetProgressPercentage`,
  `SaBootstrapVehicle.cpp`, `SaBootstrapDriveBy.cpp`, `SaBootstrapStats.cpp::StepPlayerStats`
  (через PlayerStats.UpdateRespectStat) и `SaInterface.cpp` → `FrontendMenu.cpp` →
  ConstructStatLine/FindCriminalRatingNumber. Нового host-кода этот PR не добавляет.
- GetStatID и mission-attempt helpers пока не вызываются production host; это legacy методы,
  помеченные unused в gta-reversed. Регистрацию миссии по текстовому label нельзя автоматически
  подменять этими функциями с числовым индексом.

### Проверки queries

`prepare_stats_queries_oracle.py` + `stats_queries_comparison.cpp`: 77493 строки, 13 функций,
0 побитовых расхождений. x87 CW `0x7F`. Все 65536 uint16 ID, все 256 low-byte ID для
четырёх native значений GermanGame, все 100 mission slots с полными снимками массива,
счётчики у 127/128/255/256/INT32_MIN/INT32_MAX/-1, aliasing writable radio view, границы времени,
порог +/-40 и соседние float, signed zero, subnormal, infinities, qNaN и rating около 2^24.
Выполняются оригинальные `_ftol` и GermanGame; подменён только sprintf для GetStatID,
причём его format string и arguments читаются из native вызова.

5 из 5 компилируемых поломок пойманы:

1. INC насыщает INT32_MAX вместо wrap.
2. После sentinel -1 счётчик снова увеличивается.
3. Порог допускает равенство +40.
4. FILD вход рейтинга сначала сужается до float.
5. FDIV результата прогресса сохраняется в float до умножения.

После восстановления оба собственных теста прошли. `stats_queries_behavior` без EXE отдельно
проверяет overflow/sentinel/low byte, view радио, порог и обе найденные арифметические регрессии.
Эти результаты — headless. Unreal не собирался, runtime/визуальные/performance-проверки здесь
не выполнялись; предыдущие engine-результаты выше относятся к прежнему порту, а не к issue #192.

Финальная полная headless-сборка Release, MSVC 19.44 x64, parallel 1, включая DLL-interface
check: passed. Весь `ctest -C Release -j 1`: 355 passed, 4 skipped, 0 failed, 166,53 с.
Пропущены сравнения timecycle, plane, stencil_shadows, occlusion; прочие content-dependent
сравнения не настроены на quick path. Для этого gate EXE-only cache options заполнены
`configure_oracles.ps1`; вновь подключённые audio_smooth_fades и memory_manager также прошли.
Python 3.13, Unicorn 2.1.4, Capstone 5.0.7; виртуальное окружение и build свои, игровые файлы
только читаются. Никаких изменений в worktree и сборках параллельной сессии Claude нет.
