# ADR 0200: миграции материалов мира обходят весь реестр, а не grove-манифест

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** инструменты

## Контекст

Баг 344 (регресс бага 183): у башен Уоттс (`wattspark1_LAe2`, флаги IDE 0) дальний решётчатый конус
рисуется поверх ближнего. Исправление 183 (4fcd6d6, 2026-11-24) ввело родителя
`M_GtaWorld_AlphaTestOpaque` (альфа-тест 140/255 с глубиной, как `CRenderer::RenderEverythingBarRoads`
0x553AA0 рисует непрозрачные списки вне интерьеров). Правило применяют импортёр
(`ue_world_import.py`, для новых импортов) и `ue_world_blend_modes.py` (миграция уже импортированного
`Content/`). Но скрипт обходил только grove-пробу (`references/grove-world.json`,
`world-import-result.json` с устаревшими путями `M17563_323fe7…`), а `Content/` основной копии — полный
импорт карты от 2026-11-10 (пути `M17563_bc28c9…`). Поэтому миграция ничего в нём не меняла, родителя
`M_GtaWorld_AlphaTestOpaque` в `Content/` не было вовсе, `wattsstax1_LAe`/`wattsstax4_LAe` остались
на translucent `M_GtaWorld_Alpha` без записи глубины. Сценарий `watts-towers-lattice-183` проверял
только тени и проходил.

## Решение

- `ue_world_blend_modes.py` обходит каждую модель `Content/World/WorldRegistry.txt` и берёт флаги IDE
  из корневого узла её glb в конвертированном контенте (`SA_CONTENT_ROOT`), как
  `ue_world_vertex_alpha.py`; правило `apply()` не менялось. Дайджесты кэша импорта обновляются в
  тех файлах результатов, что есть (`world-import-result.json`, `full-world-import-result.json`).
- `FSaWorldStreamer::CreateModel` один раз за прогон пишет предупреждение `Opaque-list alpha:`, если
  модель не draw-last, не additive и не noZBufferWrite загрузилась с translucent `M_GtaWorld_Alpha`.
  Сценарии `watts-towers-lattice-183` и новый `watts-towers-lattice-344` (камера пользователя)
  запрещают эту строку: такой `Content/` теперь виден в логе, а не только на кадре.

## Отвергнутые варианты

- Шаг `ue_world_blend_modes.py` в `tools/setup_content.ps1`: импортёр уже применяет правило к каждой
  модели свежего импорта, шаг лишь грузил бы 14 000 мешей впустую.
- Исправлять порядок в хосте (сортировка, перевод материала на лету): материал — свойство ассета,
  правило уже есть в скрипте; хост только сообщает о несоответствии.

## Измеренный результат

Скрипт по новому пути на `Content/` основной копии не запускался (см. заметку
`docs/notes/world-render-bugs.ru.md`, «Баг 344»): кадра «после» нет.

## Как вернуть поведение exe / выключить

Поведение exe — альфа-тест с глубиной — и есть цель. Предупреждение не выключается; оно ничего не
меняет в отрисовке.

## Где код

- Файлы: `tools/ue_world_blend_modes.py`, `Source/SaUnreal/Private/SaWorldStreamer.cpp`
  (`CheckOpaqueListAlpha`), `tools/scenarios.json`
- Заметка `docs/notes/world-render-bugs.ru.md`, «Баг 344»
