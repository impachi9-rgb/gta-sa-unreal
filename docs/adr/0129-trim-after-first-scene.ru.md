# ADR 0129: Разовая очистка памяти после первой сцены

- **Статус:** предложено
- **Дата:** 2026-11-30
- **Группа:** оптимизация

## Контекст

Баг 280 (время кадра скачет). Набор маршрутов `tools\perf_routes.ps1 -Routes bench` на Shipping-пакете
показал: на каждом маршруте длиннее минуты (fastdrive, flight, teleport), в каждом прогоне — один кадр
44–62 мс ровно на ~61-й секунде, весь в «прочем» игрового потока (вне областей порта). Это конец первой
сборки мусора Unreal (`gc.TimeBetweenPurgingPendingKillObjects` 61,1 с): `IncrementalPurgeGarbage`
кадром позже конца очистки вызывает `FMemory::Trim()` (GarbageCollection.cpp:4822, UE 5.8).

Пробник `-SaConsoleAt=<с>:sa.memtrim` (Development, `Memory trim: ...`) показал: первый `FMemory::Trim`
прогона стоит 94–123 мс, и весь он — в делегатах очистки (`FMemory::Trim(false)`: аллокаторы запросов
IoDispatcher, страницы `FMemStack`, отложенная очистка физики), не в кэшах потоков аллокатора; каждый
следующий — 1–2,5 мс. Очищаемое копится при создании первой сцены: Trim сразу после предзагрузки
стоил 2,2 мс, через 3 с игры — 123 мс. В exe этого нет: это цена Unreal на стороне хоста.

## Решение

`FSaWorldStreamer::TrimAfterFirstScene`: через 30 отрисованных кадров после первого `LoadScene` —
`FlushRenderingCommands()` и один `FMemory::Trim()` (лог `Streaming: memory trimmed after the first
scene in ...`). Кадр старта, а не игры через минуту. Поведение игры и картинка не меняются.

## Отвергнутые варианты

- Trim сразу по окончании предзагрузки — измерено: 2,2 мс, а пик на 61-й секунде остался (44–51 мс):
  очищаемое появляется позже, при первой сцене.
- Выключить кэши потоков аллокатора (`MallocBinned.PerThreadCaches=0`) — пробник показал, что дорогая
  часть не в них; и это замедлило бы каждое выделение памяти.
- Реже собирать мусор — пик только сдвигается.

## Измеренный результат

См. `docs/notes/frame-benchmarks.ru.md`. Development, маршрут flight: максимум кадра 98,5 → 8,5 мс,
Trim на 30-м кадре 129 мс, пробники на 3 и 10 с — 0,8–0,9 мс. Shipping, набор bench, по 2 прогона:
таблица в заметке.

## Как вернуть / выключить

`-SaNoSceneTrim` — очистка остаётся первой сборке мусора.

## Где код

- `Source/SaUnreal/Private/SaWorldStreamer.cpp` (`TrimAfterFirstScene`, вызов в конце `Draw`, взвод в
  `LoadScene`), пробник `sa.memtrim` в `SaProfileSystems.cpp`.
- Заметка `docs/notes/frame-benchmarks.ru.md`.
