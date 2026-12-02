# Окно подсказки CHud

Ветка `codex/help-box`, отдельный worktree от `main` (`5fb28ae`). Источник
поведения — инструкции `gta_sa.exe` 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
Эталонная установка и её `content` открывались только для чтения.
Оригинальные assets, exe, дизассемблерные листинги и fixtures в Git не входят.

## Адреса и состояние

| Функция / данные | Адрес |
| --- | --- |
| CHud::ReInitialise, начальные значения | `0x588880` |
| CHud::HelpMessageDisplayed | `0x588B50` |
| CHud::SetHelpMessage | `0x588BE0..0x588D3C` |
| CHud::SetHelpMessageStatUpdate | `0x588D40..0x588E29` |
| CHud::SetHelpMessageWithNumber | `0x588E30..0x588F4C` |
| CHud::DrawHelpText | `0x58B6E0..0x58C047` |
| Вызов звука внутри DrawHelpText | `0x58B81F` → `0x506EA0` |
| CMessages::StringCopy / StringCompare | `0x69DB70` / `0x69DBD0` |
| CMessages::InsertNumberInString / InsertPlayerControlKeysInString | `0x69DE90` / `0x69E160` |
| Инициализация 59 имён действий контроллера | `0x52D260` |
| CFont::GetNumberLines / PrintString / RenderFontBuffer | `0x71A5E0` / `0x71A700` / `0x719840` |
| CSprite2d::DrawBarChart | `0x728640` |
| CStats::GetStatValue | `0x558E40` |
| CPedGroupMembership::CountMembersExcludingLeader, STAT336 | `0x5F6AA0` |
| displayTime, permanent, statUpdate, maxStatValue | `0xBAA460`, `0xBAA464`, `0xBAA468`, `0xBAA46C` |
| statId, quick, state, fadeTimer, timer | `0xBAA470`, `0xBAA472`, `0xBAA474`, `0xBAA478`, `0xBAA47C` |
| toPrint / last / message, по 400 байтов | `0xBAA480` / `0xBAA610` / `0xBAA7A0` |
| Ширина / вертикальное смещение | `0x8D0934` / `0x8D0938` |

`HelpBox.h/.cpp` рядом с Hud содержат переносимое состояние и операции;
зависимости от Unreal, RenderWare и exe отсутствуют. Начальные значения:
пустые строки, состояние и таймеры 0, время 1 с, максимум статистики 1000,
ширина 200, вертикальное смещение 150. Ширина максимума статистики — **16 бит**.
Таймеры хранятся как 32-битные слова; сравнения выполняются как signed dword.

Сохранены текст, быстрый/постоянный режимы, число в тексте, статистика,
фазы 0 (нет окна), 1 (показ), 2 (появление), 3 (уход), 4 (замена),
переносы слов и `~n~`, цветовые токены, подписи `~k~~ACTION~`, фон и alpha.
DrawList получает фон, глифы и три прямоугольника полосы статистики.
Фактическое значение статистики и имя `STAT%03d` — входные данные от хоста.
Для STAT336 вместо CStats exe считает участников группы без лидера.

## Блокировки и звук

В начале обычного SetHelpMessage установка **целиком отклоняется**, если:

- ненулевой первый байт `m_BigMessage` стиля middle-smaller-higher (`0xBAAEC0`);
- ненулевой первый байт сообщения гаража (`0x96C014`);
- режим replay (`0xA43088`) равен **1**, то есть playback;
- cutscene RUNNING (`0xB5F851`) ненулевой.

В SetHelpMessageWithNumber и SetHelpMessageStatUpdate вместо RUNNING проверяется
cutscene PROCESSING (`0xB5F852`). Эта разница сохранена в HelpBoxBlockers.
При рисовании обычного окна дополнительно проверяется основное BigMessage
(`0xBAACC0`). Это не проверка replay. Статистическая ветка пропускается при
widescreen; обычная сдвигается вниз на `56 * 0.6` базовых единиц, если меню
не используется. RUNNING прерывает рисование после изменения фазы, до
продвижения таймера показа.

Звук не вызывается setter-ом. Ровно один `ReportFrontendAudioEvent(0x20, 0.f,
1.f)` формируется, когда DrawHelpText видит непустой `message`, отличный от
`last`, при исходном `state == 0`: после подготовки текста и расчёта времени
показа, перед проверками cutscene и блокировками рисования. Таким образом,
само отсутствие видимых глифов ещё не запрещает звук. Постоянный setter
сразу устанавливает state 1 и обе копии текста, поэтому этого события нет.
Замена в состояниях 1..4 запускает/перезапускает state 4 и timer 5 без звука.
Повторный вызов обычного непостоянного setter-а даже с тем же текстом снова
очищает last и сбрасывает state: при следующем DrawHelpText звук повторяется.

В хосте очередь забирает `FlushHelpBoxAudio` после DrawInterface; события
передаются существующему `FSaAudio::MenuEvents`. В логе есть строка
`HelpBox: ReportFrontendAudioEvent 0x20 (32).`.

## Сохранённые особенности exe

- Обычный setter сначала очищает все три буфера, затем выполняет сравнение.
  Установка пустой строки/null при активном состоянии может выйти раньше
  смены флагов; последующий DrawHelpText переводит пустое сообщение в state 0.
- StatUpdate также очищает строки перед сравнением и при ненулевом state
  возвращается, оставляя прежние флаги и statId. Это не исправлялось.
- У непустого источника StringCopy копирует максимум 399 байтов и NUL,
  **не обнуляя хвост**. InsertPlayerControlKeys затем обнуляет остаток своего
  результата. В сравнение оракула входят и байты после NUL.
- Появление при первом положительном fadeTimer сразу переходит в state 1
  с fadeTimer 0; порога 600 в этой ветке нет. При widescreen state 2 не
  продвигается и сохраняет начальную alpha 200.
- Уход завершается при fadeTimer <= 0, замена — строго при fadeTimer < 0.
  Таймер показа продвигается и в кадре перехода в state 0, если не было
  раннего выхода по cutscene.
- Время показа равно `GetNumberLines + 3` секунды. Измерение выполняется с
  имеющимся состоянием шрифта, до последующей установки масштаба окна.
  Quick начинает уход при timer > 3000, обычный режим — при timer > time*1000.
- Полоса: минимум 2 процента заполнения, минимум 3 единицы изменения,
  signed int8 для добавленного участка и его исходное переполнение.
  Левая граница выделения `max(current - added, x - 1)`. Уменьшение красное,
  увеличение зелёное; оставшаяся полоса — половинный серый. Координата Y
  самой полосы содержит исходную немасштабируемую часть `(155-offset)*0.6`.
- В WithNumber первые `~1~` получают переданное число, следующие — `-1`
  из остальных аргументов InsertNumberInString.
- Для `IS_THIS_HELP_MESSAGE_BEING_DISPLAYED` сравнивается `toPrint`, а не
  запрошенный текст; длина сравнения — длина запроса, поэтому префикс совпадает.

В общем Font уточнены порядок сложений GetHeight/GetTextRect и вычисление
UV глифов по инструкциям exe, без epsilon-подгонок. DrawCrossHairs не менялся.

## Подключение скриптов и хоста

Читы используют CHEAT1/CHEAT8 и quick=true. Пикапы передают Help,
HelpWithNumber, ClearHelp; `PickupFrame.helpMessageDisplayed` получает
реальное состояние окна. Субтитры остаются отдельным потоком сообщений.

| SCM | Ветка exe / действие |
| --- | --- |
| `03E5 PRINT_HELP` | `0x485601`, обычное окно |
| `03E6 CLEAR_HELP` | `0x48566A`, SetHelpMessage(nullptr, true, false, false) |
| `0512 PRINT_HELP_FOREVER` | `0x48CB6D`, постоянное окно |
| `0513 PRINT_HELP_FOREVER_WITH_NUMBER` | `0x48CBE2`, постоянное окно с числом |
| `08FE` | `0x476323`, HelpMessageDisplayed |
| `0989` | `0x478C53`, ширина окна, int → float |
| `09C1` | `0x479931`, флаг добавления следующего текста в previous briefs |
| `0A2A` | `0x479E75`, проверка конкретного отображаемого сообщения |
| `0A44` | `0x47A539`, displayNonMiniGameHelpMessages |

PRINT_HELP/FOREVER учитывают displayNonMiniGameHelpMessages,
isTextBlockOverride и miniGameInProgress. Оба сбрасывают флаг следующего
brief в true даже при фильтрации. В WithNumber такого сброса нет.
`0511 PRINT_HELP_WITH_NUMBER` — **default/unhandled** в этой сборке exe
(`0x48CC3D`); выдуманный обработчик для него не добавлялся.

## Границы и явные отличия

- Хост передаёт актуальные cutscene RUNNING/PROCESSING. Полные гаражные
  сообщения, replay и BigMessage пока не реализованы другими подсистемами;
  их входы доступны, но реальных производителей этих флагов пока нет.
- Вычисления окна статистики перенесены. Значение статистики хост читает
  в каждом кадре рисования, как exe (`0x58BD7B`: `CStats::GetStatValue`, для
  STAT336 — `CountMembersExcludingLeader` группы игрока): `HelpStatValueOf` в
  `SaInterface`, `HelpBoxStatValue` в `SaBootstrapStats.cpp`. До бага 327
  значение обновлялось только в `ApplyPlayerStats`, и окно могло рисовать
  устаревшее значение (например, после `IncrementPlayerStat` вызов
  `DisplayScriptStatUpdateMessage` ставил statId уже после обновления; STAT336
  читался как обычная статистика). Имя берётся из GXT. Скриптовые
  `0623..0626` и команды статистики магазинов вызывают
  `CStats::DisplayScriptStatUpdateMessage` (0x55B980) через хост (раньше —
  диагностика «не портировано»).
- Имена действий и алгоритм вставки `~k~` проверены по exe. Текст подписи
  клавиши — служба хоста: используются фактические фиксированные привязки
  текущего хоста (включая LEFT SHIFT для прыжка). Настраиваемые привязки
  оригинального CControllerConfigManager/joypad сюда не перенесены.
  Для действия без привязки выводится UNBOUND и warning в лог.
- AddToPreviousBriefArray представлен callback-событием. Скриптовые флаги
  и точка вызова сохранены, но существующий экран меню Brief и его история
  не реализованы. Хост пишет об этом Verbose; история не выдаётся за готовую.
- Некорректные расширения текста за пределы 399 байтов ограничиваются
  размером переносимого буфера. Переполнение исходного стекового буфера,
  повреждённые/незакрытые font-токены и японский специальный шрифт не входят
  в проверенную область. Исходные корректные 8-bit GXT строки поддерживаются.
- Сравнение рисования проверяет геометрию, цвет, текстуру и UV команд
  CSprite2d, а не внутренний RenderWare буфер/порядок обхода его треугольников:
  у прямоугольников нормализован порядок двух Y-границ. x87 PC=24 и порядок
  арифметических операций сохранены; побитное сравнение не имеет допусков.
- Хост использует существующий offscreen Canvas и данные american.gxt.
  В установленном US-контенте CHEAT1 — **Cheat activated**. Русская фраза
  «Чит активирован» не подставлялась: русской локализации в этом content нет.
- В offscreen-захватах обнаружено мерцание верхней части HUD: соседние
  кадры иногда не показывают также часы, деньги, здоровье и значок оружия.
  Диагностика подсказки в таких запусках показывает state 1, fadeTimer 600,
  ненулевую alpha и корректные команды DrawList. Причина после отправки
  примитивов в Canvas не установлена; стабильное отображение во всех
  offscreen-кадрах не подтверждено. Никаких обходов или изменения фаз ради
  снимка не добавлялось. Геометрию можно увидеть через
  `-LogCmds="LogSaInterface VeryVerbose"`, состояние — через Verbose.

## Проверка

`help_box_executable_comparison` запускает настоящий SetHelpMessage,
WithNumber, StatUpdate, DrawHelpText, CFont (включая разметку/буфер глифов),
DrawBarChart и счётчик участников группы под Unicorn 2.1.4. Подменены только
внешние границы: получение GXT/значения статистики/игрока/подписей клавиш,
приём аудиособытий, brief-событий и отправка графических примитивов.
Таблица цветов и имена действий инициализируются родными конструкторами.
Общий вход CFont — синтетическая таблица разных ширин символов 10..30,
space 10, unproportional 30; оригинальные шрифтовые assets тесту не нужны.

Проверено 360 последовательностей: **1 260 setter-ов, 300 прямых изменений
запрошенного текста и 6 480 кадров**, все поля состояния/400-байтные буферы,
события звука/brief и список рисования побитно совпадают. Есть короткие и
длинные сообщения, переносы, цвет, quick/permanent, число, `~k~`, статистика
обоих знаков и STAT336, null/пустая строка, блокировки, cutscene/widescreen,
разные ширины/вертикальные смещения, пять размеров экрана от 640×448 до
1920×1080, включая 1365×767. Identity JSON содержит хеш exe, fixture,
проверенные хеши карты имён и версию Unicorn.

Команды проверки (из worktree):

```powershell
cmake -S . -B build/help-core `
  '-DSA_HELP_BOX_EXE=%SA_GAME_DIR%/gta_sa.exe' `
  '-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed'
cmake --build build/help-core --config Release --target help_box_behavior interface_behavior script_vm_behavior -j 3
ctest --test-dir build/help-core -C Release -R '^(help_box_behavior|help_box_executable_comparison|interface_behavior|script_vm_behavior)$' --output-on-failure
```

Все четыре теста проходят. Отдельная конфигурация с пустым SA_HELP_BOX_EXE
проверена: comparison помечен Skipped и не требует exe/Python/Unicorn.
Собрана игровая UE-цель `SaUnreal Win64 Development` в UE 5.8, MSVC 14.44.
Полный ctest, cook/упаковка и запуски с видимым окном не выполнялись.

Запуск итогового бинарника без окна использует уже имевшийся cooked content
через локальные ссылки на читаемый content, отдельный каталог Saved и параметры:

```text
-RenderOffscreen -unattended -NoSplash -ResX=1280 -ResY=720 -SaPed -SaNoScripts
-SaContentRoot="%SA_GAME_DIR%/content"
-SaCheat=HESOYAM -SaCheatAt=18 -SaBootstrapCapture
-SaBootstrapSmokeSeconds=20 -SaCaptureName=help-box-final
```

Локальные результаты (игровые assets/снимок не коммитятся):
`build/help-capture/Windows/SaUnreal/Saved/Screenshots/help-box-final.png`,
`build/help-capture/help-box-final.log` (с VeryVerbose).
Повтор без подробных логов с `-SaCaptureName=help-box-check -SaCaptureBurst=3`:
`build/help-capture/Windows/SaUnreal/Saved/Screenshots/help-box-check_burst_02.png`,
`build/help-capture/help-box-check.log`. Оба указанных снимка показывают
CHEAT1 в левом верхнем углу, оба лога — событие звука 0x20.
`help-box-check.png` и `help-box-check_burst_00.png` имеют описанное выше
мерцание; успешный кадр не считается доказательством стабильности Canvas.

## Карта имён и атрибуция

gta-reversed `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` использован для
имён/адресов; его DrawHelpText — native-call stub. Алгоритм получен из exe.
CFont с ADR 0144 переписан по exe под собственным оракулом `font`
(docs/notes/font.ru.md) и плашки Plugin-SDK больше не несёт; адаптированного
кода gta-reversed в этих файлах нет (docs/notes/gta-reversed-provenance.ru.md).

| Файл `source/game_sa/` | SHA-256 |
| --- | --- |
| Hud.cpp | `56bd6d4a917290b1a385e3103c800b1991948a342b923213e19fab625458522d` |
| Hud.h | `79281d4af6081a87676aa178f11fb77ed5003c1aa0a6a09965b8767e1a9209fa` |
| Font.cpp | `9939fe4afdeaa1976a1d0427d199289ff028939057d689fb18260815ade1fb49` |
| FontSpecifiers.h | `a95739de95caa9a60177f5ffc467c458213f1342b71ccf060907cee0d95fe43a` |
| Messages.cpp | `f35614fb89bc0dea6a5a14cacce952b1a22ae3ebf79cad1dbd298f76cb9433a5` |
| ControllerConfigManager.cpp | `1b3d3e875e977c8934e138e7896143e4a65c81f361aa188f037beaa10efb863e` |
| Scripts/Commands/TextCommands.cpp | `1692a73845d8408aabd8cfecc296a11bcb991930edb1eb855353ceb5844a37b3` |
| Sprite2d.cpp | `9ede49e2a3c296d75780857f40ab2a79bf2197fc9fc3f21c9472e6aa36abb1bd` |

## Поля бокса и SilentPatch (баг 126)

Кадры оригинала (`capture_original.ps1`, флаг `help`, `tools/measure_help_box.py`): с
SilentPatchSA (стоит в эталонной установке `%SA_ORIGINAL_DIR%`) при 2560×1440 поля
вокруг текста — 4 единицы 640×448 (16 px по x, ≈13 по y), без него exe рисует
`CFont::GetTextRect` (0x71A620) ±4 и обводку `CMenuManager::DrawWindow` ±1 в пикселях экрана
(800×600: бокс 30.4…233.6 при тексте с x = 34). Порт повторяет exe: текст на тех же пикселях, бокс
на 1280×720 — 31.5…232.5 × 25…50.4 против 30…234 × 24…52 у оригинала с SilentPatch. Разница —
исправление SilentPatch, а не поведение exe.

Решение пользователя (2026-11-17): поведение SilentPatch — по умолчанию (отклонение), ключ
`-SaExeTextPadding` — как exe. `TextRectPaddingScalingFixes` (`_refs\SilentPatch` 74976544) перед
каждым `CFont::GetTextRect` заменяет константу 4 (0x858B90) в пяти местах из шести: по x 0x71A653,
0x71A66B, 0x71A69D, 0x71A6AB на `4 · (MaximumWidth · 1/640)`, по y 0x71A6BF, 0x71A6EC на
`4 · (MaximumHeight · 1/448)` (множители 0x859520/0x859524); левый край текста по правому краю
(0x71A68B) остаётся 4. Порт: `Font::SetSilentPatchPadding` (`Font.cpp`), хост — `SaInterface.cpp`.
Действует на все фоны текста `CFont` (подсказка и прочие). Проверка: `interface_behavior`
(1280×896: 4 → 8 по обеим осям, правый край — 4). Кадром не сверено.

## Окно изменения статистики (баг 327)

Жалоба: «Fat» слева, длинная светло-серая полоса с тонкой красной чертой у
левого края заполнения и «_» справа в тёмном боксе. Сверка с exe
(`0x58BC20..0x58C020`, `CSprite2d::DrawBarChart` 0x728640) — все величины порта
совпадают с exe:

- имя `STAT%03d` в (34, 28 + (150 - off)·0.6) единиц 640×448, масштаб шрифта
  0.52 × 1.1, стиль subtitles, фон (0, 0, 0, alpha), цвет HUD 4 (светло-серый);
  перенос — `x + 75` единиц, где x = ширина имени + 34 + 10 единиц;
- полоса в (x, Y(28) + (155 - off)·0.6) — вторая часть **без** масштаба экрана,
  ширина `ftol(62 · W/640)`, высота `ftol(12 · H/448)`;
- заполнение `max(value · (1/max) · 100, 2)` процентов ширины, цвет HUD 4, остаток —
  тот же цвет с каналами /2 (`ftol(c · 0.5)`);
- участок изменения: `ftol(max((1/max) · diff · 100, 3))` — это **пиксели**, не
  проценты ширины (DrawBarChart вычитает его прямо из правого края заполнения);
  при 2560×1440 полоса 248 px, а изменение 25 из 1000 — 3 px, отсюда «тонкая
  черта». Цвет: HUD 1 (зелёный) для «+», HUD 0 (красный) для «-»;
- знак — `'+'` (0x2B) или `'-'` (0x2D) (`0x588E15`: `lea edx,[edx+edx+0x2B]`),
  печатается в x + 65 единиц тем же шрифтом. Другого символа exe не печатает;
  на снимке пользователя черта ниже середины букв «Fat», но не на линии шрифта —
  по-видимому, это и есть дефис шрифта subtitles (кадром оригинала не сверено).

Арифметику полосы проверяет существующий оракул `help_box_executable_comparison`
(все прямоугольники DrawBarChart побитно, включая STAT336). Исправлено только
устаревшее значение статистики (см. выше). Если окно по-прежнему не похоже на
оригинал, отличие не в формулах exe: нужен кадр оригинала — группа `bug 327` в
`tools/original_frames_shots.txt` (флаг `stat=21,0,25` у FrameCapture.asi вызывает
`CHud::SetHelpMessageStatUpdate`), порт — сценарий `stat-box-327`
(`-SaStatMessage=21:-:25:11`). Возможное отличие — исправление плагина
эталонной установки (как поля бокса в разделе выше); SilentPatch и
WidescreenFixesPack из `_refs` этот код не трогают (проверено поиском).
