# Страницы меню паузы: статистика, брифы, карта

Что было до этой ветки: карта (PrintMap) с зумом, панорамой, легендой, путевой точкой, туманом
непосещённых зон и HD-тайлами (`modloader\hq map`, см. hd-assets.ru.md) уже перенесена
(frontend-menu.ru.md, radar-blips.ru.md); страницы звука/экрана/управления — пункты меню есть.
Здесь добавлены страницы статистики, история брифов и оверлей территорий банд на карте.

Файлы: ядро `Source/SaGameCore/Public/StatsDisplay.h` + `Private/StatsDisplay.cpp`
(ConstructStatLine), `PreviousBriefs.h/.cpp` (CMessages::PreviousBriefs), `PauseMapZones.h/.cpp`
(зоны для оверлея), `FrontendMenu.cpp` (PrintStats, PrintBriefs, прокрутка, ввод брифов),
`Radar.cpp` (DrawRadarGangOverlay, AreaOnRadar); хост `SaInterface.cpp/.h`, `SaScriptWorld.cpp`
(PRINT → история), `SaBootstrapGameMode.cpp` (CStats и навыки оружия для меню). Оракул
`tools/prepare_stats_display_oracle.py`, тест `tests/stats_display_comparison.cpp`
(`SA_STATS_DISPLAY_EXE`), мутации `tests/data/stats_display_mutations.json`. Оракул фронтенда
(`prepare_frontend_menu_oracle.py`) теперь сверяет и поля +0 (направление прокрутки), +4
(скорость), +8 (строка брифов).

## Адреса

| Что | Адрес |
|---|---|
| `CStats::ConstructStatLine` (тела в gta-reversed нет) | 0x55A780 |
| `CStats::BuildStatLine` | 0x559230 |
| таблицы страниц (по 6 байт: id int16, формат, «всегда», «особая»; конец −99) | 0x8CD8A0, 0x8CD938, 0x8CD9B0, 0x8CD9D8, 0x8CDA70, 0x8CDAC8, 0x8CDBF8, 0x8CDE08 |
| таблица скрытых строк немецкой версии (id 167..209) | 0x55B6F8 |
| `PopulateFavoriteRadioStationList` / `FindMost` / `FindLeast` | 0x558EC0 / 0x558FA0 / 0x559010 |
| `CAERadioTrackManager::GetRadioStationNameKey` | 0x4E8380 |
| `CStats::FindCriminalRatingString` | 0x55A210 |
| удаление `~x~` из строки | 0x719240 |
| GXT → Windows-1252 для sprintf (`FEST_OO`, `ST_MILE`) | 0x69F7E0 |
| `CMenuManager::PrintStats` | 0x574900 |
| `CMenuManager::PrintBriefs` | 0x576320 |
| действие «Stat» (влево/вправо: прокрутка) в `ProcessMenuOptions` | 0x577108 |
| ввод страницы брифов в `AdditionalOptionInput` | 0x578C84 |
| скорость прокрутки 150 при закрытии меню | 0x576CDF |
| `m_nSelectedRow = 3` в `Initialise` | 0x5744D0 |
| `CMessages::AddToPreviousBriefArray` / `ClearPreviousBriefArray` | 0x69DD50 / 0x69DE70 |
| `CMessages::InsertStringInString` | 0x69E040 |
| PRINT / PRINT_NOW передают `bAddNextMessageToPreviousBriefs` (0xA4448B) и ставят его обратно в 1 | 0x468119 / 0x4681A1 |
| `CRadar::DrawRadarGangOverlay` | 0x586650 |
| `CRadar::DrawAreaOnRadar` / `ClipRadarPoly` | 0x5853D0 / 0x585040 |
| `CGangWars::CanPlayerStartAGangWarHere` (в защищённой секции, 0x15699C0) | 0x443F80 |

## Что перенесено

- ConstructStatLine целиком: 8 таблиц, все форматы (`%d`, `%.2f`, деньги, вес кг/фунты — в
  метрике sprintf получает `%d` с double и печатает младшую половину его битов, так и оставлено;
  мили, метры/футы с округлением float, время `м:сс`, полосы), все особые строки: время игры,
  граффити, любимая банда по убийствам (беззнаковое сравнение), убитые бандиты, любимая/нелюбимая
  радиостанция, оружие в руках и навыки по каждому, ранг по стату 169 (цепочка сравнений exe
  как есть: 1 ч 40 мин даёт ST_PR19), рейтинги банд, деньги (стат 35 − 37), территория,
  проценты 252..257, автошкола, трюки, «n из m». Немецкая таблица скрытых строк и метрика —
  входы (`StatLineWorld`), по умолчанию выключены, как в английской версии.
- PrintStats: страница = выбранный пункт (не больше 8), позиция −120 при смене страницы,
  прокрутка, перенос строк по кругу, затухание у краёв 80..110 и 300..330, полосы
  (`DrawBarChart` с рамкой), криминальный рейтинг и его название вверху.
- Прокрутка «Stat»: вправо — вверх, иначе вниз; повторное нажатие при 150 — быстро (20), смена
  направления останавливает/запускает; при закрытии меню скорость снова 150.
- PrintBriefs: 4 брифа от `m_nSelectedRow` вниз, числа и строка вставляются
  (`InsertNumberInString`, `InsertStringInString`), клавиши — через `HelpBox::InsertPlayerControlKeys`;
  стрелки мигают каждые 700 мс времени паузы, пока `m_bMapLoaded`. Вверх/вниз двигают строку
  (3..19, вверх — только если есть более старый бриф).
- История брифов: `AddToPreviousBriefArray` (повтор не добавляется, список сдвигается, 20 штук),
  её наполняют PRINT/PRINT_NOW с флагом 0xA4448B, справка с флагом брифа и
  ADD_HELP_TO_BRIEF_HISTORY.
- Оверлей банд на карте: зоны с режимом радара 1 (цвет) и 2 (мигание по `sin`), зона 0 и зоны, где
  `CanPlayerStartAGangWarHere` ложно, пропускаются; фильтр `m_ShowGangAreaBlips`.

## Отличия от exe

- Прокрутка статистики: exe сдвигает список, когда прошло больше 40 мс времени паузы, то есть
  на своих 30 FPS — каждый второй кадр. Порт сдвигает её раз в два шага по 1/30 с времени
  паузы при любой частоте кадров.
- История брифов хранит копию текста; указатель exe используется только для сравнения повторов.
  В exe после смены текстов миссии старый бриф показал бы то, что теперь лежит по старому адресу.
- PRINT (очередь) попадает в историю сразу, а не когда дойдёт до начала очереди: список сообщений
  порта держит только первое сообщение (так было и раньше, см. SaScriptWorld::Print).
- `ClipRadarPoly`: если угол зоны вне квадрата [−1, 1], порт режет многоугольник по сторонам
  (Сазерленд — Ходжмен) вместо `LineRadarBoxCollision`; площадь та же, веер может начинаться с
  другой вершины. Внутри карты (все зоны в ±2990) путь exe и порта совпадают.
- 0x719240 в exe читает дальше конца строки с незакрытой `~`; порт останавливается на конце.

## Что не перенесено

- Список радиостанций на странице звука (`PrintRadioStationList`, `ScrollRadioStations`),
  переназначение клавиш (экран 38), `SetDefaultPreferences`, меню фильтров меток (Space,
  `CMenuSystem`), сохранение `stats.html` по S (`SaveStatsToFile`).
- Оверлей банд на радаре HUD (`DrawMap` → `DrawRadarGangOverlay(false)`, проверка `m_radarRect`).
- В хосте нет счётчиков граффити, трюков, рейтингов банд, времени прослушивания радио и
  `CGangWars::bGangWarsActive` / `CanPlayerStartAGangWarHere`: эти строки показывают 0 /
  пропускаются, оверлей выключен (`FSaInterface::GangWarsActive`, `CanStartGangWarHere` — место
  для ветки gang-wars).

## Проверено

- Ядро собрано (`cmake --build build/headless --config Release`).
- Оракул ConstructStatLine: 400 случайных наборов статов × страницы 0..8 и одна случайная выше
  — 87 605 строк (метка, значение, стат полосы, возвращаемое число) совпали с exe. sprintf
  форматирует Python (проверяются формат и аргументы, не цифры CRT для огромных чисел).
- Оракул фронтенда с новыми полями: 5088 случаев, 29 381 операция — совпадение (он и нашёл
  установку 150 при закрытии).
- `tools/mutation_check.py`: 11 из 11 намеренных поломок пойманы (12-я — «стат полосы до сравнения» — неотличима: последняя строка каждой таблицы не полоса и обнуляет его).
- Тест поведения: история брифов (повтор, 20 штук, очистка), InsertStringInString, удаление
  токенов, GXT→1252, любимые станции, проекция карты (центр, половина зума, без притягивания к
  диску), AreaOnRadar (углы, обрезка у края, растяжение на экран), оверлей (режимы 1/2, фильтр,
  выключенные войны, HUD), путевая точка (coord blip, только метка, спрайт 41, снятие).

## Не проверено

- Unreal не собирался, игра не запускалась: страницы на экране, сценарии `pause-stats`,
  `pause-brief`, `pause-map` не прогонялись. Кадр оригинала для сравнения не снимался.
