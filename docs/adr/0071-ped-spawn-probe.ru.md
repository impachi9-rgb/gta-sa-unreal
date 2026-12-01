# ADR 0071: Пробник точек появления педов и оракулы номеров и точки педа

- **Статус:** принято
- **Дата:** 2026-11-25
- **Группа:** инструменты

## Контекст

Баг 290 («педы кучками») нельзя было решить на глаз: нужно знать, где алгоритм exe вообще может
поставить педа в данной точке. `GeneratePedCreationCoors` (0x44E790) не имел оракула;
`CCustomCarPlateMgr` (баг 292) — тоже.

## Решение

- `tools/ped_spawn_probe.cpp` (`ped_spawn_probe <paths> x y heading min max minOff maxOff`):
  пешеходные узлы области рядом с точкой (плотность, ширина, выключенные) и распределение
  точек `sa::GeneratePedCreationCoors` по звеньям и сторонам при конусе камеры.
- `tools/prepare_ped_creation_coors_oracle.py`: функция exe над узлами, загруженными самим exe.
- `tools/prepare_car_plates_oracle.py`: таблица символов, текст номера, выбор задника.

## Отвергнутые варианты

- Кадры оригинала в каждой точке — дорого и не объясняет причину.

## Измеренный результат

В точке бага 290: 3000 попыток → 1850 точек, все на одном звене восточного тротуара
(`docs/notes/population-spawn.ru.md`).

## Как вернуть поведение exe / выключить

Инструменты, на игру не влияют.

## Где код

- `tools/ped_spawn_probe.cpp`, `tools/prepare_ped_creation_coors_oracle.py`,
  `tools/prepare_car_plates_oracle.py`, `tests/ped_creation_coors_comparison.cpp`,
  `tests/car_plates_comparison.cpp`
