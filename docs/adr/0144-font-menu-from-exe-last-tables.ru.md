# ADR 0144: CFont и меню по exe, плотные таблицы exe — из exe игрока

- **Статус:** предложено
- **Дата:** 2026-12-01
- **Группа:** совпадает с exe

## Контекст

Этап 1 `docs/plan-public-launch.ru.md`: в репозитории не должно остаться кода, адаптированного из
gta-reversed (у него нет лицензии), и таблиц, скопированных из exe. `tools/public_audit.py --tree`
показывал три находки: `Font.cpp` (ProcessString, PrintString, GetTextRect), `FrontendMenu.cpp`
(панорама карты, клики опций, два места отрисовки) и сам `public_audit.py` (строка его шаблона
Plugin-SDK). Кроме того, таблица ключей читов `kHashKeys` (`Cheat.cpp`, 92 слова из `0x8A5CC8`)
была скопирована из exe, но аудит её не видел: детектор считал только строки (порог 24), а 92
ключа по восемь в строке — 12 строк.

## Решение

- **CFont** (`0x7187C0..0x71A820`) переписан по инструкциям exe: разметка (`LayOut` =
  ProcessCurrentString), очередь строк (`QueueLine` = PrintString 0x719B40) с тенью и обводкой,
  буфер 460 байт со сбросом при переполнении, вывод глифов (`DrawGlyph` = PrintChar,
  `RenderFontBuffer`), ширины, GetTextRect, сеттеры. Новый оракул `font`
  (`tools/prepare_font_oracle.py`, `tests/font_comparison.cpp`, `SA_FONT_EXE`), заметка
  `docs/notes/font.ru.md`.
- **FrontendMenu**: панорама карты (AdditionalOptionInput 0x5773D0, страница карты), ввод меню
  (UserInput 0x57FD70: наведение, Enter, клик, Esc, повтор слайдеров, колесо, звук опций), места
  строк (DrawStandardMenus 0x5794A0) и курсор переписаны по exe под новым оракулом
  `frontend_input` (`tools/prepare_frontend_input_oracle.py`, `tests/frontend_input_comparison.cpp`,
  `SA_FRONTEND_INPUT_EXE`). Строка меню выбирается при отпускании кнопки мыши, как в exe:
  `MenuInputs::mouseLeftJustReleased`, хост заполняет его в `SaInterface.cpp`.
- **Таблицы.** Детектор таблиц `public_audit.py` считает теперь и значения: прогон литеральных
  строк — таблица, если в нём не меньше 24 строк **или** 64 чисел (строковые литералы не
  считаются). Это нашло, кроме ключей читов, ещё таблицы страниц статистики (`StatsDisplay.cpp`,
  `0x8CD8A0..0x8CDE08`), перевод групп пешеходов (`PopulationGroups.cpp`, `0x8D2540`) и таблицы
  облаков (`Sky.cpp`, `0x8D5370..0x8D5818`). Все четыре теперь читаются из exe игрока
  (`ExeTables.h`, загрузчики `LoadCheatKeys`, `LoadStatPages`, `LoadPopulationTranslation`,
  `LoadCloudTables`) с проверкой содержимого. Четыре находки детектора — не данные образа
  (классы блипов из таблицы переходов, синтетический хвост `gta_sa.set` в двух тестах, ключ
  оракула FX); они в `ALLOWED_TABLES` с причиной.
- **Плашка Plugin-SDK** ищется как отдельная строка комментария (`Plugin-SDK file`,
  `Plugin-SDK (…) header file`); упоминание в коде или тексте — не плашка. Так инструмент не
  находит сам себя, а варианты заголовка, которые раньше проходили, теперь находятся.

## Отвергнутые варианты

- Пропускать `tools/public_audit.py` по имени файла: тогда настоящая плашка, вставленная в
  инструмент, прошла бы незамеченной.
- Порог 32 числа: даёт 35 находок, из них около двадцати небольших массивов констант рядом с
  адресами (веса, смещения, по 32–63 числа). Их разбор — отдельная работа (см. «Не сделано»).
- Оставить ключи читов литералом в белом списке: это прямая копия данных образа.

## Измеренный результат

- Оракул `font`: 1000 шрифтов, 4971 вызов, 285 427 квадов — 0 расхождений (было: порт зависал на
  перенесённом теге с символом кнопки и рисовал квады в другом порядке из-за безразмерного буфера).
- `python tools/upstream_similarity.py Source/SaGameCore/Private/Font.cpp`: самый длинный общий
  структурный прогон 30 токенов (был 47, 19 % файла).
- Оракул `frontend_input`: 600 кейсов карты, 600 ввода, 400 мест строк — 0 расхождений (было 702 и
  523): у метки не было звука, строка выбиралась по нажатию, наведение проверялось нестрого,
  таймер повтора сбрасывался только на слайдерах, StretchX/Y округлялись в double, y строки по
  умолчанию 122 вместо 130. Намеренные поломки: меню 8 из 8, CFont 8 из 10.
- `upstream_similarity.py`: FrontendMenu.cpp — самый длинный прогон 28 токенов (был 43).
- `python tools/public_audit.py --tree`: 0 находок, код 0.

## Как вернуть поведение exe / выключить

Поведение и есть поведение exe. Без `gta_sa.exe` игрока ключи читов, страницы статистики,
перевод групп пешеходов и облака пусты, как и прочие таблицы ADR 0134.

## Где код

- `Source/SaGameCore/Private/Font.cpp`, `Source/SaGameCore/Public/Font.h`
- `Source/SaGameCore/Private/{Cheat,StatsDisplay,PopulationGroups,Sky}.cpp`, `ExeTables*.{h,cpp}`
- `tools/public_audit.py`, `tools/prepare_font_oracle.py`, `tests/font_comparison.cpp`
- Заметки: `docs/notes/font.ru.md`, `docs/notes/gta-reversed-provenance.ru.md`,
  `docs/notes/public-audit.ru.md`
