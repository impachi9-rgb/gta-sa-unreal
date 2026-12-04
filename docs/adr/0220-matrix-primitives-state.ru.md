# ADR 0220: ADR: Portable state и сервис освобождения для CMatrix

- **Статус:** предложено
- **Дата:** 2026-12-04
- **Группа:** архитектура

## Контекст

Issue #137 переносит десять примитивов CMatrix. EXE хранит RwMatrix в первых 64 байтах,
а затем указатель и owner. `sa::Matrix` уже хранит четыре вектора без RW-layout.
`CopyOnlyMatrix` копирует также служебные слова, `UpdateMatrix` — только векторы.

## Решение

`MatrixPayload` содержит существующий `sa::Matrix` и четыре opaque metadata-слова.
`AttachedMatrix` добавляет optional uint32 handle и uint32 owner: EXE проверяет целое
слово, поэтому owner не сужен до bool. Detach вызывает переданный release до очистки
handle и не меняет owner. UpdateRwMatrix переносит проверенную маску RW-update в core.
Новый oracle выполняет десять функций и сам RW-update; только destroy заменён
наблюдаемым сервисом. Fixture создаётся через `sa_add_oracle` на этапе build.

## Отвергнутые варианты

- Копирование layout и 32-битных указателей EXE — не подходит для portable x64 core.
- Только `sa::Matrix`, без metadata — теряет различие CopyOnlyMatrix/UpdateMatrix.
- Включение RenderWare в core — нарушает независимость CMake-сборки.

## Измеренный результат

Oracle с Unicorn 2.1.4 создал 5120 случаев для десяти функций: побитовых расхождений нет.
Пойманы 5 из 5 намеренных поломок; после восстановления оба теста прошли снова.
Производительность не измерена.

## Как вернуть поведение exe / выключить

Изменений поведения в проверенном диапазоне нет. Отключение exe-сравнения:
пустой `SA_MATRIX_PRIMITIVES_EXE`. Существующие пользователи `sa::Matrix` не изменены.

## Где код

`Source/SaGameCore/{Public,Private}/MatrixPrimitives.*`,
`tools/prepare_matrix_primitives_oracle.py`, `tests/matrix_primitives_*.cpp`,
`cmake/MatrixPrimitives.cmake`, [заметка](../notes/matrix-primitives.ru.md).
