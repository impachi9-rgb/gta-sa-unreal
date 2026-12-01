# ADR 0137: CClock переписан по exe и проверяется оракулом exe, а не сравнением с upstream

- **Статус:** предложено
- **Дата:** 2026-11-30
- **Группа:** совпадает с exe

## Контекст

`GameClock.*` был адаптирован из `Clock.cpp` gta-reversed и проверялся только
`clock_upstream_comparison`, то есть против самого upstream. Для публичного репозитория
адаптированный код нужно убрать (ADR 0136, `docs/notes/gta-reversed-provenance.ru.md`).

## Решение

Все девять функций CClock (0x52CD90..0x52D18F) переписаны по инструкциям. Новый оракул
`tools/prepare_clock_exe_oracle.py` гоняет их в Unicorn на 60 000 случайных состояний часов;
`tests/clock_exe_comparison.cpp` сравнивает все поля, результат и вызовы статистики дней.
`clock_upstream_comparison` и `tools/prepare_clock_oracle.py` удалены, плашка Plugin-SDK и раздел
NOTICES сняты. Что из upstream было не так, как в exe:

- Update сравнивает прошедшее время с длиной минуты со знаком (JG): тик «из будущего» ждёт;
  upstream сравнивал без знака и в этом случае двигал часы.
- GetGameClockMinutesUntil отдаёт 32 бита: команда скрипта (0x468298) пишет весь EAX; в порту было
  16 бит.
- `DaysPassed` (у upstream GetNumberOfDaysPassed) в exe нет и в порту не используется — удалён.
- `ClockControls::freeze` — тоже не из exe (у upstream NOTSA `gbFreezeTime`); оставлен как опция
  порта для `-SaFreezeClock`, в коде так и подписан.

## Отвергнутые варианты

- Оставить сравнение с upstream — оно доказывает совпадение с gta-reversed, а не с exe, и не
  заметило оба расхождения.

## Измеренный результат

60 000 из 60 000 случаев совпадают с exe. Намеренные поломки: поймано 7 из 7 (беззнаковое
сравнение, граница месяца, неделя, перенос часов, полночь в MinutesUntil, день недели после
Initialise, StoreClock).

## Как вернуть поведение exe / выключить

Это и есть поведение exe; `freeze` выключен по умолчанию.

## Где код

- Файлы: `Source/SaGameCore/{Public,Private}/GameClock.*`, `tools/prepare_clock_exe_oracle.py`,
  `tests/clock_exe_comparison.cpp`
- Заметка: `docs/notes/gta-reversed-provenance.ru.md`
