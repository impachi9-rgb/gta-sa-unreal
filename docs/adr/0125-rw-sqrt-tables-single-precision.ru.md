# ADR 0125: Таблицы обратного корня RenderWare строятся в одинарной точности x87

- **Статус:** принято
- **Дата:** 2026-11-30
- **Группа:** совпадает с exe

## Контекст

Баг 313: `fx_executable_comparison` расходился с exe на 1 ULP в 5 случаях из ~16 тыс. (emit 2,
sprites 3). Источник — `RwV3dNormalize` (0x7ED9B0) в `Fx_c::RotateVecIntoVec` (0x4A1660): на одном
и том же векторе exe давал `right.x = bf50ff98`, порт `bf50ff96`. Нормализация берёт обратный корень
из таблицы модуля векторов RenderWare, а таблицы порта (`ClothesBuilder.cpp`) отличались от exe.

Exe строит таблицу обратного корня как `FLD x; FSQRT; FDIVR double 1.0; FSTP float`
(0x7EE00E..0x7EE01A). Результат зависит от точности x87. Порт строил её как
`float(1.0 / sqrt(double x))`, то есть при 53 битах. Это допущение («таблицы строятся при
RwEngineOpen, до D3D») записано в `docs/notes/clothes.ru.md` и не было проверено. Оракулы clothes,
break_objects, use_gun, car_line_up и weapon_fx строили таблицы с FPCW 0x27F, а fx, ped_shadows,
plants и stencil_shadows — с 0x7F. Поэтому оракулы противоречили друг другу.

По exe:

- 0x7EDE90 — не «open» модуля, а конструктор плагина движка: его регистрирует RwEngineInit
  (0x7F3170) через 0x8084A0 в реестре 0x8E2298;
- конструкторы плагинов движка запускает RwEngineStart (0x7F2E70) через 0x8086E0, после вызова
  системы устройства с кодом 2 (rwDEVICESYSTEMSTART, 0x7F2AB0);
- обработчик rwDEVICESYSTEMSTART драйвера D3D9 (case 2 таблицы 0x7F6A1C → 0x7F669A) вызывает
  `IDirect3D9::CreateDevice` по 0x7F6781 с флагами 0x20/0x40/0x50 (| 4), без
  D3DCREATE_FPU_PRESERVE (0x7F6741..0x7F6757). Direct3D переводит x87 в одинарную точность.

Значит, таблицы строятся при PC=24: FSQRT и FDIVR округляются до float.

## Решение

- `SqrtTables` в `ClothesBuilder.cpp`: обратный корень `1.0f / std::sqrt(x)` в float (PC=24), как
  в exe. Отличается 1066 записей из 4096.
- Оракулы clothes, break_objects, use_gun, car_line_up и weapon_fx строят таблицы с FPCW 0x7F, как
  fx, ped_shadows, plants и stencil_shadows.

## Отвергнутые варианты

- Поставить оракулу fx FPCW 0x27F для таблиц, чтобы он сошёлся со старым портом. Отвергнуто:
  RwEngineStart вызывает конструктор после CreateDevice без FPU_PRESERVE, это видно в exe.
- Исправлять порядок операций в FX (подозрение на 69c21c87). Отвергнуто: `_rwV3dTransformVectors`
  порта совпал с exe на всех 24 996 вызовах генерации фикстуры, а `RotateVecIntoVec` разошёлся только
  после нормализации.

## Измеренный результат

- `fx_executable_comparison`: до — emit 2/1395 и sprites 3/310 расходятся, после — 0.
- Фикстуры clothes, use_gun, break_objects, car_line_up и weapon_fx пересобраны с FPCW 0x7F. Полный
  headless `ctest` (358 тестов): все проходят, кроме `save_game_executable_comparison` (падает и на
  main, чинится отдельно).
- Мутации `tests/mutations/rw_sqrt_tables.json`: прежняя формула для половины 1..2 таблицы ломает fx,
  clothes, use_gun, break_objects и weapon_fx; для половины 2..4 — clothes, use_gun, break_objects и
  weapon_fx (fx на неё не попадает). Индекс без округления fx ловит.
- В рантайме игры (чтение таблицы из памяти процесса) не проверено.

## Как вернуть поведение exe / выключить

Это поведение exe. Прежнее (53 бита) возвращается заменой формулы в `SqrtTables` на
`float(1.0 / sqrt(double))` и FPCW 0x27F в перечисленных оракулах.

## Где код

- Файлы: `Source/SaGameCore/Private/ClothesBuilder.cpp`, `tools/prepare_{clothes,break_objects,use_gun,car_line_up,weapon_fx}_oracle.py`
- Заметки: `docs/notes/fx.ru.md`, `docs/notes/clothes.ru.md`
