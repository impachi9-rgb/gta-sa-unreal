# ADR 0040: Лёгкий рендер: forward + MSAA 4x, без Lumen, VSM, RT, Nanite и размытия

- **Статус:** заменено ADR 0159 в части forward + MSAA (рендер только deferred); отказ от Lumen, VSM, RT, Nanite и размытия в силе
- **Дата:** 2026-11-08
- **Группа:** оптимизация

## Контекст

Картинка exe — RenderWare: запечённые цвета вершин, туман, без динамического GI. Все материалы
сцены порта unlit (`MSM_UNLIT`), поэтому солнце, CSM/VSM, SSAO, SSR и Lumen ничего бы не изменили
без переделки материалов (`docs/notes/ue-graphics.ru.md`). Отложенный рендер лишил бы MSAA.

## Решение

`Config/DefaultEngine.ini`: `r.ForwardShading=True`, без динамического GI и отражений
(`r.DynamicGlobalIlluminationMethod=0`, `r.ReflectionMethod=0`), без distance fields, ray tracing,
Nanite (`r.Nanite.ProjectEnabled=False`), VSM, размытия движения; `r.MSAACount=4`,
`r.ScreenPercentage=100`. Nanite выключен и на всех 14 010 мешах мира — это было исправление
картинки: при выключенном в проекте Nanite UE рисовал упрощённые «запасные» сетки (у
laeJeffers04 340 из 426 треугольников, ступени слились в склон).

## Отвергнутые варианты

- Освещённый путь или Lumen — оценка «+1…4 мс, нужно мерить», не принято.
- Отложенный рендер — без MSAA. Nanite — ADR 0085.

## Измеренный результат

Стоимость MSAA (Glen Park, 60 с, D3D12; `docs/notes/frame-physics-pools.ru.md`), мс:

| Режим | GPU | Кадр |
|---|---|---|
| 8x | 0,95 | 3,19 |
| 4x | 0,77 | 3,07 |
| 2x | 0,69 | 3,37 |
| выкл | 0,67 | 3,39 |
| FXAA | 0,68 | 3,16 |

4x стоит ~0,1 мс GPU против выключенного; кадр упирается в процессор, режим на FPS не влияет. Картинки
режимов не сравнивались. Выигрыш от отказа Nanite по скорости не измерялся.

## Как вернуть поведение exe / выключить

Сглаживание — меню игры и F10; forward shading меняется только с перепеканием.

## Где код

- `Config/DefaultEngine.ini`, `tools/ue_world_disable_nanite.py`, `tools/ue_world_import.py`
- Коммиты: `f5c32e82` (профиль), `2916773a` (Nanite на мешах мира)
