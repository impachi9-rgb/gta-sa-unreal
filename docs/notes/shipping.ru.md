# Shipping, LTO и PGO

Пункт 5 `docs/plan-optimization.ru.md`. Пользователь играл Development-пакет; здесь — Shipping-пакет,
затем LTO и PGO, каждый с замером.

## Как собрать

- `tools\package.ps1 -Shipping` — конфигурация Shipping в `build\package-ship` главного checkout:
  компиляция и упаковка готового кука главного checkout в pak (`-skipcook`, кук одинаков для всех
  конфигураций), стейджинг сразу в папку пакета (без копии `-archive`). Из worktree собирает код
  worktree поверх кука главного checkout. После изменений `Content/`/`Config/` сначала
  `tools\package.ps1 -Full`. `-SkipPak` оставляет уже лежащий в папке pak (только код).
- `tools\pgo.ps1` — цикл PGO (см. ниже). `tools\perf_routes.ps1` и `tools\perf_routes_report.py` —
  замеры по маршрутам в любой конфигурации.
- `build\package-play` по-прежнему Development: сценарии читают логи, а в Shipping логов нет.

## Что Shipping вырезает у обвязки и что сделано

| Что | В Shipping | Решение |
|---|---|---|
| Логи (`UE_LOG` ниже Fatal) | компилируются в ничто **вместе с аргументами** | вызовы с побочным эффектом вынесены из `UE_LOG`: отчёты `-SaPerf`, `-SaProfileSystems`, `-SaHitchLog` (`SaBootstrapGameMode.cpp`), счётчик `-SaPedDuck` (`SaBootstrapDuck.cpp`). Поиск таких мест — `python tools\shipping_log_audit.py` (эвристика: после правки и слияния main осталось 13 находок, все прочитаны — это геттеры вроде `StepTimeStep()`, `SaveName()`, `SpawnPoint()` без побочных эффектов). Сценарии остаются на Development |
| `-ini:` в командной строке | игнорируется (`ALLOW_INI_OVERRIDE_FROM_COMMANDLINE = !UE_BUILD_SHIPPING`) | `-SaLocalPlayer` (`SaUnrealModule.cpp`) задаёт `USaLocalPlayer` в любой сборке; Shipping-`Play.cmd` передаёт его вместо `-ini:`. Лог Development пишет `Local player class:` |
| Карта в командной строке (`/Game/Maps/WorldStream`) | **игнорируется**: `UGameInstance::StartGameInstance` обнуляет командную строку, если движок не собран с `UE_ALLOW_MAP_OVERRIDE_IN_SHIPPING` (установленный движок — нет), и открывается `GameDefaultMap` (ResourceProbe). Мир при этом грузит наш стример, но нет PP-объёма карты: без декодирования цвета, фильтра и ручной экспозиции картинка белёсая, небо чёрное | в Shipping `SaUnrealModule.cpp` при старте делает первый токен-пакет командной строки `GameDefaultMap` (`UGameMapsSettings::SetGameDefaultMap`); проверено кадром: `WorldStream`, 1 PP-объём, кадр как в Development |
| Диагностика старта | логов нет | `-SaStatusFile=<файл>` дописывает строки старта: карта, `MPC_GtaWorld`, декодирование и число PP-объёмов, класс игрока, timecycle (в любой сборке) |
| Пак из worktree | служебные `.txt` из `Content/World` (`WorldRegistry.txt`, `TxdRegistry.txt`, `Hlod/*.txt`) стейджатся из `Content/` проекта (`DirectoriesToAlwaysStageAsUFS`), а не из кука; в worktree их нет — мир не грузится | `package.ps1 -Shipping` копирует их из главного checkout |
| Остальные опции `-Sa...` | работают (`FParse` не зависит от конфигурации) | — |
| `-SaFps` | рисуется своим HUD (`SaHud.cpp`), не экранными сообщениями движка | работает |
| Консоль, `stat` | нет консоли и `stat`; `GEngine->Exec` для `-SaConsoleAt` частично | замеры через `-SaPerf` (JSON) и `-SaPerfFrames` (CSV каждого кадра); переменные `r.*`/`t.MaxFPS` меню F10 — не cheat, ставятся |
| `UE_BUILD_SHIPPING`/`CSV_PROFILER` | CSV-профайлера нет | наш код под `#if CSV_PROFILER` уже; `run_frame_profile.ps1` в Shipping не работает — для Shipping `perf_routes.ps1` |
| `check()` | не вычисляется | — |
| Saved, `GameUserSettings.ini`, пользовательский кэш PSO | «установленная» сборка пишет в `%LOCALAPPDATA%\SaUnreal\Saved` (`FApp::IsInstalled`, `FPaths::ShouldSaveToUserDir`) | `perf_routes.ps1` ищет отчёты там; `sa_unreal.set` и сохранения — в «Documents/SA-Unreal User Files», как в Development |
| Кэш PSO | `.stable.upipelinecache` в паке, грузится так же | общий кук |
| Сеть/трассировка | без Unreal Trace — нет TCP 1985, брандмауэр не спрашивает | — |

## LTO и PGO

Движок установлен из лаунчера: его библиотеки Shipping собраны без `/GL`, поэтому LTO и PGO
оптимизируют только модуль SaUnreal (и SaGameCore), но не код движка.

- LTO: `package.ps1 -Shipping` передаёт UnrealBuildTool `-LTCG` (`/GL` в `SaUnreal.Shared.rsp`,
  `/LTCG` в rsp линковки — проверено); `-NoLTO` — без него. Не в `SaUnreal.Target.cs`: там
  `bAllowLTCG` меняет `bDefineForceInlineHintToInline` (UE_FORCEINLINE_HINT → `inline`) против цели
  `UnrealGame`, с которой у установленного движка общая среда сборки, и UBT отказывает
  («modifies the values of properties … build products in common with UnrealGame»); явное
  `false` ломает уже `-PGOProfile`. Через командную строку эталон получает тот же флаг.
- PGO: `tools\pgo.ps1`: (1) `package.ps1 -Shipping -PGOProfile -SkipPak` — инструментированный exe
  (`/GENPROFILE`, рядом `pgort140.dll`, `pgosweep.exe`); (2) `perf_routes.ps1 -Pgo` по маршрутам
  fly, park, drive, gunfight, crowd, cutscene — каждый запуск при выходе (`RequestExit` →
  `PGO_WriteFile`) пишет `SaUnreal-Win64-Shipping!N.pgc` рядом с exe; (3) `.pgd` и `.pgc` в
  `Build\Windows\PGO` главного checkout (хранятся, в Git не идут: выведены из контента
  пользователя) и копия в `Platforms\Windows\Build\PGO` собирающего checkout — UnrealBuildTool
  читает только оттуда (`UEBuildWindows.cs`), путь `Build\Windows\PGO` из задания он не знает;
  (4) `package.ps1 -Shipping -PGOOptimize -SkipPak` (`/USEPROFILE`). Профиль годится только для
  кода, из которого он снят: после изменений кода цикл повторяется.

## Замеры (2026-11-30)

`tools\ship_compare.ps1 -Runs 2`: четыре exe ветки до слияния main: Development `4b90a0b1` (`build_branch.ps1`), Shipping `d9b854e7`, Shipping+LTO и +PGO `13d3f1f7` (между ними — только Shipping-правки, Development они не трогают); по очереди A B C D, затем D C B A,
off screen 2560x1440, D3D12, без звука, RTX 5070. Кадры после прогрева маршрута, два прогона слиты
(`build\perf-routes\cmp-report.md` главного checkout). Средний кадр, мс; в скобках p99; потоки —
p50 игрового / рендер-потока.

| маршрут | Development | Shipping | Shipping+LTO | Shipping+LTO+PGO |
|---|---|---|---|---|
| fly | 2,81 (4,43) | 1,92 (3,10) −32 % | 1,90 (3,17) −32 % | 1,84 (3,03) −35 % |
| park | 3,26 (5,04) | 2,10 (3,75) −36 % | 2,12 (3,73) −35 % | 2,01 (3,37) −38 % |
| drive | 2,63 (4,91) | 1,75 (3,52) −34 % | 1,94 (3,68) −26 % | 1,81 (3,35) −31 % |
| gunfight | 2,15 (3,21) | 1,46 (2,31) −32 % | 1,48 (2,35) −31 % | 1,43 (2,18) −33 % |
| crowd | 2,31 (3,35) | 1,46 (2,38) −37 % | 1,53 (2,53) −34 % | 1,45 (2,23) −37 % |
| cutscene | 3,03 (4,52) | 2,17 (3,48) −28 % | 2,31 (3,64) −24 % | 1,97 (3,14) −35 % |

- Кадры > 8 мс (на тысячу): fly 1,1 → 0,4 / 0,3 / 0,3; cutscene 0,9 → 0,3 / 0,4 / 0,2; на прочих
  маршрутах 0–4 кадра во всех сборках. Кадры > 16,7 мс одни и те же во всех сборках (fly 22–28,
  cutscene 16, drive 2): это события маршрута (на fly — кадр 400 мс, предел шага, в 27,5 с во всех
  четырёх сборках), а не код.
- Потоки (fly): игровой 2,08 → 1,62 / 1,57 / 1,51, рендер 2,81 → 1,80 / 1,83 / 1,81; рендер-поток
  ≈ кадр — он и ограничивает. GPU p50 0,59 → 0,39–0,40 мс (у Development — маркеры и статистика).
- Шум: средний кадр одного exe между двумя раундами отличается на 3–15 % (второй раунд почти
  всегда быстрее). Поэтому: **Shipping против Development — −28…−37 %, далеко за шумом. LTO против
  Shipping — в пределах шума** (−1…+11 %, хуже на drive и cutscene, но и шум там больше).
  **PGO против Shipping — −1…−9 %, на 5 маршрутах из 6 лучше, но кроме cutscene (оба прогона
  1,98 против 2,07–2,29) в пределах шума.** Чтобы разделить LTO/PGO уверенно, нужно больше
  раундов (`-Runs 6`) — не делалось.
- Время сборок (UBT, этот ПК, в очереди с другими сессиями): Shipping полностью 642 с (во время
  параллельных прогонов сценариев, не сравнимо); Shipping+LTO полностью 345 с и 269 с (повтор);
  инструментированная 248 с; оптимизированная 188 с; обучение — 6 маршрутов ≈ 10 мин игры
  (+ ожидание GPU-лока). Упаковка пака из кука ≈ 5 мин; `-SkipPak` — только сборка + стейджинг.
- Exe: Development 215 МБ, Shipping 100,6 МБ, +LTO 100,5 МБ, +PGO 99,8 МБ.

Что не проверено: запуск `Play.cmd` с видимым окном (по правилам только off-screen; его опции
проверены маршрутом cutscene — это старт `Play.cmd` с `-SaLocalPlayer`) и игра руками; звук
(маршруты с `-nosound`); долгая игра. Сценарии в Shipping не запускаются (нет логов).
