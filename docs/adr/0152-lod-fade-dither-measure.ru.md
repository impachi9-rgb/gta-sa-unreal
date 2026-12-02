# ADR 0152: Затухание LOD дизерингом вместо альфа-смешивания — замерить, потом решать

- **Статус:** заменено ADR 0162 (deferred и временное сглаживание: дизеринг по умолчанию при TSR / TAA /
  DLAA). Ниже — решение и замер эпохи forward + MSAA; его доводы (неподвижный узор, выигрыш ≈ 1 % на кадре,
  упёртом в CPU) пересмотрены там
- **Дата:** 2026-12-02
- **Группа:** оптимизация

## Контекст

Затухающая сущность в exe рисуется альфа-смешиванием: `CVisibilityPlugins::RenderEntity` (0x732B40)
ставит alpha ref 0, `CalculateFadingAtomicAlpha` (0x732500) считает альфу, `RenderFadingAtomic` /
`RenderFadingClump` умножают на неё альфу материалов (`docs/notes/world-render-bugs.ru.md`, баг 39).
Порт делает так же (ADR 0013, 0041): экземпляр с 0 < Fade < 1 переезжает в «затухающий» набор модели —
отдельный `UInstancedStaticMeshComponent` с материалами от `M_GtaWorld_Alpha`.

Современные движки затухают дизерингом: прозрачность стоит отдельного прохода, сортировки, ранней
отсечки по глубине и перерисовки, пока модели тают. Вопрос владельца (идеи заметок Proper Shaders):
что это даст здесь и стоит ли делать дизеринг по умолчанию.

Что уже известно:

- Дизеринг в порте был по умолчанию до бага 39, и пользователь пожаловался: далёкие объекты
  появлялись «в мелких дырочках». Маска `M_GtaWorld` — interleaved gradient noise в экранных
  координатах (`FAR_CLIP_DITHER_SHADER`, `tools/ue_world_import.py`), без alpha to coverage: каждый
  пиксель целиком есть или нет, MSAA узор не сглаживает. Узор неподвижен на экране (во времени не
  шумит), но объект при движении камеры «едет» сквозь него.
- Верхняя граница выигрыша на GPU мала: в прогоне `after280` (маршрут `flight`, Shipping, вне экрана,
  2560×1440) GPU кадра p50 0,39 мс, p95 0,65 мс (`build/perf-routes/after280/after280-flight-2.json`).
  Затухающих экземпляров в кадре — малая доля нарисованных. На CPU возможна экономия: при дизеринге
  экземпляры не переезжают между наборами (`FadeSetMoves`), компонентов затухающего набора нет.
- `-SaFadeDither` был неполным: материалы альфа-теста (`M_GtaWorld_AlphaTest`,
  `M_GtaWorld_AlphaTestOpaque`, `tools/ue_world_blend_modes.py`) умножают затухание на альфу, которую
  сравнивают с 100/255 или 140/255, — забор или дерево при Fade ниже 0,4–0,55 исчезали целиком.
- HLOD-прокси (ADR 0043, 0117) затухают дизерингом при любом режиме: в exe их нет. Машины (ADR 0027)
  затухают смешиванием копиями материалов; их в кадре единицы, `-SaFadeDither` их не трогает.

## Решение (предложено)

1. По умолчанию остаётся альфа-смешивание, как в exe. `-SaFadeDither` — диагностика для замера.
2. Исправлено: при `-SaFadeDither` дизерингом затухают только модели, чьи материалы его умеют
   (`M_GtaWorld`; `M_GtaWorld_Alpha` и `_Additive` смешивают затухание сами); модели с материалом
   альфа-теста затухают смешиванием (`FSaWorldStreamer::ModelDithersFade`). Лог один раз:
   `World fade: -SaFadeDither, model … dithers its fade` / `… fades blended (alpha-tested material, …)`.
3. Замер — `tools\fade_dither_bench.ps1` (ниже). Решение по его числам и кадрам:
   - дизеринг по умолчанию, только если на `fastdrive` или `flight` p99 кадра или GPU p50 лучше
     больше чем на 10 % и больше чем на 0,25 мс (порог `perf_routes_report.py --regression`), и на
     кадрах узор не виден владельцу (жалоба бага 39). Тогда — отклонение от exe: ключ `-SaFadeAlpha`
     возвращает смешивание, пресет «Original» реестра графики (`lodfade`,
     `GraphicsSettingsCatalog.cpp`) передаёт его;
   - иначе статус «отклонено» с числами; `-SaFadeDither` остаётся диагностикой.

## Как замерить (пакет координатора, вне экрана, под GPU-локом)

После слияния и сборки пакета (`build\package-play` или папка пула `tools\branch_package.ps1`):

```powershell
tools\fade_dither_bench.ps1 -Package build\package-play
```

Что он запускает (≈ 18 прогонов, ≈ 60 мин; шаги можно выбрать `-Steps 1,3`):

1. `tools\perf_routes.ps1 -Game <exe> -Label fade-alpha -Routes fastdrive,flight -Runs 3`, то же с
   `-Label fade-dither -Extra '-SaFadeDither'`; отчёт
   `python tools\perf_routes_report.py build\perf-routes\fade-alpha build\perf-routes\fade-dither`:
   среднее, p50/p95/p99/p99.9, рендер-поток, GPU p50.
2. `tools\run_frame_profile.ps1 -Path fly -Seconds 120 -Rhi d3d12` по точкам маршрута `flight`
   (`-SaNoScripts -SaPreload -SaFlyRoute=…`), по 2 прогона на режим (`fadeprof-alpha-N`,
   `fadeprof-dither-N`), CSV с `-csvGpuStats`; отчёт `frame_profile_columns.py … --match GPU/
   --match FadeSetMoves --match SaUnreal/`: цена прохода прозрачного (`GPU/Translucency`), базового
   прохода и предварительного прохода глубины, переносы между наборами.
3. `tools\capture_series.ps1` — камера летит от Гроув-стрит к даунтауну (`2250,-1620,45` →
   `1900,-1500,45`, 30 с, ≈ 10 м/с), кадр каждые 0,5 с, полдень, по серии на режим (`fade-alpha_t*.png`,
   `fade-dither_t*.png` в `Saved\Screenshots` пакета): пары кадров одного момента с домами на
   середине затухания — виден ли узор, «рябь» с MSAA.

Сценарий `world-fade-dither` (`tools/scenarios.json`, `visual`): пролёт того же маршрута с
`-SaFadeDither`, ждёт обе строки лога (модель с дизерингом и модель альфа-теста со смешиванием),
запрещает предупреждение о материале без смешанного затухания; кадры каждые 5 с.

## Отвергнутые варианты

- Сразу сделать дизеринг по умолчанию: без чисел, и пользователь уже отверг его вид (баг 39).
- Дизеринг альфа-тестовых материалов в их же маске: нужна правка `Content/` (`ue_world_blend_modes.py`
  в основном checkout, 8+ минут редактора и полный кук) ради режима, который ещё не выбран.
- Возможный следующий шаг, если числа оправдают дизеринг, а узор нет: маска `M_GtaWorld` через alpha
  to coverage (как уже у `M_GtaWorld_AlphaTest`) — при MSAA 4x/8x 4–8 уровней на пиксель вместо
  «есть/нет», мягче узор. Тоже правка `Content/`; не пробовалось.

## Измеренный результат

`tools\fade_dither_bench.ps1` на пакете `build\package-play` (main `c549e9d3`, Development, 2560×1440,
D3D12, вне экрана, RTX 5070), 2026-12-02.

Шаг 1, `perf_routes`, по 3 прогона на режим:

| маршрут | режим | mean | p50 | p99 | p99.9 | >8 мс | render p50/p95 | GPU p50 |
|---|---|---|---|---|---|---|---|---|
| fastdrive | alpha | 2,24 | 2,11 | 4,37 | 5,76 | 13 | 1,93 / 2,68 | 0,57 |
| fastdrive | dither | 2,21 | 2,08 | 4,35 | 5,77 | 6 | 1,89 / 2,49 | 0,57 |
| flight | alpha | 2,02 | 1,91 | 4,02 | 5,60 | 2 | 1,72 / 2,25 | 0,64 |
| flight | dither | 2,00 | 1,89 | 3,98 | 5,64 | 7 | 1,71 / 2,25 | 0,65 |

p99 −0,4 % и −1,0 %, GPU p50 тот же. Это далеко от порога решения (лучше на 10 % и 0,25 мс).

Шаг 2, профиль CSV на `flight`, по 2 прогона:
- GPU кадра p50: alpha 0,64 / 0,63 мс, dither 0,65 / 0,65 мс;
- render thread p50: 1,71 мс в обоих режимах;
- скрытых компонентов (`SaUnreal/HiddenComponents`) p50: 4248 при alpha, 1835 при dither, потому что
  нет затухающих наборов. На время кадра это не влияет.

Шаг 3, серии кадров `fade-alpha_t*.png` и `fade-dither_t*.png` (в `Saved\Screenshots` пакета),
владельцу не показывались. Решению они не нужны: выигрыша нет.

Итог: альфа-смешивание exe остаётся по умолчанию. Дизеринг ничего не даёт при заметном узоре
(жалоба бага 39).

## Как вернуть поведение exe / выключить

По умолчанию — поведение exe (смешивание). `-SaFadeDither` — диагностический дизеринг.

## Где код

- `Source/SaUnreal/Private/SaWorldStreamer.cpp` (`ModelDithersFade`, `ComponentFor`, `Draw`),
  `Source/SaUnreal/Public/SaWorldStreamer.h`
- `tools/fade_dither_bench.ps1`, `tools/scenarios.json` (`world-fade-dither`)
- `docs/notes/world-render-bugs.ru.md` (баг 39), `docs/bootstrap.md`
