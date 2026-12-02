# Стартовое меню (CMenuManager до начала игры)

С ADR 0166 на экране новое меню игры (docs/notes/game-menu.ru.md); описанный здесь порт меню
оригинала работает при `-SaClassicMenu` и внутри нового меню — для карты, брифов, статистики и
действий игры (`FrontendMenu::StartNewGame/LoadGame/…`, `EmbedPage`).

Баг 19: игра сразу начиналась с кат-сцены. Теперь она, как оригинал, открывается в главном меню;
main.scm (и с ним интро) запускается только после «Новая игра», сохранение — после выбора слота.

Файлы: ядро `Source/SaGameCore/Public/FrontendMenu.h`, `Private/FrontendMenu.cpp`,
`Private/FrontendScreens.cpp` (таблица экранов, читается из exe игрока при запуске, ADR 0134); хост `Source/SaUnreal/Private/SaBootstrapFrontend.cpp`,
`SaInterface.cpp` (слоты, файлы, `-SaFrontend=`); оракул `tools/prepare_frontend_menu_oracle.py`;
тест `tests/frontend_menu_comparison.cpp`; мутации `tests/data/frontend_menu_mutations.json`.

## Как в exe

| Что | Адрес |
|---|---|
| `WinMain`, состояние 6 (`FRONTEND_LOADED`): `m_bStartUpFrontEndRequested`, `m_bGameNotLoaded` | 0x748C6B |
| состояние 7 (`FRONTEND_IDLE`): `Game::FrontendIdle`, выход при закрытом меню или `m_bWantToLoad` | 0x748CA4..0x748CEB |
| состояние 8: `StartLoadingTune`, `Game::InitialiseGame`, `m_bGameNotLoaded = 0` | 0x748CF1..0x748D0F |
| `Game::FrontendIdle` (`CMenuManager::Process`, `DrawFrontEnd`) | 0x53E770 |
| `CMenuManager::Process` | 0x57B440 |
| `CheckForMenuClosing` | 0x576B70 |
| `Initialise` | 0x5744D0 |
| `DrawFrontEnd` (экран 42 → 34 до игры, 41 во время игры) | 0x57C290 |
| `ProcessUserInput` | 0x57B480 |
| `ProcessMenuOptions` / `ProcessPCMenuOptions` | 0x576FE0 / 0x57CD50 |
| `ProcessMissionPackNewGame` | 0x57D520 |
| `SwitchToNewScreen` (до игры: 6/8 — сразу новая игра, 11 → 13; Back из 1/33/35) | 0x573680 |
| `DoSettingsBeforeStartingAGame` (`m_bWantToRestart`, `m_bDontDrawFrontEnd`) | 0x573330 |
| `JumpToGenericMessageScreen` | 0x576AE0 |
| `ProcessFileActions` (загрузка 13, удаление 14, запись 18; ждут один кадр) | 0x578D60 |
| `C_PcSave::PopulateSlotInfo` | 0x619140 |
| `CMessages::InsertNumberInString` | 0x69DE90 |
| GXT → ASCII для sprintf (`/`, `*`, `?`, ≥0x7F → пробел) | 0x69F8C0 |
| `aScreens[44]`, по 0xE2 байта | 0x8CE008 |
| `ms_Slots[8]` / `ms_SlotFileName[8][0x104]` / `ms_SlotSaveDate[8][0x46]` | 0xC16EBC / 0xC16368 / 0xC16138 |
| поля `CMenuManager` (FrontEndMenuManager 0xBA6748): +0x2C blip, +0x32 dontDraw, +0x33 startUp, +0x54 entry, +0x5C active, +0x5D wantToRestart, +0x5F saveMenuActive, +0x60 wantToLoad, +0xE9 gameNotLoaded, +0xF4 onlySaveMenu, +0x15D/15E/15F/160 page/prev/slot/mpack, +0x1AE9 «не идёт перенастройка радио» | |

## Что перенесено

- Таблица экранов совпадает с exe побайтно (оракул сверяет все 44 экрана; поправлен байт типа
  11 у пустых строк экранов 31, 42, 43).
- Главное меню до игры: Start Game → New Game / Load Game / Delete Game, Options, Quit Game.
  Escape не закрывает главное меню; Back из Start Game / Options / Quit ведёт на строку 0 / 1 / 2
  главного меню. New Game до игры не спрашивает подтверждения (`SwitchToNewScreen` сразу вызывает
  `DoSettingsBeforeStartingAGame`), Load Game минует вопрос 11 и идёт на экран 13. Вопросы до
  игры — `FESZ_QQ`, `FES_LCG`, `FEQ_SRW`.
- `ProcessFileActions`: загрузка (проверка слота, при ошибке экран 20 `FET_LG`/`FES_LCE`),
  удаление (экран 15, строка 1, или 20 `FES_DEL`/`FES_DEE`), запись из меню сохранения (экран 19
  или 21 `FET_SG`/`FES_CMP`). Каждое действие ждёт один кадр, чтобы экран ожидания был нарисован.
- Меню сохранения по `m_bSaveMenuActive` (экран 16; после чита сначала предупреждение 22).
  Скриптовой команды, которая его открывает, в порте нет: `RequestSaveMenu` пока никто не
  вызывает (проверено только тестом).
- Список слотов `PopulateSlotInfo`: имя до 24 символов, дата `DD Месяц YYYY HH:MM:SS`, файл
  `THIS FILE IS NOT VALID YET` — свободный слот, контрольная сумма не сошлась — имя `FEC_SLC`
  («Slot N is corrupted») при состоянии «занят», как в 1.0 US (состояние 2 exe не пишет нигде).
  Месяц вне 1..12 повторяет текст месяца предыдущего слота (`(null)` если его не было) — так
  делает устаревший указатель в exe; оставлено как есть.
- Звуки меню: ошибка на пустом слоте (кроме меню сохранения), Back во время перенастройки радио
  даёт звук ошибки и не уходит; `AE_FRONTEND_START` не звучит, когда меню закрывает загрузка.
  `StartRadio` на странице звука и `CAudioEngine::Reset` перед новой игрой хост получает
  событиями, но не исполняет (пишет об этом в лог один раз).
- Mip mapping переключается только до игры (как в exe); «по умолчанию» (`FET_DEF`) теперь
  вызывает `SaveSettings` и подсказку `FET_HRD`, но сами значения по умолчанию
  (`SetDefaultPreferences` 0x573AE0) не перенесены.
- Хост: по умолчанию мир грузится за меню, ничего не идёт; New Game запускает main.scm, Load
  Game загружает `GTASAsf<n>.b` из `Documents\SA-Unreal User Files` (`-SaSaveDir=`; docs/notes/user-files.ru.md), Quit
  выходит. Из меню паузы во время игры New Game / Load Game открывают уровень заново и стартуют
  сразу (аналог `ShutDownForRestart` + `InitialiseWhenRestarting`). Неуправляемые запуски
  (`-SaBootstrapSmokeSeconds=`, `-SaLoadFile=`, `-SaNoScripts`, `-SaMenu=`, `-SaSkipFrontend`)
  стартуют сразу, как раньше; `-SaFrontend=newgame|load:<1..8>|quit|menu` оставляет меню и
  нажимает клавиши. Сценарии `frontend-newgame` (заодно пишет слот 1), `frontend-load`,
  `frontend-quit` в `tools/scenarios.json`; `{root}` в аргументах сценария — корень репозитория.

## Что не перенесено

- Наборы миссий (`MPACK\MPACKn\MPACK.DAT`): список всегда пуст, экран 7 не появляется.
- Мелодия экрана загрузки (`StartLoadingTune`; сам экран перенесён, `loading-screen.ru.md`) и
  затемнение камеры `DoSettingsBeforeStartingAGame`; случайная радиостанция, `UpdateRespectStat`, `SetZoneName`.
- Экраны настроек, которых нет в порте целиком: страница звука без радио (`ScrollRadioStations`,
  `PrintRadioStationList`), переназначение клавиш (экран 38), `SetDefaultPreferences`, джойстик
  (флаги инверсии осей — только `SaveSettings`), режим пользовательских треков (только
  `SaveSettings`), язык (только английский текст), видеорежимы (окно хоста). Статистика, брифы и
  оверлей банд на карте перенесены отдельно: pause-menu-pages.ru.md.
- Фон меню — те же спрайты `DrawBackground`, что в меню паузы (уже были). Звук главного меню
  не исследован: в просмотренных функциях вызовов музыки нет, кроме `StartRadio` на странице
  звука (не перенесено); есть ли музыка в оригинале, нужно проверить по кадру/записи оригинала.
- Мышь, `CentreMousePointer`, `CPad::Clear` при открытии/закрытии — как было в меню паузы.

## Отличия от exe

- Перезапуск из меню паузы — повторное открытие уровня Unreal, а не `CGame::ShutDownForRestart`.
- Мир грузится за главным меню (в exe — после выбора, за экраном загрузки).

## Проверено

- Ядро собрано (`cmake --build build/headless --config Release`), `interface_behavior` проходит.
- Оракул: 44 экрана таблицы, 5088 случаев с 29347 операциями (каждая строка каждого экрана с
  каждой клавишей до игры и во время неё, плюс случайные цепочки ввода, переходов, файловых
  действий, закрытия меню, `DrawFrontEnd`, запуска и меню сохранения) и 300 списков слотов —
  совпадение по состоянию, вызовам звука, `SaveSettings` и `PopulateSlotInfo`.
- `tools/mutation_check.py`: 19 из 19 намеренных поломок пойманы.
- Цель Unreal `SaUnreal Win64 Development` скомпилирована.

## Не проверено

- Игра не запускалась: главное меню на экране, New Game / Load Game / Quit в живой игре,
  перезапуск из меню паузы и новые сценарии не прогонялись.
- Кадр оригинального главного меню для сравнения не снимался.

## Баг 146: Start New Game / главное меню после экранов загрузки

Две причины. (1) После слияния экранов загрузки меню обрабатывалось и во время титульного
затемнения (`LoadingFrame`): нажатия `-SaFrontend=` уходили в невидимое меню и терялись — игра
стояла в меню. В exe WinMain доводит `DoPCTitleFadeIn` до конца до состояния 6, меню в это время не
работает; теперь `FSaInterface::ProcessMenu` пропускает кадры с экраном загрузки. (2) Для паузы
добавлена `-SaMenuKeys=up,down,enter` (только первый уровень): `-SaMenu=6 -SaMenuKeys=down,enter` —
«Start New Game» → «Да». Сценарий `pause-newgame`: рестарт уровня, новая игра идёт (game_ms 89350).
За кадром на exe ветки прошли `pause-newgame`, `frontend-newgame`, `frontend-load`,
`loading-screen`. Зависание из пакета пользователя на рестарте из паузы этим сценарием не
воспроизвелось — проверить в игре.
