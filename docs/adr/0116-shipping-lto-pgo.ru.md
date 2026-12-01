# ADR 0116: Shipping-пакет с LTO и PGO для игры

- **Статус:** предложено
- **Дата:** 2026-11-30
- **Группа:** оптимизация

## Контекст

Пункт 5 `docs/plan-optimization.ru.md`: пользователь играл Development-пакет (`build\package-play`).
Shipping убирает статистику, логи, проверки и маркеры; LTO и PGO обещают ещё немного. Сценарии и
инструменты читают логи, поэтому им нужен Development.

## Решение

- Второй пакет `build\package-ship` (`tools\package.ps1 -Shipping`): кук главного checkout,
  стейджинг прямо в папку пакета, LTO через `-LTCG` UnrealBuildTool; ярлык «SA-Unreal Shipping».
  `build\package-play` и сценарии остаются на Development.
- PGO (`tools\pgo.ps1`): инструментированная сборка, 6 маршрутов `tools\perf_routes.ps1`,
  профиль в `Build\Windows\PGO` (не в Git), оптимизированная сборка.
- Что Shipping ломал и что сделано: карта из командной строки игнорируется движком — в Shipping
  модуль делает её `GameDefaultMap`; `-ini:` игнорируется — `-SaLocalPlayer`; аргументы `UE_LOG`
  с побочным эффектом пропадают — вынесены (`tools\shipping_log_audit.py`); нет логов —
  `-SaStatusFile=`, `-SaPerf`/`-SaPerfFrames` для замеров.

## Отвергнутые варианты

- `bAllowLTCG` в `SaUnreal.Target.cs` — UBT отказывает: меняется `bDefineForceInlineHintToInline`
  против общей с `UnrealGame` среды сборки; явное `false` ломает `-PGOProfile`.
- `bUseLoggingInShipping` для диагностики — требует уникальной среды сборки (движок из исходников).
- Test-конфигурация — у установленного движка нет её библиотек.
- `UE_ALLOW_MAP_OVERRIDE_IN_SHIPPING` — действует только при сборке движка из исходников.
- Сценарии на Shipping — без логов им нечего проверять.

## Измеренный результат

`tools\ship_compare.ps1 -Runs 2`, 6 маршрутов, 2560x1440 off screen (`docs/notes/shipping.ru.md`):
средний кадр Shipping против Development −28…−37 % (fly 2,81 → 1,92 мс, park 3,26 → 2,10,
cutscene 3,03 → 2,17), p99 −23…−31 %, кадров > 8 мс на fly 1,1 → 0,4 на тысячу. LTO против
Shipping — в пределах шума (шум между раундами 3–15 %). PGO против Shipping −1…−9 %, уверенно
только на cutscene (1,97 против 2,17). Время UBT: LTO полностью 269–345 с, PGO 248 с + 188 с и
≈10 мин обучения.

## Как вернуть поведение exe / выключить

Играть `build\package-play\Play.cmd` (Development). `package.ps1 -Shipping -NoLTO` — без LTO;
без `tools\pgo.ps1` — без PGO. На поведение игры не влияет: тот же код и тот же пак.

## Где код

- `tools/package.ps1`, `tools/pgo.ps1`, `tools/perf_routes.ps1`, `tools/perf_routes_report.py`,
  `tools/ship_compare.ps1`, `tools/shipping_log_audit.py`
- `Source/SaUnreal/Private/SaUnrealModule.cpp` (карта, `-SaLocalPlayer`),
  `SaBootstrapGameMode.cpp` (`-SaStatusFile`, отчёты вне `UE_LOG`), `SaFrameRecorder.cpp`
  (`-SaPerfFrames`, кадры > 8 мс)
- Заметка `docs/notes/shipping.ru.md`
