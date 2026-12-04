# ADR 0221: ADR: освобождение ссылки на animation block сидячей последовательности

- Статус: предложено
- Дата: 2026-12-04

## Контекст

CTaskComplexSitDownThenIdleThenStandUp получает ссылку на блок attractors в
ControlSubTask и снимает её в деструкторе. PedSitServices создаётся заново каждый
кадр; сохранять его целиком или его временные host captures небезопасно.
Текущий UE host держит загруженные блоки постоянно и не имеет счётчика выгрузки.

## Решение

Опциональный retainAttractorsBlock получает ссылку и возвращает release closure,
живущую до уничтожения задачи. Сохраняется только эта closure. Получение происходит
один раз при переходе animsReferenced в true; деструктор вызывает release до
сброса флага и уничтожения подзадач, как EXE. Closure снимает только ссылку,
не уничтожает clump/associations и не бросает исключений. Для постоянно загруженных
блоков provider пустой. Clone создаёт новое состояние без lease/подзадач.

## Альтернативы

- Сохранить весь PedSitServices — захватывает временные per-frame ссылки.
- Требовать глобальный AnimManager — вводит singleton в переносимое ядро.
- Ввести refcount в AnimBlock вместе с механизмом выгрузки — расширяет quick-path
  задачу на host streaming; это отдельная работа.

## Проверка и возврат

Executable oracle проверяет Clone, GetTaskType, повторный ControlSubTask и
деструктор по resource trace. Обычная и host-factory allocation ветки создают
свежую конфигурацию; failure у factory возвращает null. Unreal не проверялся.
Вернуть прежнюю permanent-resident модель можно пустым provider; она остаётся
default для текущего host. Код — PedAttractorUse.h/.cpp, тесты —
sit_sequence_lifecycle_comparison.cpp, подробности — ped-attractor-use.ru.md.
