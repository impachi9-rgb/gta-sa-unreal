# Графические настройки: реестр, «Original / Modern», современный экран

Не порт функции exe: это собственные настройки порта (ADR 0154). В `gta_sa.exe` 1.0 US из этого
есть только страница Options меню (`aScreens`, 0x8CE008, экран 33), в которую добавлен один пункт.

## Что сделано

**Ядро** (`Source/SaGameCore`, без Unreal, `sa::gfx`):

* `GraphicsSettings.h` — `Setting` (id, подпись, описание, категория, значения с именем,
  стоимостью и ключами запуска, `original`, `modern`, `presets[4]`, `Applies::Live|Restart`,
  `Scope::Look|Shared`, ссылка на ADR), `Registry` (проверяет id, значения, умолчания и пресеты),
  `Profile` (режим, современные значения по id и имени значения, переопределения запуска из
  `-SaGfx=`), `ScreenModel` (вкладки, строки, Apply/Revert/Defaults/Close, вопрос при выходе).
* `GraphicsSettingsCatalog.cpp` — все опции. Сейчас 26:

| Категория | id | Original | Modern по умолчанию | Применяется |
|---|---|---|---|---|
| Display | `framelimit`, `vsync` | — (Shared) | Off | сразу |
| Quality | `aa` (ADR 0159, 0209) | Game menu (уровень меню игры: выключен — нет, иначе SMAA; только Original) | DLAA, где есть плагин и RTX, иначе TSR (`ChooseModernAa`) | сразу |
| Quality | `sharpen` | Off | Off | сразу |
| Quality | `skysmooth` (ADR 0015) | `-SaNoOutputDither -SaSkyLinear` | On | после перезапуска |
| Quality | `deband` (ADR 0016) | `-SaExeTextureSteps` | On | после перезапуска |
| Quality | `lightsmooth` (ADR 0018) | `-SaNeonExe -SaLightsStepped` | On | после перезапуска |
| Quality | `weaponalpha` (ADR 0133) | `-SaWeaponAlphaBlend` | Smooth | после перезапуска |
| Quality | `hdtextures` (ADR 0017) | `-SaNoHd` | From mods | после перезапуска |
| Upscaling | `scale`, `upscaler`, `framegen` (ADR 0153) | 100 %, Auto, Off | так же | сразу |
| Effects | `bloom`, `lensflares`, `motionblur`, `tonecurve`, `vivid`, `vignette`, `filmgrain`, `fringe` | Off | Off | сразу |
| View distance | `viewdist` (ADR 0011) | `-SaStreamExe` | 800 m | после перезапуска |
| View distance | `lodfade` (ADR 0013, 0162) | `-SaLodFadeExe -SaFadeAlpha` | Per object (дизеринг при временном сглаживании, меняется вместе с `aa` сразу; «Per object blended» — `-SaFadeAlpha`) | после перезапуска |
| View distance | `carfade` (ADR 0027) | `-SaCarFadeExe` | Smooth | после перезапуска |
| View distance | `grass` (ADR 0026, 0169) | `-SaPlantsExe` | Far (150 м) | после перезапуска |
| Performance | `hlod` (ADR 0043), `farpose` (ADR 0025) | — (Shared) | On, Every frame | после перезапуска |

  Пресеты трогают `scale`, `aa`, `viewdist`, `grass`, `bloom`, `lensflares`; High совпадает с
  умолчаниями. Значение `viewdist` «500 m» — это `-SaHdDistance=500` при щедром стриминге; его
  стоимость не измерена.

**Хост** (`Source/SaUnreal`):

* `SaGraphicsSettings.{h,cpp}` — реестр процесса и профиль запуска: читает
  `SaUnrealGraphics.ini` из «SA-Unreal User Files» (`-SaGfxSettings=<файл>` — другой), сверху
  `-SaGfx=`; лог `LogSaGraphicsSettings`. Профиль перечитывается в начале каждого запуска
  последовательности сценариев (как в свежем процессе). В коммандлетах редактора не читается.
* `SaCommandLine()` (`SaScenarioSequence.cpp`) возвращает командную строку запуска плюс ключи
  профиля на момент старта запуска. Так системы, читающие `-SaLodFadeExe` и прочие ключи, видят
  выбор игрока без изменений в них. Опции `Restart`, изменённые во время игры, ждут перезапуска;
  экран показывает их в строке состояния.
* `SaGraphicsOptions.cpp` — живые опции (постэффекты, AA, масштаб, апскейлеры, кадры): значения
  берутся из профиля по id (`OptionIds`), применение как раньше. `-SaGfxBench` работает как
  раньше и не пишет ini.
* С ADR 0166 экран — вкладка Graphics нового меню игры (docs/notes/game-menu.ru.md); UMG-виджет
  ниже удалён, описание оставлено для истории. `SaGraphicsScreen.{h,cpp}` — `USaGraphicsScreenWidget`, UMG без ассетов: шапка с переключателем
  ORIGINAL/MODERN и временем кадра, вкладки, строки (значение, отметка изменения «•»,
  стоимость или «restart»), описание опции справа, строка состояния, кнопки, вопрос «Apply the
  changes?». Шрифт — Roboto движка, цвета свои; ассетов Rockstar нет.
* Ввод экрана (`FSaGraphicsOptions::ScreenFrame`): стрелки/крестовина/левый стик — выбор и
  значение, Enter/A — выбрать, Esc/B/F10 — назад, Q/E, PageUp/PageDown, Tab/Shift+Tab, LB/RB —
  вкладки, Space/X — применить, Backspace/Y — отменить изменения. Удержание стрелки повторяет
  через 0,45 с каждые 0,09 с реального времени (не зависит от частоты кадров).
* Пауза: пока экран открыт, шаги игры не идут (`MenuActive` в `Tick`, `Timer.SetUserPause` в
  `InterfaceFrame`), ввод не доходит ни до игры, ни до меню паузы (`TakesInput`, и в кадр
  закрытия тоже, чтобы Esc не закрыл и меню).
* Пункт меню: `FrontendMenu::EnableGraphicsEntry` вставляет на страницу Options (экран 33) пункт
  с действием 100 под Language; Back остаётся на своём месте (490, 380). Текст — ASCII в шрифте
  меню, GXT-ключа нет. ←/→ — Original/Modern (сразу применяется и сохраняется), Enter в Modern
  открывает экран, Enter в Original — Modern.

## Опции командной строки

`-SaGfx=<id>:<value>,...` (значение по имени без пробелов, без «%», или номером; `mode:original`,
`preset:low`), `-SaGfxSettings=<файл>`, `-SaGfxMenu` (экран открыт со старта; `-SaGfxMenuAt=<секунд>` — позже, когда сцена загружена), `-SaGfxKeys=<клавиши>`
(up, down, left, right, enter, back, next, prev, apply, revert — по одной каждые 0,5 с после
открытия экрана), `-SaNoGraphicsEntry`.

## Как добавить опцию (параллельные ветки)

1. `Setting` в `GraphicsSettingsCatalog.cpp` (категория, значения, `original`, `modern`,
   `presets`, `applies`, `reference`).
2. Читается при старте — каждому значению свои `switches`, система читает ключ через
   `SaCommandLine()`. Применяется сразу — новый индекс в `enum` и `OptionIds` в
   `SaGraphicsOptions.cpp` и код в `ApplyValues()`.
3. Тест `graphics_settings_behavior` проверяет, что умолчания Modern не дают ключей и что Original
   ставит значение оригинала каждой `Look`-опции.

## Не сделано

* ~~Мышь на экране~~ — есть во вкладке Graphics меню игры (ADR 0166).
* Опции `Restart` не применяются на ходу.
* Звук при открытом экране из игры (F10) не ставится на паузу; шаги игры стоят.
* Описания и подписи только по-английски (у меню оригинала — GXT).
* Яркость, дальность прорисовки, уровень сглаживания, мип-маппинг и качество эффектов остаются в
  меню оригинала (это опции exe, `gta_sa.set`). MSAA в deferred нет (ADR 0159): уровень меню
  действует только через `aa` = Game menu (SMAA или ничего).

## Что проверено

* `graphics_settings_behavior` (headless): реестр отвергает плохие опции; каталог полон;
  умолчания Modern = прежний порт (нет ключей, все эффекты 0, пресет High); Original ставит
  значения оригинала, не трогает SilentPatch и widescreen, обратно в Modern — выбор цел;
  пресеты; ini туда и обратно, старый файл F10, незнакомые опции; `-SaGfx=`; ожидание
  перезапуска; экран: вкладки, Apply, Revert, вопрос при выходе, недоступные значения.
* `frontend_menu_behavior`: пункт на странице Options, Back на месте, ←/→ и Enter.
* Сборка Unreal и кадры экрана — в отчёте ветки.
