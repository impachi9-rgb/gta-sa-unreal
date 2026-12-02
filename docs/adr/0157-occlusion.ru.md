# ADR 0157: COcclusion из exe и отсечение экземпляров мира по одному

- **Статус:** предложено
- **Дата:** 2026-12-02
- **Группа:** совпадает с exe (окклюзия), оптимизация (отсечение экземпляров)

## Контекст

`docs/notes/streaming-reference.ru.md`, п. 11: COcclusion не перенесён, а Unreal отсекает компонент
целиком, у нас же компонент — одна модель на всю карту (`UInstancedStaticMeshComponent` на модель и набор,
ADR 0041), его границы покрывают весь мир, и отсечение по компонентам почти ничего не даёт. exe прячет за
995 боксами `occl` (стены кварталов, холмы) всё, что за ними: `CRenderer` считает такую сущность «не на
экране» (0x5540B8, 0x55417F, 0x5543CD). Порт рисовал её — больше, чем exe, и дороже.

Что делает Unreal 5.8 с нашими ISM, по исходникам движка (`Renderer/Private/InstanceCulling`,
`SceneCulling`): при GPU Scene (включён для SM5/SM6, т. е. D3D11 и D3D12) каждый экземпляр ISM проходит
отсечение по пирамиде вида на GPU (`r.CullInstances=1` по умолчанию) — невидимые экземпляры не
рисуются, draw call на компонент остаётся один (indirect). Отсечение по окклюзии на экземпляр есть,
но выключено (`r.InstanceCulling.OcclusionCull=0`, HZB прошлого кадра, «preview»). Иерархическое
отсечение сцены на CPU (`SceneCulling`) работает только при Nanite (`UseSceneCulling = UseNanite`), а
Nanite в проекте выключен (ADR 0082).

## Решение

1. **Окклюзия exe в ядре** (`sa::Occlusion`, `docs/notes/occlusion.ru.md`): загрузка occl, обход списков,
   проекция окклюдеров, `IsEntityOccluded` — побитно по оракулу. `WorldRenderer` спрашивает её в тех же
   четырёх местах, что exe (`RendererInputs::occlusion`). Скрытая сущность выпадает из списков, хост гасит
   её экземпляр — его не рисует ни GPU, ни тени. Включено по умолчанию: это поведение exe, видимое не
   меняется там, где окклюдер действительно закрывает вид.
2. **Отсечение экземпляров**: остаются ISM (один компонент на модель и набор, draw calls не растут);
   отсечение по пирамиде уже идёт по экземпляру на GPU. Окклюзия Unreal по экземпляру (HZB) — опцией
   `-SaInstanceOcclusion=1` (ставит `r.InstanceCulling.OcclusionCull`), по умолчанию выключена до замера:
   HZB прошлого кадра может на кадр запоздать при резком повороте (мигание за краем), т. е. меняет видимое.
3. **Темп обхода дальнего списка** — отклонение ради правила о частоте кадров: 16 шагов на кадр 30 FPS
   игрового времени, а не на нарисованный кадр (при 30 FPS — как exe).

## Отвергнутые варианты

- **HISM вместо ISM.** В 5.8 `FHierarchicalStaticMeshSceneProxy` — динамическая релевантность: дерево
  обходится на CPU каждый кадр, команды отрисовки собираются заново, видимые кластеры дают несколько
  диапазонов (больше draw calls), и дерево перестраивается после каждого изменения экземпляров. Стример
  меняет экземпляры почти каждый кадр (появление, затухание, переход между наборами, ADR 0130); в
  `SaWorldBatch` (запечённые уровни) дерево строится один раз, там HISM уместен и остаётся. Для стримера —
  дороже на CPU и не меньше draw calls; не замерялось, отвергнуто по устройству движка.
- **Разбить компонент модели на ячейки карты** (п. 5 streaming-reference). Даёт отсечение компонентов на
  CPU, но умножает draw calls на число видимых ячеек на модель — нарушает условие «draw calls не больше».
- **Только HZB Unreal без окклюзии exe.** HZB не знает о будущих кадрах и не убирает работу CPU (списки,
  затухания, экземпляры); окклюзия exe и так часть порта.

## Измеренный результат

2026-12-02, пакет `build\package-play` на main `6745992b`, RTX 5070, 2560×1440, вне экрана.

**`perf_routes -Routes bench -Runs 2`**, `-SaNoOcclusion` против окклюзии по умолчанию: p99 кадра в
пределах ±2 %, кроме `interior` (2,42 → 2,25 мс, −7 %; render p95 2,22 → 1,89). Регрессий нет:
`fastdrive` −0,9 %, `flight` −1,5 %, `lscentre` −0,1 %, `teleport` +2,0 %, `turn` +2,1 %.

**`run_streaming_routes`** (`grove-santa-maria`, `freeway`, `spin`, `hill`):
- окклюзоров активно 0–3;
- в 66 из 96 записей лога список ничего не прятал, в остальных прятал 18–164 сущности;
- draw calls p50 на `freeway`: 545 → 512 (Basepass 226 → 212, тестов окклюзии Unreal 45 → 18).

Выигрыш мал, потому что кадр упирается в CPU, а окклюзоры exe есть лишь в части города. Сохранена
верность exe, производительность не пострадала. Pop-in и `-SaInstanceOcclusion=1` не проверялись.

Команда для координатора (пакет ветки, вне экрана, под GPU-локом; draw calls — `RHI/DrawCalls` и
`DrawCall/<проход>` в `.report.txt`, кадр и потоки — там же):

```powershell
# база: окклюзия выключена
tools\run_streaming_routes.ps1 -Game <SaUnreal.exe> -Routes grove-santa-maria,freeway,spin,hill -Modes generous -Extra '-SaNoOcclusion -SaOcclusionLog'
Rename-Item build\streaming-routes streaming-routes-occl-off
# окклюзия exe (по умолчанию)
tools\run_streaming_routes.ps1 -Game <SaUnreal.exe> -Routes grove-santa-maria,freeway,spin,hill -Modes generous -Extra '-SaOcclusionLog'
Rename-Item build\streaming-routes streaming-routes-occl-on
# плюс HZB Unreal по экземпляру
tools\run_streaming_routes.ps1 -Game <SaUnreal.exe> -Routes grove-santa-maria,freeway,spin,hill -Modes generous -Extra '-SaOcclusionLog -SaInstanceOcclusion=1'
Rename-Item build\streaming-routes streaming-routes-occl-hzb
# кадр (игровой, рендер, GPU) на наборе bench
tools\perf_routes.ps1 -Game <SaUnreal.exe> -Label occl-off -Routes bench -Runs 2 -Extra '-SaNoOcclusion'
tools\perf_routes.ps1 -Game <SaUnreal.exe> -Label occl-on -Routes bench -Runs 2
python tools\perf_routes_report.py build\perf-routes\occl-off build\perf-routes\occl-on
```

Что смотреть: `the last list hid N entities` в логе (`-SaOcclusionLog`, раз в 2 с), draw calls Basepass и
Prepass, GPU мс, рендер-поток p95; «Pop-in:» не должен расти (окклюзия exe прячет только закрытое).
Если `-SaInstanceOcclusion=1` даёт выигрыш без мигания на `spin` — включить по умолчанию отдельным решением.

## Как вернуть поведение exe / выключить

Окклюзия — поведение exe; выключить: `-SaNoOcclusion` (как порт до этого решения). HZB Unreal:
`-SaInstanceOcclusion=0|1` (по умолчанию не трогается, движок держит 0). Темп обхода: при 30 FPS
совпадает с exe, отдельного ключа нет.

## Где код

- Ядро: `Source/SaGameCore/Public/Occlusion.h`, `Source/SaGameCore/Private/Occlusion.cpp`,
  `WorldRenderer.h/.cpp` (`RendererInputs::occlusion`, `RenderModel::boxMin/boxMax`, `IsOccluded`),
  `WorldStreaming.cpp` (бокс модели).
- Хост: `Source/SaUnreal/Private/SaBootstrapOcclusion.cpp`, вызов в `SaBootstrapGameMode.cpp` перед
  списком рендера.
- Оракул: `tools/prepare_occlusion_oracle.py`, `tests/occlusion_comparison.cpp`, `cmake/Occlusion.cmake`;
  поведение — `tests/renderer_behavior.cpp` (`Occluded`).
- Заметка: `docs/notes/occlusion.ru.md`.
