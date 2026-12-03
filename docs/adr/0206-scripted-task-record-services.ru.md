# ADR 0206: скриптовые task records с явной границей служб

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** архитектура

## Контекст

Задача #242 требует 12 функций CPedScriptedTaskRecord/Data, `0x608330`–`0x608750`.
EXE хранит 128 записей с указателями и вызывает reference/event/task/group/brain
системы. Существующий ScriptPedTaskState — упрощённое исполнение host; ему нельзя
приписать стадии, которых он не реализует. Подключать новый перенос к нему без
живых reference и task services было бы недоказанной интеграцией.

## Решение

Независимые `sa::scriptrecords::Record` и `Records`, явные fixed-width identity вместо
указателей, индекс вместо результата lookup-указателя. `Services` требует реализации
внешних систем, включая привязку к живому `record.ped`; пока запись зарегистрирована,
её адрес стабилен. Глобальный массив EXE стал данными контекста.

Алгоритм адаптирован из gtasa-pc-matching (ревизия/файлы в заметке), проверен по
инструкциям: порядок callback Set/Flush/HasEvent, pointer-only vacancy, сохранение
task при AssociateWithEvent, приоритет event и первого непустого response-слота,
логическое присутствие GetStatus(ped). Не изменяем старый host в рамках quick path.

Oracle исполняет оригинальные record-функции, подменяет только перечисленные внешние
службы и записывает их порядок/входы/живое состояние записей. Это доказательство
реестра при заданных ответах служб, а не всего планировщика задач.

## Отвергнутые варианты

- Native pointers/offsets в core — непереносимы между x86 и x64.
- Необязательные callbacks с no-op по умолчанию — скрыли бы отсутствие настоящей
  регистрации ссылок и проверки задач.
- Проверка всех primary-слотов без приоритета — меняет Process: первый непустой из
  первых трёх скрывает более поздний; первичные слоты 3/4 проверяются отдельно.
- Считать stage=3 признаком пустого слота — EXE проверяет только event/task/ped.
- Встроить новые стадии в ScriptPedTaskState сейчас — требует отдельной host-задачи.

## Измеренный результат

2539 случаев, 0 расхождений: все 128 записей и ordered service traces в каждом.
Проверены все 3^5 primary-конфигурации при трёх active task, reference callbacks,
branch precedence и signed int32 opcode. 23/23 намеренных поломки пойманы исходными
2521 случаями; после добавления 18 проверок границ исправная версия совпала снова.
Числа и границы доказательства — в
[заметке](../notes/scripted-task-records.ru.md). Производительность и Unreal не измерены.

## Как вернуть поведение exe / выключить

В поддерживаемом домене нет опции изменения алгоритма. Пустой
`SA_SCRIPTED_TASK_RECORDS_EXE` отключает только oracle. В host новый реестр ещё не
используется; удаление `include(cmake/ScriptedTaskRecords.cmake)` исключит новый порт.

## Где код

- `Source/SaGameCore/Public/ScriptedTaskRecords.h`, `Private/ScriptedTaskRecords.cpp`
- `tools/prepare_scripted_task_records_oracle.py`, `tests/scripted_task_records_comparison.cpp`
- `cmake/ScriptedTaskRecords.cmake`, `docs/notes/scripted-task-records.ru.md`
