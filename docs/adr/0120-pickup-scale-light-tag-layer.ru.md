# ADR 0120: Размер и свет пикапов, альфа слоя тегов — как в exe

- **Статус:** предложено
- **Дата:** 2026-11-25
- **Группа:** совпадает с exe

## Контекст

Пользователь сравнил с оригиналом (баги 285–287). Кастет-пикап крупнее, «i» тусклее, теги Грув
уже нарисованы на новой игре. Что делает `gta_sa.exe` 1.0 US:

- `CPickups::DoPickUpEffects` (0x455C07..0x455CAC) масштабирует по боксу коллизии модели; у оружия
  это `CTempColModels::ms_colModelWeapon` (±0.25 м, 0x5BB808), если `WEAPONS.COL` не называет модель.
- `CObject::SetupLighting` (0x554FA0) + `CRenderer::SetupLightingForEntity` (0x553E40) освещают
  пикап как объект; RenderWare прибавляет prelight геометрии к свету.
- `CTagManager::RenderTagForPC` (0x49CE40) ставит `materials[1]` альфу `(a * a) / 255`.

## Решение

- `sa::PickupObjectScale` в ядре; хост берёт бокс из `collisionBounds` glb, `WEAPONS.COL` или
  бокса оружия.
- Непрозрачные части пикапа рисуются `M_GtaPedVertex` (уже в контенте) со светом на CPU по
  вершинам: свет объекта плюс prelight.
- Стример получил «ключевые» компоненты: расстановка с альфой слоя (тег) рисуется своим
  `UInstancedStaticMeshComponent`, у которого слот 1 — MID с `BaseColorFactor.a`.

## Отвергнутые варианты

- Новый материал мира с альфой слоя в per-instance custom data 1 — один компонент на модель, но
  нужен новый ассет в `Content/` (скрипт редактора в основном checkout и полная упаковка), а пакет
  ветки берёт приготовленный контент main. Тегов не больше 150, отдельный компонент на тег дёшев.
- Новый материал `M_GtaObject` (свет на пиксель + prelight) — тоже новый ассет; `M_GtaPedVertex`
  уже делает свет по вершинам, как D3D9-конвейер RenderWare.

## Измеренный результат

Масштаб кастета 4.9 → 1.84, «i» 2.78 → 2.2 (расчёт `sa::PickupObjectScale`, тест
`pickups_behavior`). Свет и теги в игре — см. кадры ветки в отчёте; производительность не мерилась.

## Как вернуть поведение exe / выключить

Это поведение exe; ключа нет.

## Где код

- `Source/SaGameCore/Private/Pickups.cpp` (`PickupObjectScale`), `Source/SaUnreal/Private/SaBootstrapPickups.cpp`,
  `Source/SaUnreal/Private/SaWeaponContent.cpp`, `Source/SaUnreal/Private/SaWorldStreamer.cpp`
  (`SetLayerAlpha`), `Source/SaUnreal/Private/SaBootstrapTags.cpp` (`DrawTags`)
- Заметки: `docs/notes/pickups.ru.md`, `docs/notes/story.ru.md` (CTagManager)
