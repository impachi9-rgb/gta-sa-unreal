# Меню игры (новое, вместо фронтенда оригинала)

Решение и отвергнутые варианты — ADR 0166. Здесь: что где, что перенесено, что нет, как проверять.

Файлы: ядро `Source/SaGameCore/Public/GameMenu.h`, `Private/GameMenu.cpp` (вкладки, строки,
навигация, действия), `Private/GameMenuDraw.cpp` (раскладка, попадание мыши, отрисовка),
`Private/GameMenuSettings.cpp` (умолчания страниц, строки переназначения, тексты клавиш, ini);
хост `Source/SaUnreal/Private/SaInterface.cpp` (`GameMenuFrame`, `GameMenuContext`,
`OpenGameMenuAtScreen`, `ApplyDisplayMode`), `SaBootstrapGameMode.cpp` (`LoadSettingsIni`,
`SaveSettingsIni`, F10), `SaGraphicsOptions.cpp` (`ProfileApplied`, `OpenScreen` → вкладка);
тест `tests/game_menu_behavior.cpp`; инструмент `tools/gxt_lookup.py` (строки GXT по ключам).

## Адреса exe, откуда взяты данные

| Что | Адрес |
|---|---|
| таблица экранов (инвентарь страниц и пунктов, GXT-ключи) | `aScreens` 0x8CE008 |
| `CMenuManager::SetDefaultPreferences` (умолчания страниц 3, 4/27, 36) | 0x573AE0 |
| `CMenuManager::LoadSettings` (0xBA6745 — байт инверсии мыши) | 0x57C8F0 |
| `CMenuManager::DrawStandardMenus`: 0xBA6745 ≠ 0 → «OFF» | 0x579F57 |
| `DrawControllerSetupScreen`: имена строк (массив на стеке) | 0x57F300 |
| строки на ногах / в машине (индексы имён) | 0x865598 / 0x865608 |
| `DrawControllerBound`: действие каждой строки | 0x57E6E0 |
| `GetControllerSettingTextWithOrderNumber` / `…KeyBoard` / `…Mouse` | 0x531E20 / 0x52FE10 / 0x52F390 |
| шаги ползунков `CheckSliderMovement`, переключения `ProcessMenuOptions` | порт, `FrontendMenu.cpp` |

## Вкладки и что на них

| Вкладка | Строки (GXT оригинала) | Бэкенд |
|---|---|---|
| Game | Resume `FEP_RES`, New Game `FES_NGA`, Load `FES_LOA` → слоты, Delete `FES_DEL` → слоты, Quit `FEP_QUI`; меню сохранения — слоты + `FESZ_CA` | `FrontendMenu::StartNewGame/LoadGame/DeleteGame/SaveGame/QuitGame` |
| Map | страница exe (`PrintMap`): перетаскивание, колесо, ПКМ/T — метка, L — легенда, Z — обзор | `FrontendMenu` встроенно |
| Stats | 8 разделов слева (`FES_PLA`…`FES_MSC`), справа `PrintStats` | встроенно |
| Brief | `PrintBriefs`; колесо и стрелки — старше/новее | встроенно |
| Controls | `FEC_CFG`, мышь (`FEC_MSH`, `FEC_IVV`, `FET_MST`*, `FET_MFL`*), джойстик (`FEJ_*`)*, `FET_CFT`/`FET_CCR` → переназначение, `FET_DEF` | `MenuSettings`, `ControllerConfig` |
| Audio | `FEA_MUS`, `FEA_SFX`, `FEA_BAS`, `FEA_ART`, `FEA_RSS`*, `FEA_TIT`: `FEA_MPM`, `FEA_AMS`*, `FEA_SCN`*, `FET_DEF` | `SaAudio` (громкости, EQ, автонастройка, режим треков) |
| Display | `FED_BRI`, `MAP_LEG`, `FED_RDR`, `FED_HUD`, `FED_SUB`, `FED_GLS`; `FED_ADV`: `FEM_LOD`, `FEM_FRM`, `FED_WIS`, `FED_FXQ`, `FED_MIP`*, `FED_AAS`, `FED_RES`, режим окна, «Apply display mode», `FET_DEF` | `MenuSettings`, `framelimit`, `UGameUserSettings` |
| Graphics | Original/Modern, пресет, опции реестра по категориям (PgUp/PgDn), Apply/Revert/Defaults | `sa::gfx` (ADR 0154) |
| Language | `FEL_ENG`, `FEL_SPA` (как в таблице 1.0 US) | GXT при следующем запуске |

\* — показано выключенным: «Not ported yet: the setting is kept, the game does not use it.» В лог
один раз: `Menu: the option <id> is shown disabled: its back end is not ported.`

## Раскладка (баг 330)

Всё, кроме фона, стоит в колонке не шире 1792 единиц (экран 16:9 без полей) по центру: на 21:9 и
32:9 строки, панель описания и вкладки не разъезжаются. Вкладки — короткие подписи заголовков
страниц оригинала (`FEH_MAP`, `FEH_STA`, `FEH_BRI`, `FEH_CON` «Controller», `FEH_AUD`, `FEH_DIS`,
`FEH_LAN`; Game — `FET_PAU`/`FEP_STG`, Graphics — английский текст порта), заголовок страницы —
длинный (`FEO_CON` «Controller Setup» и т. д.). Ширины подписей меряются шрифтом игры при
отрисовке (`GameMenu::Draw`, при изменении кадр раскладывается заново); у всех вкладок одна высота
шрифта (28 единиц), ячейка = подпись + одинаковые поля 22 единицы + поровну остаток ряда, так что
промежутки между подписями равны. Не помещается — уменьшаются все подписи вместе. Так же
расставлены категории графики (22 единицы). Текущая вкладка — приподнятая ячейка и золотая полоса,
под указателем — бледная ячейка и тонкая голубая полоса; по краям ряда — клавиши Q и E. Кнопка Back
и кнопки графики — по краям колонки.

## Звуки (баг 329)

Каждое перемещение выбора (клавиши, геймпад, указатель по строкам, вкладки, кнопки вопроса) —
`AE_FRONTEND_HIGHLIGHT` (3); указатель, переводящий выбор на другую строку, звучит, как в
`CMenuManager::UserInput` (0x57FD70, вызов 0x57FFCD) — раньше порт менял строку молча. События
копятся в `GameMenu` за кадр, хост отдаёт их все `CAEFrontendAudioEntity::AddAudioEvent` (0x4DD4A0)
в том же кадре; каждая пара звуков (левый и правый) берёт свой канал, `CAESoundManager::Service`
(0x4F0000) идёт 30 раз в секунду и ставит всё, что пришло между вызовами. Правил «перезапуска» у
подсветки в exe нет: пары перекрываются.


Мышь: наведение выделяет строку, щелчок — выбрать/переключить, «<»/«>» — шаг значения, ползунок
перетаскивается, колесо прокручивает список, ПКМ — назад (на карте ПКМ — метка, как в оригинале),
кнопка Back внизу слева. Клавиатура: стрелки, Enter, Esc, Q/E и Tab/Shift+Tab — вкладки, PgUp/PgDn —
категории графики, Space — применить, Backspace — откатить графику или очистить клавишу, Delete —
очистить клавишу. Геймпад: крестовина/стик, A, B, LB/RB, LT/RT, X, Y, Start. Удержание стрелки
повторяет шаг через 0,45 с каждые 0,09 с реального времени.

Переназначение: Enter или щелчок по строке → «PRESS A KEY OR BUTTON», любая клавиша или кнопка
мыши, известная exe (`SaBoundKeyJustPressed`); Esc отменяет. Клавиша, занятая другим действием
списка, подсвечивается красным — кроме пересечений раскладки по умолчанию (колесо: смена оружия и
зум прицела).

## Опции командной строки

`-SaClassicMenu` — меню оригинала. `-SaMenu=<экран exe>` открывает вкладку (0 Stats, 2 Brief, 5 Map,
3/26 Audio, 4/27 Display, 33/36/39/40 Controls, 37/38 Controls → на ногах, 28 Language, 1/41/42/34
Game, 6/9/10/35 — Game с вопросом или списком, 16 — меню сохранения). `-SaMenuKeys=` — шаги по
одному в кадр: клавиши (`up`, `down`, `left`, `right`, `enter`, `back`, `next`, `prev`, `pageup`,
`pagedown`, `apply`, `revert`, `clear`), `click:<id строки>` и `tab:<вкладка>` напрямую,
`mouse:<id строки>`, `mousetab:<вкладка>` и `rclick` — через указатель и проверку попадания
(после отпускания лог `Menu: mouse click on <id> released; <вид>, selected row N, value "…"`).
`-SaFrontend=newgame|load:<n>|quit|menu` — как раньше, но новым меню.

## Настройки

`SaUnrealSettings.ini` рядом с `sa_unreal.set` в «SA-Unreal User Files»: `[menu]` — все поля
`MenuSettings` (float печатаются `%.9g`, читаются без потерь), `[controls]` — `actionN=код/порядок`
× 4 типа. Нет файла → берутся настройки `sa_unreal.set` (если его нет — умолчания игры) и файл
записывается. Неизвестные и испорченные строки — предупреждение в лог, остальное читается.
`-SaSettings=<файл>` — по-старому, только `gta_sa.set`.

## Отличия от exe

Перечислены в ADR 0166: Esc главного меню, сглаживание сразу, frame limiter = `framelimit`, правило
новой клавиши, язык при запуске, строка «Default controls».

## Проверено

- `game_menu_behavior` (headless): вкладки паузы и главного меню, Esc/Back, вопросы (No первым,
  `down,enter` — Yes), загрузка (провал проверки → `FES_LCE`), удаление, меню сохранения с
  предупреждением о читах, мышь (наведение, щелчок по переключателю, стрелки, перетаскивание
  ползунка яркости до 288 из 384, шаг клавишей +24 = 363/15, вкладка щелчком, ПКМ), модальность
  вопроса, ввод встроенной карты (ПКМ карте, Esc нет), разделы статистики, переназначение
  (клавиша, кнопка мыши, Esc, Delete), таблицы exe (22/28/25 строк, Trip Skip = 47, турель 41),
  тексты клавиш, умолчания страниц, ini туда и обратно, вкладка графики (вопрос при уходе,
  Apply, Revert и категория мышью), отрисовка и разовое сообщение о непортированном.
- Оракулы `frontend_menu_executable_comparison`, `frontend_input_executable_comparison`,
  `menu_helper` — проходят после изменений `FrontendMenu`; `sa_core_dll_interface_check`.
- Цель `SaUnreal Win64 Development` собрана (`toolsuild_branch.ps1`). В пакете ветки
  (`branch_package.ps1`, контент main) прошли сценарии `game-menu-main`, `game-menu-pause`,
  `game-menu-display`, `game-menu-bindings`, `game-menu-mouse` (щелчки через проверку попадания:
  переключатель туда-обратно, вкладки, привязки, вопрос, ПКМ), `game-menu-keys`, `graphics-screen`,
  `graphics-original-switch`, `graphics-original-switches`, `pause-map`, `pause-newgame`. Кадры
  страниц главного меню, паузы, дисплея, графики, клавиш и карты просмотрены.

- Баги 329/330: `game_menu_behavior` (`RapidNavigationSounds`: пять шагов в одном кадре — пять
  подсветок, двенадцать шагов по кадру без забора событий — двенадцать, указатель по шести строкам —
  подсветка на каждую смену строки), `audio_engine_behavior` (`RapidMenuSoundChecks`: подсветки
  каждые 90 мс и четыре в соседних кадрах 144 Гц, сервис 30 Гц, пауза — все 36 звуков получили
  канал и доиграли, ни один не оборван раньше 50 мс; на синтетических банках и на банках игры).
  Цель `SaUnreal Win64 Development` собрана; в пакете ветки (`tools\capture_menu_tabs.ps1`) сняты
  кадры всех вкладок и наведения на 1920×1080, 2560×1440 и 2560×1080 (21:9) — осмотрены: вкладки
  одной высоты с равными промежутками, подписи не налезают на стрелки, колонка по центру на 21:9.

## Не проверено

- Звуки меню на слух в живой игре: запись `-Wav` сделана, но подсчёт щелчков по ней не надёжен
  (в записи и звуки мира), а через устройство звука (поток рендера звука Unreal) путь не проверялся.
  Ядро доказано тестами; если обрывы останутся на слух — смотреть хост (`FSaAudio::MenuEvents`,
  `USaAudioOutput`).
- Испанские подписи вкладок (ширины меряются шрифтом, но кадра с `spanish.gxt` нет).

- Сценарии `game-menu-audio`, `-controls`, `-language`, `-load`, `-quit-ask`, `pause-stats`,
  `pause-brief`, `frontend-*` и цель редактора не прогонялись (пакетная проверка координатора).
- Режим экрана из меню в живом окне (при `-RenderOffscreen` только пишется в лог).
- Испанский текст на экране (`spanish.gxt` и таблица шрифта для языка 4).
