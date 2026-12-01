# Текст и спрайты скриптов (CTheScripts::IntroTextLines / IntroRectangles), аркады (баг 306)

Ветка `claude/jovial-lewin-67aea8`. Источник — дизассемблер `gta_sa.exe` 1.0 US.

## Почему аркада замирала

Игровой автомат — мозг объекта `arcade.scm` (модели `CJ_COIN_OP*`, `SWANK_CONSOLE`, `SNESISH`,
`LOW_CONSOLE`). По кнопке входа он выключает управление (`SET_PLAYER_CONTROL 0`), затемняет экран и
пишет тип игры в `$708`; поток MAIN (main.scm 0xEEF1) запускает миссию 3…6: `NONE` (LD_NONE),
`DUAL` (LD_SPAC), `SHTR` (LD_SHTR), `GRAV` (LD_GRAV). Эти миссии рисуют всё спрайтами и текстом
скрипта, и в ядре не было 11 их команд: 0341, 0345, 0348, 03E4, 045A, 045B, 05A5, 0656, 074B, 081C,
0937. На первой же непортированной команде VM останавливает скрипт («unported command») — миссия
стоит с выключенным управлением и затемнением, выйти можно только новой игрой. Кроме того, хост не
рисовал ни спрайты, ни текст скриптов (`DrawSprite`/`DisplayText` были заглушками), а
GET_POSITION_OF_ANALOGUE_STICKS отдавал нули.

## Что перенесено

### Ядро (`ScriptDrawing.h/.cpp`, `ScriptCommandsDrawing.cpp`, `ScriptVm::drawing`)

- Состояние CTheScripts: `IntroTextLines` (0xA913E8, 96 × 0x44, счётчик 0xA44B68), `IntroRectangles`
  (0xA92D68, 128 × 0x3C, счётчик 0xA44B5C), `ScriptSprites` (0xA94B68, 128 слотов словаря
  «script»). Значения по умолчанию — как пишут `CTheScripts::Process` (0x46A0A0…0x46A185) и `Init`
  (0x4691A2). Очистка кадра (0x46A07C) — только пока USE_TEXT_COMMANDS не 0, как в exe; иначе
  прямоугольники остаются и рисуются каждый кадр.
- Команды (адреса обработчиков в комментариях): DISPLAY_TEXT 033E, DISPLAY_TEXT_WITH_NUMBER 045A,
  DISPLAY_TEXT_WITH_2_NUMBERS 045B, стили 033F 0340 0341 0342 0343 0344 0345 0348 0349 03E0 03E4 060D
  081C, DRAW_SPRITE 038D, DRAW_RECT 038E, DRAW_SPRITE_WITH_ROTATION 074B, DRAW_WINDOW 0937,
  SET_SPRITES_DRAW_BEFORE_FADE 03E3, LOAD_SPRITE 038F, LOAD_TEXTURE_DICTIONARY 0390 (запись 13 в
  очистке миссии), REMOVE_TEXTURE_DICTIONARY 0391 (`RemoveScriptTextureDictionary` 0x465A40, тип 13
  в `CMissionCleanup::Process` 0x468C91), DO_2D_RECTANGLES_COLLIDE 05A5, LIMIT_ANGLE 0656. Старые
  заглушки `ScriptText::DisplayText/SetText*` и `ScriptShopScripts::DrawSprite/...` удалены:
  команды пишут в состояние ядра. Регистрация — отдельным блоком `RegisterScriptDrawingCommands`
  последней (перекрывает старые стили из `ScriptCommandsCharacters.cpp`).
- Пиксели считаются при выполнении команды из размера экрана (`RsGlobal.maximumWidth/Height`,
  `ScriptVm::screen`, хост обновляет его каждый кадр), как в exe; арифметика float (x87 PC=24).
- `CTheScripts::DrawScriptSpritesAndRectangles` (0x464980): `SpriteAndRectangleCalls` — CRect в
  порядке exe, поворот спрайта (sin в float, остальное через стек), тип 2 — `DrawMenuWindow` с
  CRGBA(0,0,0,190). `CHud::DrawScriptText` (0x58C080): `TextCalls` — масштаб, ориентация (правое
  выравнивание важнее центра), перенос, тень/контур, позиция `W − W/640·(640 − x)`; затем
  `InsertNumberInString` и `InsertPlayerControlKeysInString` (через HelpBox хоста).

### Хост

- `SaInterface.cpp`: `DrawScriptText(1)` после меню скриптов (CHud::Draw 0x58FCE4) и
  `DrawScriptText(0)` после названия района (CHud::DrawAfterFade 0x58D552), оба — если
  `m_BigMessage[0]` пуст. Спрайты — id `kScriptSpriteFirst + слот`, текстура
  `ui/script/<словарь>/<имя>.png`; отсутствующая рисуется без текстуры (как пустой CSprite2d) с
  предупреждением.
- `SaBootstrapBrains.cpp`: GET_POSITION_OF_ANALOGUE_STICKS — стики `CPad::NewState` площадки 0
  (и при выключенном управлении).
- `SaScriptWorld.cpp`: строка `Script drawing: N rectangles (M sprites) and K text lines, dictionary
  D` при появлении рисования скрипта и `Script drawing: none` при его конце.

## Что не перенесено

- Тип прямоугольника 1 (`CMenuManager::DrawWindowedText`): ни одна портированная команда его не
  создаёт.
- Запись за концом массивов (>96 строк или >128 прямоугольников за кадр): exe пишет в соседнюю
  память, порт — в пустую запись (`overflowWrites`).
- Ключ GXT из 8 символов без нуля: exe читает его дальше в поля чисел; порт берёт 8 символов.
- Площадка 1 (второй игрок) — нули, как и раньше для кнопок.
- Звук, рекорды аркад (статы), `SHUT_ALL_CHARS_UP` — как было в ядре/хосте; не проверялось здесь.

## Проверки

- `script_drawing_behavior` (headless): стили, числа, очистка кадра по USE_TEXT_COMMANDS 1/2,
  углы спрайтов при 1280×896, поворот на 90°, окна (DUMMY без заголовка), выбор прохода по
  before-fade, отрисовка спрайта с uv (0,0) сверху слева, LIMIT_ANGLE, столкновение прямоугольников
  (касание, NaN), переполнение.
- `script_drawing_executable_comparison` (`SA_SCRIPT_DRAWING_EXE`,
  `tools/prepare_script_drawing_oracle.py`): случайные скрипты из этих команд на случайном размере
  экрана идут через настоящие `CTheScripts::Process` и обработчики команд, затем
  `CHud::DrawScriptText(1)` и `(0)` с настоящим `DrawScriptSpritesAndRectangles`; примитивы рисования
  и сеттеры CFont перехвачены и записаны. 600 сценариев, 3600 кадров, 113 821 вызов — совпадают
  (строки, прямоугольники, локальные переменные и флаг условия, вызовы). `_stricmp` заменён на
  сравнение локали «C» (CRT читает локаль из данных потока).
- Мутации: `>=` в LIMIT_ANGLE, cos в float до умножения, number2 0 вместо −1, `r.style` в очистке
  кадра, `gxt1.fill` вместо `gxt1[0]`, `<=` в двух проверках столкновения — пойманы 7 из 7; ещё одна
  (перестановка умножения на 0.5) эквивалентна и не меняет результат.
- Сценарий `arcade-space-monkey-306`: запуск миссии 4 (`-SaLaunchMission=4@180000`), ожидает строку
  рисования со спрайтами словаря `ld_spac`, затем в титульном меню игры (сетка 2×2, `lvar 100`)
  D (вправо, кнопка 11 / стик > 100) и «крест» (кнопка 16: пробел пешком, W на велосипеде, на
  котором CJ остаётся после INTRO) выбирают выход (0x31EDE: SET_PLAYER_CONTROL
  1, затемнение, конец `DUAL`) и `Script drawing: none`. F (кнопка 15) выходит только из идущей
  игры (0x323E1), в меню он ничего не делает.
  Прогон на пакете ветки (`build\package-branch6`, be5c1267): прошёл — 11 прямоугольников (10
  спрайтов) и 5 строк в первом кадре, выход через меню, `dual ends`, `Script drawing: none`.
  Кадры не снимались и с оригиналом не сравнивались: видно ли игру правильно, не проверено.
