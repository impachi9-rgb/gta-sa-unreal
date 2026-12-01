# Сетевой порт игры и запрос брандмауэра Windows

Жалоба: каждый новый путь `SaUnreal.exe` (пакет ветки, новый пакет) вызывает окно брандмауэра
Windows «разрешить доступ к сети». Значит, игра открывает слушающий сокет на внешнем адресе.

## Что слушает

`tools\check_listen.ps1` запускает пакет вне экрана на время smoke-прогона и собирает все
TCP-сокеты в состоянии Listen и все UDP-сокеты процессов игры (внешнего лаунчера и самой игры).
Выход 0 — игра ничего не слушает, 1 — слушает, 2 — прогон не состоялся.

Пакет `build\package-play` (Development, 24.11.2026): единственный слушающий сокет —
**TCP 0.0.0.0:1985** внутреннего `SaUnreal.exe`. UDP-сокетов нет. UdpMessaging, TcpMessaging,
OnlineSubsystem и другие сетевые плагины в игровой цели уже выключены (`TargetAllowList: Editor`).

1985 — управляющий порт TraceLog (Unreal Insights): `Engine/Source/Runtime/TraceLog/Private/Trace/Control.cpp`,
`GControlPort = 1985`, `Writer_ControlListen` → `TcpSocketListen` на всех адресах. Если порт занят, TraceLog
пробует 10 случайных портов 0x8000–0x9FFF. Сокет открывается при первом `Writer_UpdateControl`, то есть при
первом обновлении Trace (в игре — в конце кадра, `FTraceAuxiliary::StartEndFrameUpdate`).

## Почему это не выключается настройкой

- Сокет компилируется при `TRACE_PRIVATE_ALLOW_TCP_CONTROL`, которое по умолчанию равно
  `TRACE_PRIVATE_FULL_ENABLED`, а оно равно `UE_TRACE_ENABLED` — 1 в любой не-Shipping сборке на Windows
  (`TraceLog/Public/Trace/Config.h`).
- `FTraceAuxiliary::Initialize` вызывается из `FEngineLoop::PreInitPreStartupScreen` безусловно. Ни ключа
  командной строки, ни ini-настройки, которые запрещают управляющий сокет, нет (`-notracethreading`,
  `-notraceserver` и секция Trace в Engine.ini его не трогают).
- Плагина за этим нет: TraceLog — модуль ядра.
- `UE_TRACE_ALLOW_TCP_CONTROL=0` или `bEnableTrace = false` в `SaUnreal.Target.cs` меняют определения
  движка и требуют `BuildEnvironment = TargetBuildEnvironment.Unique`. Установленный движок
  (`C:\Program Files\Epic Games\UE_5.8`) собирает игру с готовыми библиотеками `UnrealGame`, и UBT
  отказывает: «Targets with a unique build environment cannot be built with an installed engine»
  (`RulesAssembly.cs`).
- Закрыть Trace во время работы (`UE::Trace::Shutdown`) небезопасно: освобождаются пулы буферов, в которые
  потоки продолжают писать события; к тому же первый listen может случиться раньше.

## Варианты

Выбран третий (24.11.2026): `tools\branch_package.ps1` кладёт exe веток в четыре постоянные папки
`build\package-branch1..4`, поэтому брандмауэр спрашивает не больше четырёх раз (плюс `package-play`).
Сам порт 1985 остаётся. Exe в слотах сборки `..\sa-unreal-builds\<branch>\Binaries\Win64` — по-прежнему
новые пути: запущенные напрямую, они снова вызовут окно брандмауэра.

1. Shipping-конфигурация для пакета игрока: TraceLog там минимальный, без управляющего сокета. Но в
   Shipping из установленного движка нет логов (`bUseLoggingInShipping` тоже требует уникальной среды),
   а сценарии и диагностика живут на логах — сценарные прогоны остаются на Development.
2. Движок из исходников: тогда `bEnableTrace = false` или `UE_TRACE_ALLOW_TCP_CONTROL=0` в цели.
3. Запускать exe веток из одного постоянного пути, чтобы окно брандмауэра появлялось один раз (инструменты
   `branch_package.ps1` / `link-package.ps1`). Правила брандмауэра не трогаем.
