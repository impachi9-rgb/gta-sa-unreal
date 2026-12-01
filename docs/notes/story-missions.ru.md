# Сюжетные миссии: команды после SWEET1

Ветка `agent/story-coverage`. Карта покрытия — `docs/notes/story-coverage.ru.md`, её пишет
`python tools/story_coverage.py` (перегенерировать после переноса команд; `--mission SWEET1B`
печатает одну миссию). Источник истины — дизассемблер `gta_sa.exe` 1.0 US; адреса case указаны
в комментариях `Source/SaGameCore/Private/ScriptCommandsStory.cpp`.

## Инструмент карты

- Команды миссии — линейный разбор её блока `main.scm` по раскладкам exe (`scm_decode.py`);
  streamed scripts, которые миссия запускает, не учитываются.
- «Есть в VM» — список `script_vm_layouts --list` (регистрация самой VM).
- Какие методы ScriptWorld зовёт обработчик — статический разбор `ScriptCommands*.cpp`
  (обработчики в анонимных пространствах имён — по файлу; ветки `switch (command)` и цепочки
  `if (command == …)` разбираются по опкоду; тернарные выбирают объединение методов).
- Что сделал хост — переопределения в классах `Source/SaUnreal/Private/SaScript*.cpp`: пустое тело
  или константа — «пусто», тело из NotPorted/LogOnce — заглушка, иначе «хост». Полнота самого
  метода хоста инструментом не проверяется.
- Названия миссий — текст ключа REGISTER_MISSION_PASSED в `american.gxt` (у INTRO и CESAR1 его
  нет). Порядок Лос-Сантоса — список `STORY` в инструменте; остальное — порядок массива миссий.

## Перенесено (39 команд, VM)

SWEET1B: 01E7 SWITCH_ROADS_ON, 03BA CLEAR_AREA_OF_CARS (оси сортируются как в exe: обмен только
при a > b), 052C SET_PLAYER_DRUNKENNESS, 056D DOES_CHAR_EXIST, 05C9 TASK_LOOK_ABOUT (−1 → 20000,
−2 → INT_MAX), 0631 SET_GROUP_MEMBER, 06C9 REMOVE_CHAR_FROM_GROUP, 07B4
SET_PLAYER_GROUP_RECRUITMENT, 07CB LISTEN_TO_PLAYER_GROUP_COMMANDS, 0829 TASK_DIE_NAMED_ANIM
(метки 24 и 16 байт, флаги анимации 0x10/0xD0), 084D ACTIVATE_INTERIOR_PEDS, 0864
ENABLE_ENTRY_EXIT_PLAYER_GROUP_WARPING, 087E SET_CHAR_DROPS_WEAPONS_WHEN_DEAD, 08AD
SET_CHAR_HAS_USED_ENTRY_EXIT, 097A REPORT_MISSION_AUDIO_EVENT_AT_POSITION (событие 16 бит), 09A8
IS_CHAR_HEAD_MISSING, 09B5 SET_CHAR_SIGNAL_AFTER_KILL, 09DD
MAKE_ROOM_IN_PLAYER_GANG_FOR_MISSION_PEDS, 0A20 SET_PLAYER_GROUP_TO_FOLLOW_ALWAYS.

SWEET3: 0185 IS_CAR_HEALTH_GREATER ((float)n < m_fHealth, NaN — ложь), 0227 GET_CAR_HEALTH
(усечение _ftol), 02AC SET_CAR_PROOFS, 03AF SWITCH_STREAMING, 04D7 FREEZE_CHAR_POSITION, 0519
FREEZE_CAR_POSITION, 05BE TASK_DIE, 05DD TASK_SMART_FLEE_CHAR (радиус — целое через FILD, время без
пересчёта −1/−2).

SWEET2: 00E1 IS_BUTTON_PRESSED (оба параметра 16 бит; ложь, пока у pad 0 JustOutOfFrontEnd), 017B
SET_CHAR_AMMO, 01B5 FORCE_WEATHER (16 бит без знака), 035D MAKE_OBJECT_TARGETTABLE, 0366
HAS_OBJECT_BEEN_DAMAGED, 0458 IS_PLAYER_TARGETTING_OBJECT, 05D4 TASK_ACHIEVE_HEADING (градусы ×
float 0.0174533), 0655 TASK_LOOK_AT_OBJECT (−1/−2), 0723 BREAK_OBJECT, 0729 TASK_USE_MOBILE_PHONE
(старт при > 0), 081A SET_CHAR_WEAPON_SKILL (младший байт), 08F4 SET_SCRIPT_LIMIT_TO_GANG_SIZE
(младший байт).

Хост UE: FORCE_WEATHER → `CWeather::ForceWeather` ядра; DOES_CHAR_EXIST — хэндл игрока или педа
скрипта (мёртвый тоже существует); здоровье машин скрипта (SET_CAR_HEALTH хранится, 1000 при
создании) для GET_CAR_HEALTH и IS_CAR_HEALTH_GREATER. Остальные новые методы — нейтральные
умолчания ядра, их первое использование пишется в лог.

## Не перенесено (системы, которых ждут миссии)

- Группы педов (CPedGroups, CPedGroupMembership, CTaskComplexBeInGroup): SWEET1B набирает
  банду (SET_GROUP_MEMBER, рекрутинг, команды игрока) — без групп педы скрипта не идут за CJ.
- Входы/выходы интерьеров (CEntryExitManager) для педов и группы игрока; InteriorManager_c.
- Звук миссий: слоты CAEScriptAudioEntity (LOAD/PLAY_MISSION_AUDIO — заглушка «загружено и
  кончилось», диалоги не звучат), REPORT_MISSION_AUDIO_EVENT_*.
- Текст: PRINT_BIG и PRINT_WITH_NUMBER_BIG (большие сообщения), DISPLAY_TEXT/SET_TEXT_* (титры
  INTRO), окно помощи.
- Уровень розыска (CWanted): ALTER_WANTED_LEVEL*, SET_WANTED_MULTIPLIER — команды SWEET4 ещё не в
  VM.
- Задачи и состояние педов: смерть с анимацией, бегство, телефон, поворот, взгляд; патроны и
  навык оружия; голова при выстреле (IS_CHAR_HEAD_MISSING отвечает «нет»).
- Объекты скрипта (CREATE_OBJECT, урон, разрушение, прицеливание) — хоста объектов нет.
- Машины: защита, заморозка, плотность трафика, дороги вкл/выкл, CLEAR_AREA_OF_CARS.
- Следующие миссии: SWEET4 — 30 команд не в VM, HOODS5 — 45, SWEET6 — 59 (список в карте).

## Проверки

- `script_vm_behavior`: новые случаи — сортировка CLEAR_AREA_OF_CARS, −1 → 20000, FILD радиуса,
  градусы × 0.0174533, метки и флаги TASK_DIE_NAMED_ANIM, усечение GET_CAR_HEALTH, сравнение
  IS_CAR_HEALTH_GREATER (больше, равно, NaN), IS_BUTTON_PRESSED с JustOutOfFrontEnd. Ожидания
  взяты из дизассемблера, а не из оракула Unicorn: эти case зовут мир, оракул VM их не исполняет.
  Шесть намеренных поломок (порядок сортировки, 20000, FILD, флаги 0xD0, `<` → `<=`,
  JustOutOfFrontEnd) — тест поймал 6 из 6.
- `script_vm_layouts`: 636 перенесённых команд потребляют ровно столько байт, сколько exe.
- `script_vm_main` (новое: `SCM_LAUNCH=<id>@<кадр>` — тестовый запуск миссии, как
  `-SaLaunchMission`; в конце печатается адрес скрипта миссии). В мире `--live` (сущности живы,
  стриминг готов, locate ложны), запуск на кадре 4300 после INTRO, 20 000 кадров:
  SWEET1B и SWEET2 — 0 неперенесённых команд; SWEET1B ждёт CJ у 2301,−1754 (0x031577), SWEET2 —
  игрока в машине (0x031507). SWEET1 и SWEET3 в этом мире уходят в ветку провала (живой мир
  без оружия/машин отвечает «нет») — это артефакт подставного мира, не игры.
- `scenario_story_sweet1b` (ctest, при `SA_SCRIPT_CONTENT`) заменил игровой сценарий
  `story-sweet1b`: `script_vm_main <content> 10000 --live --launch 14@4500 --expect-mission sweet1b
  --require-clean` — миссия запущена на 90 с, к 200 с работает, ни один скрипт не остановлен сбоем
  или неперенесённой командой. Флаги `--launch`, `--expect-mission`, `--require-clean` добавлены
  к `script_vm_main`; `SCM_LAUNCH=` по-прежнему работает.
- Не проверено: в игре (offscreen) миссии после SWEET1 не запускались; без групп педов,
  посадки игрока в машину скрипта и звука миссий SWEET1B дальше первой цели не пройдёт.
