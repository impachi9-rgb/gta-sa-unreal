# ADR 0219: код выхода 777003 — future скана glb отпускается до выхода движка; `tools/debug_run.py`

- **Статус:** принято
- **Дата:** 2026-12-04
- **Группа:** инструменты

## Контекст

Баг 346: с пакета 2026-12-04 почти каждый запуск без окна завершался кодом 777003 после чистого
`LogExit: Exiting.`; ночной прогон отметил 116 из 124 сценариев FAILED. Совпало с первым пакетом с
локальными плагинами DLSS/Streamline (ADR 0209), и последние строки лога — их выгрузка, поэтому
подозревали их. Константы в dll/exe пакета нет: это `ECrashExitCodes::CrashReporterCrashed` движка
(`GenericPlatformCrashContext.h`), его ставит `TerminateProcess` в `__except` потока
CrashReportingThread (`WindowsPlatformCrashContext.cpp`), когда сам обработчик падения падает.

Запуск wall-stripes под `tools/debug_run.py`: главный поток после `LogExit` читает ноль в
`FLockFreePointerListLIFORoot<64,1>::Push` ← `FGenericPlatformProcess::ReturnSynchEventToPool` ←
`~TFutureState<TMap<FString,FString>>` ← `execute_onexit_table` (статические деструкторы CRT).
Единственный глобальный `TFuture<TMap<FString,FString>>` — `GBreakModelScan` (баг 335, ADR 0190,
слит 2026-12-03 14:27, то есть тот же пакет, что и DLSS). Скан запускается только в режиме пешехода
(`-SaPed`), поэтому сценарии с камерой (`texture-shimmer`, `water-*`) проходили. DLSS ни при чём.

## Решение

- `SaStartBreakModelScan` один раз подписывает на `FCoreDelegates::OnEnginePreExit` лямбду, которая
  дожидается скана и сбрасывает future (и корень): состояние разрушается, пока пул событий жив.
  Между уровнями скан по-прежнему не повторяется.
- `tools/debug_run.py` — минимальный отладчик на ctypes: запускает программу под
  `DEBUG_ONLY_THIS_PROCESS`, печатает исключения с модулем (в том числе выгруженным), выгрузки DLL,
  код выхода, а для нарушения доступа — RIP и проход по стеку с именами из PDB (dbghelp из Visual
  Studio, если есть). Нужен, когда процесс умирает так, что его лог этого не показывает: cdb/WinDbg на
  машине нет.

## Отвергнутые варианты

- Считать 777003 успехом в `run_scenarios.ps1` — прятало бы настоящее падение при выходе.
- Убрать плагины DLSS из пакета для ночного прогона — причина не в них.
- Хранить future в объекте GameMode — терялся бы смысл ADR 0190 (скан один раз за процесс) при
  повторном открытии уровня в последовательностях сценариев.

## Измеренный результат

До (пакет `build\package-play` 2026-12-04 00:37, с плагинами DLSS/Streamline): wall-stripes под
`tools/debug_run.py` падает на `Push` после `LogExit` (3 запуска из 3); запуск с настройками игрока
(`-SaPed`, DLAA) — код 777003 и на D3D12, и на D3D11; ночной прогон — 116 из 124 FAILED.
После (ветка, `tools\branch_package.ps1` с тем же контентом и плагинами): тот же запуск — код 0 на
D3D12 и D3D11 (DLAA включён); сценарии wall-stripes, fight, drive, frontend-quit без окна — 4 из 4
passed. Время fight/drive по стенке (231/288 с против 48/68 с в ночном) не разбиралось: прогон шёл
рядом со сборками других сессий.

## Как вернуть поведение exe / выключить

Не относится к поведению exe. Отказаться — убрать подписку в `SaStartBreakModelScan`.

## Где код

`Source/SaUnreal/Private/SaBootstrapBreakObjects.cpp` (`SaStartBreakModelScan`), `tools/debug_run.py`.
