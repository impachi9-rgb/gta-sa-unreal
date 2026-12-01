# ADR 0140: плашка Plugin-SDK — только там, где остался код gta-reversed

- **Статус:** предложено
- **Дата:** 2026-12-01
- **Группа:** инструменты

## Контекст

Плашка Plugin-SDK стояла в 291 файле по привычке, в том числе в портах по exe, где gta-reversed
был только картой имён. Для публичного репозитория (этап 1 `docs/plan-public-launch.ru.md`) она
должна отмечать ровно тот код, который адаптирован из upstream.

## Решение

Плашка снята с 259 файлов, у которых в `docs/notes/gta-reversed-provenance.ru.md` вердикт (a) или
(a-data) или которые переписаны по exe под оракулом. Осталась в 22 файлах с адаптированным кодом:
аудиоядро, `AudioWeather`, `AudioEngine`, `AudioData`/`AudioDecoder`, `TimeCycle`, `Font.cpp`,
`FrontendMenu.cpp`. `THIRD_PARTY_NOTICES.md` говорит это в начале и больше не обещает плашку в
остальных разделах. Попутно подсказка меню стала `sa::ui::ChooseMenuHelperText` под новым оракулом
`menu_helper` (CMenuManager::DisplayHelperText 0x57E240).

## Отвергнутые варианты

- Оставить плашку везде «на всякий случай» — она утверждает происхождение, которого у файла нет.
- Снять везде — в 22 файлах адаптированный код ещё есть.

## Измеренный результат

`tools/public_audit.py --tree --category third-party`: было 284 находки, стало 23 (22 файла с
адаптированным кодом и сам `public_audit.py`, где записана искомая строка). menu_helper:
5 000 из 5 000, намеренные поломки — 5 из 5.

## Как вернуть поведение exe / выключить

Не относится. Когда сессия перепишет файл из списка, она снимает с него плашку и раздел «adapt».

## Где код

- Файлы: 259 файлов `Source/SaGameCore`, `THIRD_PARTY_NOTICES.md`,
  `tools/prepare_menu_helper_oracle.py`, `tests/menu_helper_comparison.cpp`
- Заметка: `docs/notes/gta-reversed-provenance.ru.md`
