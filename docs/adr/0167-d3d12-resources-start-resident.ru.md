# ADR 0167: ресурсы D3D12 создаются резидентными (`D3D12.ResourcesStartResident=1`)

- **Статус:** предложено
- **Дата:** 2026-12-02
- **Группа:** оптимизация

## Контекст

Первый прогон детектора пиков со стеками (ADR 0161, `tools\hitch_route.ps1`) на пакете main
`f6991369` (Development, D3D12 SM6, кэш PSO SM6 записан сегодня, 2560×1440, вне экрана, RTX 5070).
Без солнца маршруты уже ровные: кэш PSO их покрывает (ни одного кадра с компиляцией PSO, ни одного
> 16,7 мс). С `-SaSunLight` на `fastdrive` — 18 кадров > 12 мс, 12 > 16,7 мс, max 29,7 мс.
Главная причина по стекам (7 из 18 пиков, 129,7 мс кадров):

```
win32u / D3D12Core / nvwgf2umx (драйвер)
D3DX12Residency::Internal::ResidencyManagerInternal::ExecuteSubset
FD3D12Queue::ExecuteCommandLists
FD3D12DynamicRHI::ProcessSubmissionQueue        [поток RHISubmissionThread]
```

UE 5.8 по умолчанию создаёт каждую кучу и ресурс выселенными (`D3D12_HEAP_FLAG_CREATE_NOT_RESIDENT`,
`D3D12Allocation.cpp`, `D3D12PoolAllocator.cpp`, `D3D12Resources.cpp`), а менеджер резидентности
делает их резидентными (`MakeResident` в драйвере) при отправке первого списка команд, который их
использует. Солнце добавляет теневые карты и буферы каскадов, стриминг на скорости — новые буферы;
каждая новая куча платит вызов драйвера на потоке отправки, и кадр ждёт его.

## Решение

`D3D12.ResourcesStartResident=1` в `[ConsoleVariables]` `Config/DefaultEngine.ini`: ресурсы
создаются резидентными, менеджер резидентности остаётся (бюджет, выселение при нехватке видеопамяти
работают как раньше). Переменная `ECVF_ReadOnly`, читается при создании устройства; движок сам
включает её на Windows старше 20H1 (`D3D12Adapter.cpp`, нет `ID3D12Device8`), то есть путь
поддерживаемый. Симуляция не затронута.

## Отвергнутые варианты

- `D3D12.ResidencyManagement=0` (менеджер выключен целиком): на UE 5.8 устройство удаляется в
  первом же кадре (`GPU Crashed or D3D Device Removed`, `CreatePlacedResource failed`,
  `build\perf-routes\hitch-sun-nores`). Не поддерживается.
- Ничего не делать и считать это ценой опции солнца: и без солнца кадров > 8 мс стало меньше
  (22 → 3 на `flight`), что согласуется с той же причиной в меньшем масштабе; стеками кадров
  8–12 мс это не проверялось (порог прогона 12 мс).

## Измеренный результат

`tools\hitch_route.ps1` (= `perf_routes.ps1` + `-SaHitchLog=12`) по одному прогону, пакет
`build\package-play` main `f6991369`; «после» — тот же пакет с
`-ini:Engine:[ConsoleVariables]:D3D12.ResourcesStartResident=1` (в логе `Set CVar
[[D3D12.ResourcesStartResident:1]]`). Папки `build\perf-routes\hitch-*`.

| маршрут | режим | mean | p50 | p99 | p99.9 | max | > 8 мс | > 16,7 мс | пиков > 12 мс |
|---|---|---|---|---|---|---|---|---|---|
| flight | до | 2,29 | 2,14 | 4,45 | 6,70 | 11,2 | 22 | 0 | 0 |
| flight | после | 2,07 | 1,95 | 4,02 | 5,42 | 9,8 | 3 | 0 | 0 |
| fastdrive | до | 2,23 | 2,09 | 4,27 | 5,75 | 13,2 | 7 | 0 | 1 |
| fastdrive | после | 2,17 | 2,03 | 4,18 | 5,45 | 11,1 | 3 | 0 | 0 |
| fastdrive + солнце | до | 2,31 | 2,14 | 4,69 | 7,30 | 29,7 | 42 | 12 | 18 |
| fastdrive + солнце | после | 2,49 | 2,42 | 4,53 | 6,17 | 17,0 | 16 | 1 | 4 |

- Пики: `ExecuteSubset` исчез из причин (1 образец за весь прогон с солнцем против 44).
- Среднее: по умолчанию не хуже (−2,5 % и −9,6 %); у прогона с солнцем render p50 2,04 → 2,31 мс,
  mean +8 %. Один прогон на точку, разброс между прогонами не мерился; если ночной замер покажет
  рост среднего с солнцем, повторить пару `fastdrive -Extra -SaSunLight` с `-Runs 3`.
- Не проверено: игра с окном, другие GPU (AMD, Intel), нехватка видеопамяти (при ней резидентные
  с рождения кучи выселяются менеджером так же, но первым кадрам может не хватить бюджета).

Что осталось после исправления (с солнцем, 4 пика > 12 мс):

- `[rhi] FD3D12Resource::~FD3D12Resource < FD3D12MemoryPool::Destroy < FD3D12PoolAllocator::CleanUpAllocations
  < FD3D12Adapter::EndFrame` — 3 пика, 12–13 мс. Куча загрузки (`UploadHeapAllocator`) удаляет пустой пул,
  не использованный 20 **кадров** (`FrameLag = 20` в `FD3D12Adapter::EndFrame`, без переменной): при
  400 FPS это 50 мс, и пулы пересоздаются и удаляются снова. Зависит от частоты кадров; без правки движка
  не настраивается (движок установлен из лаунчера). Кандидат на отдельную задачу.
- `[render] waiting on tasks: FVisibilityTaskData::ProcessRenderThreadTasks` — 1 пик, 17 мс: рендер-поток ждёт
  задачи видимости на рабочих потоках; рабочие потоки детектор не снимает (заметка `hitch-detector.ru.md`).

## Как вернуть / выключить

Удалить строку `D3D12.ResourcesStartResident=1` из `Config/DefaultEngine.ini` или запустить с
`-ini:Engine:[ConsoleVariables]:D3D12.ResourcesStartResident=0`.

## Где код

- `Config/DefaultEngine.ini` (`[ConsoleVariables]`).
- Детектор, найденный этим прогоном: `tools/hitch_report.py` (цепочка ожиданий, имена ОС),
  `Source/SaUnreal/Private/SaHitchStacks.cpp` (имена экспортов ОС); заметка
  `docs/notes/hitch-detector.ru.md`.
