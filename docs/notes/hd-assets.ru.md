# HD-ресурсы пользователя и круглый HUD (TODO 192)

## Слой HD-замен

Файлы пользователя только читаются; ничего из них не попадает в Git. Производная папка —
`build/hd-overrides` (игнорируется Git), её делает `tools/hd_overrides.py`.

### Как пересобрать

```powershell
python tools\hd_overrides.py
```

Ключи: `--mods` (папка modloader, по умолчанию `%SA_REFERENCE_DIR%\modloader`),
`--aspect-fixes` (`<released projects>\sa-aspect-ratio-fixes`), `--converter`
(`%SA_GAME_DIR%\ResourceConverter.exe`), `--out` (`build\hd-overrides`).
Около 15 с. Пакет пересобирать не нужно: `Play.cmd` передаёт `-SaHdRoot=<пакет>\..\hd-overrides`,
то есть `build\hd-overrides` основного checkout'а.

### Как устроено

Скрипт собирает во временной папке `build/hd-overrides-stage/game` минимальную «папку игры»
(`models/hud.txd`, `models/fonts.txd`, `models/fronten2.txd`, `models/txd/loadscs.txd`,
`models/txd/<оружие>.txd`, `models/gta3.img` VER2 с `radarNN.txd`) и прогоняет тот же конвертер
Resource System, которым получен `content`: `ResourceConverter convert <stage>/game
<stage>/converted --asset texturesets` (v0.10.2, SHA-256 `d730f149ebe14734…`; конвертер и
формат — `<sa-resource-system checkout>`, `src/converter/convert/ui_sources.cpp`). Результат —
PNG/DDS-папки в формате `content` (с `asset.json`). Затем:

- `ui/hud`, `ui/fonts`, `ui/frontend2`, `ui/loadscs`, `ui/radar/radarNN` копируются как есть;
- словари оружия конвертируются как скриптовые (`ui/script/<модель>`), из них в
  `weapons/<модель>/` остаются только `*icon.png` и `*crosshair.png`;
- `data/fonts.dat` копируется из мода шрифтов;
- `hd-overrides.json` — список исходных файлов с SHA-256 и команда конвертера.

### Список замен

| Что | Источник | В папке замен | Чем читается |
| --- | --- | --- | --- |
| HUD (кулак, siteM16, siterocket, radardisc, иконки радара…, 69 текстур) | `modloader\hq hud\hud.txd` | `ui/hud/*.png` | `FSaInterface::Texture` |
| Тайлы карты радара и карты меню (144, 512×512) | `modloader\hq map\radar00..143.txd` | `ui/radar/radarNN/radarNN.png` | то же |
| Загрузочные экраны (loadsc0..14, 2560×1920, и др.) | `modloader\hq loadscreens\LOADSCS.txd` | `ui/loadscs/*.png` | то же |
| Фоны меню (back2..8, map) | `modloader\hq backgrounds\fronten2.txd` | `ui/frontend2/*.png` | то же |
| Шрифты font1/font2 (1024×1024) | `modloader\hq fonts ru\models\fonts.txd` | `ui/fonts/*.png` | то же |
| Метрики шрифтов | `modloader\hq fonts ru\data\fonts.dat` | `data/fonts.dat` | `FSaInterface::Load` |
| Иконки оружия (44 словаря) и прицел снайперки | `modloader\hq weapon icons\<модель>.txd` | `weapons/<модель>/*icon.png`, `*crosshair.png` | `SaLoadWeaponModel` |
| Рамка видоискателя камеры (512×512) | `sa-aspect-ratio-fixes\extras\cameraCrosshair.png` | `weapons/camera/cameraCrosshair.png` | `SaLoadWeaponModel` |

Заметки:

- `fronten2.txd` есть и в `hq loadscreens`, и в `hq backgrounds` (файлы разные, приоритет в
  modloader.ini у обоих одинаковый). Берётся `hq backgrounds` — это замена фонов меню по брифу.
- `.dff` из `hq weapon icons` не используются (модели оружия — из `content`), только текстуры
  иконок и прицела. Текстуры моделей оружия из этих словарей не подменяются.
- Из `hq fonts ru` берутся только текстуры шрифтов и `fonts.dat`; `.gxt` (русский текст) не
  берутся, язык игры не меняется. Если русский шрифт переставил глифы латиницы, это будет видно
  в игре — не проверено.
- Рамка камеры из extras заменяет `cameraCrosshair` и в HD, и в обычном словаре camera.txd.

### Хост

- `Source/SaUnreal/Private/SaHdOverrides.h/.cpp`, категория лога `LogSaHd`:
  `-SaHdRoot=<папка>` — папка замен; `-SaNoHd` — не читать её. Нет папки — предупреждение в
  логе, игра идёт на `content`.
- `FSaInterface::Load`: PNG из `<HdRoot>/ui` замещают файлы `content/ui` с тем же
  относительным путём (по одному файлу; чего нет в HD, берётся из content); `fonts.dat` — из
  `<HdRoot>/data`, если есть. В логе: число HD-замен и откуда взят `fonts.dat`.
- `SaLoadWeaponModel`: иконка и прицел модели заменяются PNG из `<HdRoot>/weapons/<модель>`.
- Размер текстур не важен: HUD, шрифты (`u = n/16`, `v = n·0.078125`), радар и экраны
  рисуются нормированными UV.

## Круглый радар, прицел, скоуп и видоискатель (отступление)

Источник — проект пользователя `sa-aspect-ratio-fixes` (MIT, автор — пользователь), ревизия
`437b261088e8afc6528375398ff340ef95aedd24` (2026-10-13): `src/radar.cpp` (SHA-256
`457b7d417f760f96…`), `src/crosshair.cpp` (`dd876972ea76a465…`), `src/geometry.cpp`
(`d7cd7129698bce23…`), `src/addresses.h`, `src/addresses_radar.h`. Код не копировался:
перенесены формулы.

Суть: `SCREEN_STRETCH_X(a) = a·W/640` заменяется на `a·H/448` (одна шкала по обеим осям) в
местах, которые плагин перенаправляет, так что круг остаётся кругом на любом экране.

Ядро: `sa::ui::RoundHud` в `Screen` (`UiDraw.h`), по умолчанию всё выключено (поведение exe);
хост включает всё (`SaHdOverrides::RoundHud`), `-SaOvalHud` возвращает овалы exe.

| Флаг | Места exe (сайты плагина) | В порте |
| --- | --- | --- |
| `radar` | `TransformRadarPointToScreenSpace` 0x583480, маски углов в `CHud::DrawRadar` 0x58A330 | `Radar::TransformRadarPointToScreenSpace`, `Hud::DrawRadar`: диаметр 86, слева 40, снизу 28 (единицы высоты экрана, `AspectRatioFixes.ini` по умолчанию); выступ масок `4·86/94` |
| `blips` | `ShowRadarTraceWithHeight` 0x584070, `DrawRadarSprite` 0x585FF0, `DrawEntityBlip` 0x587000 (размеры) | те же функции, размер `8` и множитель трасс |
| `crosshair` | `CHud::DrawCrossHairs` 0x58E2FA/0x58E4ED (siteM16), 0x58E75B (siterocket 24 и смещение 20, один множитель — проверено дизассемблером) | `Hud::DrawCrossHairs`, `DrawFirstPersonCrossHairs` |
| `scope` | 0x58E7CE (скоуп 210×210), 0x58E7F8/0x58E7FE (кольцо камеры 256×192 → 192×192), `DrawSniperSideFill` плагина | `DrawFirstPersonCrossHairs`; `DrawOuterZoomBox` для снайперки: чёрные поля от краёв экрана до `центр ± 210·H/448`, перекрытие 1 пиксель |

Не перенесено (в порте нет этих элементов или вне задачи): кольцо самолёта и альтиметр
(`DrawRadar` их не рисует в порте), `DrawAreaName`/`DrawVehicleName`/`DrawTripSkip`, которые
плагин сдвигает вслед за радаром (в порте не портированы), минимальная ширина метки
захвата ракетницы `CWeaponEffects::Render` (не портирован), блок HUD игрока, текст, FOV,
спрайты мира, textdraw'ы SA-MP — это другие модули плагина. Позиции блипов на карте меню
(не размеры) плагин не трогает — порт тоже. Стрелка игрока (`DrawBlips`, `SCREEN_STRETCH_X(8)`
по обеим сторонам) плагином не перенаправлена и осталась как в exe.

## Что проверено

- Ядро собрано; `interface_behavior`, `radar_range_*`, `radar_blips_behavior`,
  `radar_blips_executable_comparison`, `sniper_hud_*` проходят (exe
  `%SA_GAME_DIR%\gta_sa.exe`): путь exe не изменился.
- `round_hud_behavior`: при включённом `RoundHud` радиусы радара по X и Y равны, диаметр 86
  единиц высоты, отступы 40/28; отверстие снайперского скоупа 420 единиц высоты; при
  выключенном радар как в exe (1920×1080, 2560×1080, 1024×768).
- `tools/hd_overrides.py` прогнан: 192 словаря, 348 текстур, 0 ошибок, 287 PNG в папке замен.
- Цель Unreal собирается (`tools\build_branch.ps1`).

Не проверено: запуск игры (как выглядят HD-шрифты с американским GXT, HD-иконки, круглый
радар и маски в кадре), пакет.
