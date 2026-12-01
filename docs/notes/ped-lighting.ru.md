# Свет педа повершинно (EntityLighting, M_GtaPedVertex)

Ветка `agent/p4-leftovers`. Цвета света педа — порт из exe (`EntityLighting.*`:
`SetLightsWithTimeOfDayColour` 0x7354E0, `CRenderer::SetupLightingForEntity` 0x553E40,
`SetLightColoursForPedsCarsAndObjects` 0x735D90). До этой ветки шейдер `M_GtaPed` считал
освещение попиксельно по интерполированной нормали.

## Как в игре

На PC тело педа рисует D3D9-конвейер RpSkin RenderWare: вершинный шейдер скинит вершину и
освещает её (ambient + один направленный свет, поверхность ambient/diffuse 1, умножение на цвет
материала); выход COLOR0 растеризатор ограничивает [0, 1] и интерполирует по треугольнику,
пиксель — текстура × этот цвет. Поэтому на крупных треугольниках тела переходы света — линейные
по треугольнику, а не по нормали в каждом пикселе.

## Порт

- `sa::LightPedVertex(lights, normal, material)` — цвет вершины: `clamp(материал ×
  (ambient + directional × max(N·−at, 0)))`, нормаль нормализуется (как в прежнем попиксельном
  шейдере; есть ли нормализация в вершинном шейдере RW, по exe не проверено — шейдеры
  RenderWare D3D9 генерируются в рантайме).
- Хост (`SkinCjBody`): тело CJ скинится на CPU, нормаль вершины поворачивается матрицей педа в
  мировые оси, цвет пишется в вершинный цвет (байты игры) секции `ProceduralMesh`.
  `PedLights` — значения прошлого кадра (`UpdateWorldParameters` идёт после `UpdatePed`).
- Материал `/Game/SaMaterials/Peds/M_GtaPedVertex` (`tools/ue_ped_vertex_material.py`, Python
  commandlet): unlit, `текстура (в байтах игры) × вершинный цвет`, затем линейный туман как у
  мира. Без этого ассета (старый cooked-контент) хост берёт `M_GtaPed`.
- Цвет материала — 1 (как и раньше: `BaseColorFactor` у тела CJ не задаётся); если у одежды
  есть цвет материала RpMaterial, его надо передать в `LightPedVertex`.

## Проверка

- `entity_lighting_behavior`: вершина к свету — ambient + directional, от света — ambient,
  наполовину — `cos 45°`, умножение на цвет материала и ограничение 1.
- UE: `references/cj-vertex-light-0730-packaged.png` (07:30, направленный свет 0 — только
  ambient). Сравнение с оригиналом ещё не снято (компьютер был занят другой сессией).
