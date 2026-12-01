# Одиночные задания на транспорте (такси, парамедик, пожарный, линчеватель)

Миссии `main.scm`: 121 TAXIODD, 122 AMBULAN, 123 FIRETRU, 124 COPCAR (запуск кнопкой 2 из MAIN:
`$1636 = 1`, LOAD_AND_LAUNCH_MISSION_INTERNAL).

## Что перенесено

- 90 команд в `ScriptCommandsOddJobs.cpp` (регистрируются последними; перехватывают у shop-script
  счётчики 0x0151/0x03C4/0x04F7). Мир — `ScriptOddJobs` (`ScriptWorldOddJobs.h`), у всех методов
  нейтральные умолчания. Обработчики прочитаны в exe (адреса case в комментариях). После этого у
  четырёх миссий нет ни одной неперенесённой команды (`tools/story_coverage.py --mission`).
- `OnscreenTimer` (CUserDisplay::OnscnTimer 0xBA1788): часы и 4 счётчика, Process 0x44CB10,
  ProcessForDisplay. Большая часть методов — заглушки SecuROM (JMP 0x015xxxxx), код читан по цели
  перехода.
- Скриптовые пожары в `FireManager`: StartScriptFire 0x53A270, GetNextFreeFire 0x539E50 (с
  вытеснением), Remove/RemoveAll/ClearAllFlags/IsExtinguished, дескрипторы типа 5.

Единый интерфейс (сведение с сюжетной веткой): восемь команд, которые зовут и задания, и сюжет
(0x00C2, 0x01C1, 0x03C0, 0x0495, 0x04AD, 0x0509, 0x056C, 0x0602), регистрирует только
`ScriptCommandsOddJobs.cpp`; мир для них — `ScriptOddJobs` (IsCarStopped, IsCarOnFire,
IsCharInWater, IsSphereVisible, GetGroundZForCoord), на нём же отвечает пилот сюжета
(`tests/script_story_pilot.h`). IsVehicleStopped (0x4861F0) — функция ядра с шагами скриптов
(`ScriptHost::oldTimeStep`, масштаб sim-rate), хост отвечает через неё.

Отличия exe от gta-reversed (выигрывает exe): IsVehicleStopped берёт min шагов, а не max;
GET_RANDOM_CHAR_IN_ZONE обходит пул сверху вниз и отбрасывает педа уже по m_pVehicle;
GetATanOfXY считает (-1/y)*x.

## Хост (`SaBootstrapOddJobs.cpp`, `SaScriptOddJobs.h`)

- `FSaOddJobs` (член `FSaScriptWorld`, `world.oddJobs`): модели, пассажиры и места скриптовых
  машин, матрица машины и IsVehicleStopped (movingSpeed ≤ 0.01·min(шаг, старый шаг)), поля
  CAutoPilot для SET_CAR_CRUISE_SPEED (с пределом m_MaxFlatVelocity·60) / DRIVING_STYLE / MISSION /
  TEMP_ACTION / CAR_WANDER_RANDOMLY. Зоны — `Streamed->PopZones`, пожары скриптов — CFireManager
  игры (`GameFireManager`, `FireEntityOfVehicle`, SaBootstrapExplosions.cpp).
- Порядок как в CGame::Process (0x53BEE0): CTheScripts::Process (0x53BFC7), затем
  CUserDisplay::Process (0x53C08B) → COnscreenTimer::Process — в `FSaScriptHost::Process` сразу
  после VM, с тем же шагом, что у скриптов (`ProcessOnscreenTimer` ядра; им же пользуется
  `odd_jobs_drive`). ProcessForDisplay в exe зовёт Game::Render2dStuff (0x53E50E); здесь — раз в шаг.
- Сборка Unreal в этой сессии не запускалась.

## Не перенесено / отклонения

- Часы и счётчики на HUD не рисуются (часть CHud не перенесена): часы пишутся в лог
  `LogSaOddJobs` раз в 10 с; звук отсчёта (frontend event 0x21) не играется, только Verbose-лог.
- Огонь на скриптовом педе (START_CHAR_FIRE): у педов скриптов нет сущности в мире пожаров —
  пожар горит в точке педа без цели (лог один раз).
- CAR_WANDER_RANDOMLY: JoinCarWithRoadSystem и включение двигателя не вызываются (лог); SET_TAXI_LIGHTS
  не рисуется. Пассажиры считаются только среди скриптовых педов.

- SetClockBeepCountdownSecs: в exe цикл идёт с шагом 0x40 и пишет в байты счётчиков — перенесена
  только запись в часы.
- 03C0 / 0432 для пустого места: exe кладёт бессмысленный GetRef(nullptr), порт — -1.
- START_CHAR_FIRE берёт позицию педа через ScriptPeds::GetCoordinates (в машине — позиция машины).

## Оракул

`tools/prepare_odd_jobs_oracle.py` (Unicorn, `-DSA_ODD_JOBS_EXE=<gta_sa.exe>`) +
`odd_jobs_comparison`: GetATanOfXY 4000/4000, COnscreenTimerEntry::Process 3000/3000,
StartScriptFire с вытеснением 1500/1500 — бит в бит. Оракул нашёл, что FPATAN не подчиняется
24-битному управлению точностью: арктангенс остаётся широким до сложения с константой (было 35
расхождений в 1 ulp). Намеренные поломки: 5 из 6 пойманы (порог гудка, `<= 0` конца отсчёта,
условие вытеснения, предел поколений, `-x/y`); замена float на double в шаге часов не поймана —
на выбранных шагах усечение до миллисекунд совпадает.

## Прогон без движка (`odd_jobs_drive <content> <job>`)

Тестовый водитель — не игра: прямая езда к ближайшей метке (люди раньше точек, полная машина — в
точку), задачи посадки/выхода с задержкой, тушение скриптовых пожаров в 15 м, «убийство»
созданных скриптом педов в 15 м (линчеватель).

| Задание | Итог |
|---|---|
| TAXIODD | PASS: 50 поездок, REGISTER_ODDJOB_MISSION_PASSED, TX_DONE |
| AMBULAN | PASS: 12 уровней (78 пациентов) |
| FIRETRU | PASS: 12 уровней (78 пожаров), FIREPRO |
| COPCAR | PASS: 12 уровней (78 преступников), C_COMP1 |

COPCAR стоял из-за тестового мира: `g_ents[-1]` создавал запись, и «нет педа» (-1) читался
живым, так что последний член банды никогда не считался мёртвым. `GetRandomCarOfTypeInArea` в
тестовом мире отвечает «нет машины» (трафика там нет). Запуск — как у кнопки 2 из MAIN
(`$1636 = 1`, LOAD_AND_LAUNCH_MISSION_INTERNAL); сам путь триггера через IS_BUTTON_PRESSED 19 не
проигрывается.
