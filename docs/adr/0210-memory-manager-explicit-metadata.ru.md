# ADR 0210: MemoryMgr — метаданные и backing allocation отдельно от native prefix

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** архитектура

## Контекст

Задача #289: 11 функций CMemoryMgr, `0x72F3B0`–`0x72F8F0`. PC wrappers вызывают CRT,
aligned allocation хранит 32-битный backing перед result, tracking читает native
descriptor перед payload и обновляет global counters/ID stack. Копирование этих
смещений в x64 core нарушило бы переносимость; полный CMemoryHeap вне этой задачи.

## Решение

Backend задаёт allocator и scratch-heap услуги; State содержит явные counters,
ID stack/heap IDs, tracking spans и 16KB scratch. Обычные wrappers сохраняют
аргументы/return/null semantics и игнорируемый hint. Native Init оставлен no-op.

AlignedBlock хранит data и backing раздельно. Выравнивание сохраняет native
always-advance формулу в host uintptr_t; FreeAlign использует backing, не читает
четыре байта перед result. Tracking принимает typed BlockMetadata (payload size,
signed int16 id); 16 байт остаются историческим charge, не host-layout размером.
Это перенос вычисления/учёта, а не формата native allocator metadata.

Сохранены unsigned/int32 wrapping, два push/один pop, оставшийся ID 1, незатронутый
blocksUsed, отсутствие release прежних tracking arrays и callback-state order.
State/arrays должны жить достаточно долго для Backend; владение allocator не
маскируется RAII, которого в этих функциях EXE нет.

## Отвергнутые варианты

- Упаковать backing в uint32 или копировать header offsets — повреждает x64 pointers.
- Записать новый sizeof(void*) prefix — меняет allocation contract и размер prefix;
  отдельная пара делает границу явной и не требует читать память перед payload.
- std::aligned_alloc/обычный ceil alignment — не сохраняет дополнительное продвижение
  already-aligned адреса и не все platforms имеют тот же contract размера.
- Автоматически tracking-ить Malloc и очищать blocksUsed при InitTracking — не делает PC EXE.
- Перенести весь CRT/CMemoryHeap ради wrappers — другая задача; oracle контролирует
  эти внешние services и проверяет именно CMemoryMgr.

## Измеренный результат

2112 случаев, 0 расхождений, 25/25 намеренных поломок пойманы; восстановленная
реализация совпала снова. Сравнение backend calls, alignment/backing, полного tracking state,
старых/новых arrays и guard words. Итоги и пределы — в
[заметке](../notes/memory-manager.ru.md). Unreal, реальный heap и performance не измерены.

## Как вернуть поведение exe / выключить

В поддерживаемом domain вычисления совпадают с EXE; native pointer prefix не
является portable API. Для native interoperability нужен отдельный adapter.
Пустая `SA_MEMORY_MANAGER_EXE` выключает только oracle. В host новый allocator не
установлен; удаление include `cmake/MemoryManager.cmake` исключает новый порт.

## Где код

- `Source/SaGameCore/Public/MemoryManager.h`, `Private/MemoryManager.cpp`
- `tools/prepare_memory_manager_oracle.py`, `tests/memory_manager_comparison.cpp`
- `cmake/MemoryManager.cmake`, `docs/notes/memory-manager.ru.md`
