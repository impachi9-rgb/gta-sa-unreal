# CMemoryMgr: обёртки, aligned allocations и учёт памяти

Задача #289: 11 функций перенесены в `sa::memory`. Это не замена malloc всего
приложения и не реализация внутренних алгоритмов CMemoryHeap: они остаются
отдельной границей Backend. Core не читает native-заголовки через отрицательные
смещения от указателя и не хранит 32-битные указатели.

## Источники и адреса

Основной источник — `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/RwStuff/MemoryMgr.cpp` и `.h`. Вторичный —
`gta-reversed/gta-reversed@7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/MemoryMgr.cpp`. Сначала прочитан matching; проверены инструкции EXE
1.0 US, SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

| Адрес | Функция | Core |
|---|---|---|
| `0x72F3B0` | Init | `State::Init` |
| `0x72F420` | Malloc | `Malloc` |
| `0x72F430` | Free | `Free` |
| `0x72F440` | Realloc | `Realloc` |
| `0x72F460` | Calloc | `Calloc` |
| `0x72F480` | InitScratchPad | `State::InitScratchPad` |
| `0x72F4C0` | MallocAlign | `MallocAlign` |
| `0x72F4F0` | FreeAlign | `FreeAlign` |
| `0x72F770` | RegisterMalloc | `State::RegisterMalloc` |
| `0x72F7C0` | RegisterFree | `State::RegisterFree` |
| `0x72F8F0` | InitMemoryTracking | `State::InitMemoryTracking` |

## Представление и семантика

Backend обязателен: Malloc, Free, Realloc, Calloc и InitScratchHeap. Он владеет
памятью и реализацией allocator/heap, State хранит int32 counters, стек 16 ID,
heap IDs, span двух tracking arrays и собственный scratch buffer 16384 байта.
Пока heap связан со scratch, State нельзя перемещать. State не освобождает чужие
массивы автоматически; время жизни span обеспечивает caller/backend.

PC Init — подтверждённый no-op. Обычные Malloc/Realloc/Calloc только передают
аргументы CRT, дополнительный uint32 hint игнорируется. Free пересылает и null.
Обёртки не вызывают RegisterMalloc/RegisterFree сами. InitScratchPad вызывает
external heap Init с собственным буфером, размером 16384 и ownsStorage=false.

MallocAlign выделяет bytes+alignment и выбирает
`(uintptr(backing)+alignment)&~(alignment-1)`: даже уже выровненный backing
продвигается на полное alignment. Алгоритм считается в host uintptr_t, без
сужения 64-битного указателя. Native хранит backing в четырёх байтах перед result;
portable API возвращает пару `{data, backing}`, а FreeAlign освобождает backing.
Caller должен сохранить эту пару; native prefix не является частью core API.
Вызовы Backend, смещения result и освобождённый backing сравниваются с EXE;
байты native prefix намеренно не воспроизводятся.

Register получает `BlockMetadata{payloadBytes, int16 id}`, а не native pointer
на payload. Учитывается payload+16 с uint32 wrapping — историческая единица
учёта EXE, не sizeof заголовка на x64. Общие memoryUsed/blocksUsed обновляются
всегда, ID arrays — кроме id=-1. Free(null metadata) ничего не делает; остальные
вычитания также сохраняют int32 wrapping. Допустимые id: -1 или индекс обоих spans.

InitMemoryTracking сохраняет старый currentId в stack[top], затем 1 в следующую
ячейку, увеличивает top дважды, ставит currentId и оба heapId в -1, memoryUsed=0.
Два Malloc(ids*4) получают новые tracking arrays, затем один Pop возвращает ID 1
и уменьшает top на один. Старый currentId остаётся на стеке. Оба массива обнуляются
по ids строк, **blocksUsed не сбрасывается**, прежние массивы не освобождаются.
Native compiler переносит обнуление memoryUsed после stack writes, до первого
allocation; наблюдаемое в Backend состояние сохранено, включая замену usedById
до второго Malloc. Вызовы PushMemId/PopMemId не объявлены отдельным новым портом.

## Oracle и граница доказательства

`tools/prepare_memory_manager_oracle.py`, `tests/memory_manager_comparison.cpp`,
`cmake/MemoryManager.cmake`, опция `SA_MEMORY_MANAGER_EXE`. Исполняются все оригинальные
инструкции 11 функций. Подменены только CRT malloc/free/realloc/calloc
`0x824257/0x82413F/0x824269/0x824416` и CMemoryHeap::Init `0x72F180`.
Ни alignment, ни register/stack/zeroing алгоритмы не подменены. FPCW=0x7f
перед каждым вызовом, хотя эта задача использует целочисленные операции.

2112 случаев: результат/backing, backend-call order и видимое на каждом callback
состояние counters/current ID/top/heap IDs/array identities, все 16 stack entries,
оба текущих и оба прежних tracking arrays. Сравниваются также четыре guard-слова
за каждым текущим массивом. C++ backend использует настоящий arena, выровненный
на 4096; native arena имеет те же младшие биты адресов, результаты нормализуются
в offsets/tokens. В фикстуре нет host pointers; она и identity manifest ignored.

Случаи включают zero/null/failure forwarding CRT, крайние uint32 sizes и hints,
раздельные count/size Calloc, alignments 4..4096 и разные младшие биты backing,
already-aligned backing, id=-1/0/1/15/31, wrapping payload+16/counters,
Free(null), ids 0/1/2/16/31/32 и stack top 0/1/7/14. Синтетический heap descriptor
подготовлен только в oracle (payload size перед pointer-16, signed id перед pointer-10).
Backend моделирует ответы внешних allocators; их реальные allocation/copy/zero
алгоритмы, CRT heap и CMemoryHeap этим сравнением не доказываются.

2112 случаев совпали, 25/25 намеренных поломок пойманы: размер Malloc, forwarding
Free(null), pointer Realloc, порядок аргументов Calloc, размер/advance/backing
aligned allocation, FreeAlign(backing), no-op Init, scratch ownership, оба 16-byte
charge, общие block counters, id=0 в обоих register, два значения stack pushes,
сохранение blocksUsed, размер tracking allocation, Malloc против Calloc,
результат Pop/heap IDs, последний zeroed элемент и выход за границу массива.
После восстановления реализация снова прошла все случаи.

Первичная полная headless Release сборка прошла за 25,92 с на прогретом build,
включая DLL-interface check. Затем подтянуты ещё пять upstream-коммитов, сборка
и весь CTest повторены: 350 тестов, 342 passed, 0 failed, 8 skipped, 27,40 с.
Пропущены content-зависимые timecycle, plane, stencil_shadows, stats,
fx, occlusion, vehicle_fx и weapon_fx: для них в этом quick-path окружении нет
подготовленного контента.

Не проверены Unreal, переключение allocator приложения, реальная heap-интеграция,
производительность, другие функции MemoryMgr/MemoryHeap. Для aligned allocations
поддерживаются степени двойки >=4, bytes+alignment без uint32 overflow и успешный
backend allocation; при failure core возвращает пустую пару вместо native fault.
InitMemoryTracking требует ids>=0 с ids*4 в поддерживаемом int32 диапазоне,
stack top 0..14 и успешные ненулевые allocations при ids>0. Нарушения защищены
исключениями вместо native недопустимых обращений. Решение —
[ADR 0210](../adr/0210-memory-manager-explicit-metadata.ru.md).
