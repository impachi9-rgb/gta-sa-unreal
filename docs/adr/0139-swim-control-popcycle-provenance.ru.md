# ADR 0139: ProcessControlInput пловца под оракулом exe; PopCycle — карта имён

- **Статус:** предложено
- **Дата:** 2026-12-01
- **Группа:** совпадает с exe

## Контекст

Продолжение ADR 0136–0138 (`docs/notes/gta-reversed-provenance.ru.md`). CTaskSimpleSwim::
ProcessControlInput (0x688A90) был переводом upstream и не проверялся ни одним оракулом
(ped_swim его не вызывал). PopCycle/PopulationGroups были заявлены в NOTICES как адаптированные.

## Решение

- Новый оракул `swim_control`: функция exe с настоящими CPad, ControlButtonSprint,
  HandleSprintEnergy и GetFatAndMuscleModifier, 20 000 случаев управления мышью; порт сравнивается
  через `sa::SwimControlInput`. Исправлено по инструкциям: угол меньше -π получает +2π (у upstream
  `2π - aim - current`), брасс поворачивает торс на величину ошибки курса (у upstream — на |stick x|),
  ошибка курса под водой берётся из неокруглённого FPATAN, `_CIasin` — FPATAN(x, FSQRT((1+x)(1-x)))
  при PC=24, затухание углов — binary64 pow CRT (`MulPow`).
- PopCycle*/PopulationGroups*: `upstream_similarity.py` общего кода не находит, оракулы popcycle и
  population проходят — это карта имён; плашки Plugin-SDK сняты, NOTICES переписан.
- FrontendMenu: выбор подсказки переписан по 0x57E240; оракула для него нет (записано в заметке).

## Отвергнутые варианты

- Переписывать PopCycle «на всякий случай» — нечего менять: общего кода нет, оракулы уже есть.

## Измеренный результат

swim_control: было 13 781 из 20 000, стало 20 000 из 20 000; намеренные поломки — 7 из 7.
popcycle: поломка выбора наибольшей группы поймана, граница шанса дилера — нет.
FrontendMenu: две поломки подсказки frontend_menu не заметил (функция им не вызывается).

## Как вернуть поведение exe / выключить

Совпадает с exe. Не портированы: взгляд назад и управление с пэда у пловца.

## Где код

- Файлы: `Source/SaGameCore/Private/PedSwim.cpp`, `Public/PedJump.h` (`SwimControlInput`),
  `tools/prepare_swim_control_oracle.py`, `tests/swim_control_comparison.cpp`,
  `Source/SaGameCore/Private/FrontendMenu.cpp`, `THIRD_PARTY_NOTICES.md`
- Заметка: `docs/notes/gta-reversed-provenance.ru.md`
