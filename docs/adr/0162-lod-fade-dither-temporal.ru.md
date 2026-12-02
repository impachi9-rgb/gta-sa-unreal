# ADR 0162: Затухание LOD дизерингом при временном сглаживании (заменяет ADR 0152)

- **Статус:** предложено (заменяет ADR 0152)
- **Дата:** 2026-12-02
- **Группа:** отклонение от exe

## Контекст

Затухающую сущность exe рисует альфа-смешиванием: `CVisibilityPlugins::RenderEntity` (0x732B40)
ставит alpha ref 0, `CalculateFadingAtomicAlpha` (0x732500) считает альфу, `RenderFadingAtomic` /
`RenderFadingClump` умножают на неё альфу материалов. Порт делает так же (ADR 0013, 0041):
экземпляр с 0 < Fade < 1 переезжает в «затухающий» набор модели с материалами от `M_GtaWorld_Alpha`.

ADR 0152 сравнил это с дизерингом (`-SaFadeDither`) и отклонил дизеринг по умолчанию. Его доводы
сменились:

- **Замер был на forward + MSAA.** Узор маски был неподвижен на экране, MSAA его не сглаживал:
  объект «в мелких дырочках» (баг 39). Рендер теперь только deferred, по умолчанию TSR (ADR 0159),
  а шум маски `M_GtaWorld` сдвигается индексом джиттера (`View.TemporalAAParams.x`,
  `FAR_CLIP_DITHER_SHADER` в `tools/ue_world_import.py`, `tools/ue_world_dither_temporal.py`): каждый
  кадр джиттера отсекает другие пиксели, и TSR / TAA / DLAA / апскейлеры вендоров сводят их в плавное
  затухание. Без истории (SMAA, FXAA, без сглаживания) индекс всегда 0 — тот же неподвижный узор.
- **Смешанная модель выпадает из G-буфера.** В deferred полупрозрачное рисуется после освещения:
  затухающий дом на время перехода без теней от солнца (ADR 0155), без SSR и Lumen, в отличие от
  непрозрачных соседей, — заметный «скачок» освещения в начале и в конце затухания. Дизеринг
  оставляет модель непрозрачной: она освещена и отбрасывает тень всё время перехода.
- **Выигрыш был ~1 % на кадре, упёртом в CPU** (RTX 5070, 1440p, GPU кадра ~0,6 мс). Где кадр упирается
  в GPU (слабая видеокарта, 4K), проход прозрачного, его сортировка и перерисовка стоят дороже.
  Владелец хочет дизеринг и при малом выигрыше, если он бесплатен по картинке и прост.

## Решение

1. **Правило** (`sa::gfx::ChooseWorldFade`, `Source/SaGameCore/Private/GraphicsSettings.cpp`, тест
   `graphics_settings_behavior`): `-SaFadeDither` — дизеринг при любом сглаживании (диагностика,
   сильнее всего); иначе `-SaFadeAlpha` — смешивание, как exe; иначе дизеринг тогда и только тогда,
   когда `r.AntiAliasingMethod` временной (TAA 2, TSR 4; DLAA и апскейлеры вендоров идут на методе TSR,
   `SaGraphicsOptions.cpp`). SMAA 5, FXAA 1, без сглаживания 0 — смешивание.
2. **Хост** (`FSaWorldStreamer::FadesDither`) читает `r.AntiAliasingMethod` каждый кадр: смена
   опции `aa` в меню F10 переключает затухание сразу — каждый экземпляр переезжает между наборами на
   своём следующем шаге затухания. Лог при каждой смене:
   `World fade: dithered (temporal anti-aliasing, deviation; -SaFadeAlpha blends, r.AntiAliasingMethod 4).` /
   `World fade: blended (no temporal anti-aliasing, the executable's, …)` / `… (-SaFadeAlpha, the executable's, …)`.
   Затухающие компоненты моделей с дизерингом не создаются заранее (ADR 0130); если сглаживание
   сменили на не временное, компонент делается при первом затухании модели (вне бюджета, как с
   `-SaNoFadingPrecreate`).
3. **Реестр графики**, опция `lodfade` (`GraphicsSettingsCatalog.cpp`): «Per object» (по умолчанию
   Modern: по сущности, дизеринг при временном сглаживании), «Original» (`-SaLodFadeExe -SaFadeAlpha`:
   по модели и смешиванием, как exe; так её ставит режим Original, у которого и сглаживание
   «Game menu» — SMAA или нет), «Per object blended» (`-SaFadeAlpha`). Значения хранятся по имени,
   «Original» остался вторым (`-SaGfx=lodfade:1` прежний). Выбор смешивания — после перезапуска (ключ
   читается при старте); зависимость от сглаживания — сразу.
4. **Альфа-тест.** `M_GtaWorld_AlphaTest` и `M_GtaWorld_AlphaTestOpaque` умножают затухание на альфу,
   которую сравнивают с 100/255 или 140/255: забор или дерево при дизеринге исчезали бы при Fade
   ниже 0,4–0,55. Их можно дизерить, дизеря отсечение, а не проверяемую альфу:
   `tools/ue_world_alphatest_dither.py` ставит в их узел дальней отсечки код `FAR_CLIP_DITHER_SHADER`
   (возвращает 1 или 0 по шуму), так что маска проверяет `alpha >= reference` как прежде, а доля
   пикселей по затуханию отбрасывается шумом. При Fade = 1 шум (< 1) пропускает всё: незатухающие
   модели и всё в режиме смешивания (затухающий набор рисуется `M_GtaWorld_Alpha`,
   `FSaWorldStreamer::FadeMaterial`) не меняются. Метка — скалярный параметр `SaFadeDithers` = 1
   (множитель затухания, значения не меняет); хост читает его (`BaseDithersClip`) и только тогда
   дизерит такие модели; без скрипта они затухают смешиванием, как раньше. Лит-копии
   (`_Lit`, `_Lit_TwoSided`, `tools/ue_lit_materials.py`) скрипт меняет так же. В `setup_content.ps1`
   скрипт стоит перед `ue_lit_materials.py`.
5. Машины (ADR 0027) и HLOD-прокси (ADR 0043) не меняются.

### Что запустить координатору

Контент (основной checkout, затем полный кук):

```powershell
tools\run_content_scripts.ps1 "ue_world_alphatest_dither.py --dry-run"
tools\run_content_scripts.ps1 ue_world_alphatest_dither.py
```

Ожидаемо: `Alpha-test dither: /Game/SaMaterials/World/M_GtaWorld_AlphaTest: dithered clip, SaFadeDithers = 1`
для двух родителей и их лит-копий, итог `4..6 material(s) changed`. В игре —
`World fade: M_GtaWorld_AlphaTest dithers its clip (tools/ue_world_alphatest_dither.py).`
Вернуть: `ue_world_alphatest_dither.py --remove`.

Замер на пакете (вне экрана, под GPU-локом, ~90 мин): `tools\fade_dither_bench.ps1 -Package build\package-play`.

1. CPU-bound: `perf_routes.ps1`, `fastdrive` и `flight`, 100 %, по 3 прогона: `fade-alpha` (`-SaFadeAlpha`)
   против `fade-dither` (по умолчанию, TSR).
2. GPU-bound (как слабая видеокарта): то же при `r.ScreenPercentage=200`
   (`-ini:Engine:[ConsoleVariables]:…`, сильнее опций графики; внутреннее 5120×2880), `fade-*-gpu`.
   Проверить в отчёте, что GPU p50 действительно ограничивает кадр; иначе `-GpuScale 300`.
3. CSV-профиль `flight`, по 2 прогона на режим и масштаб: `GPU/BasePass`, `GPU/Prepass`,
   `GPU/Translucency`, `GPU/ShadowDepths`, переносы `FadeSetMoves`.
4. Серии кадров `fade-alpha`, `fade-dither` и `fade-dither-smaa` (дизеринг под SMAA — неподвижный
   узор, которого правило избегает): пары одного момента с домами на середине затухания — показать
   владельцу.

Сценарии (`tools/scenarios.json`): `world-fade-temporal` (`visual`, по умолчанию: дизеринг под TSR,
кадры каждые 5 с), `world-fade-smaa` (`logic`, `-SaGfx=aa:SMAA` — смешивание),
`world-fade-dither` (`-SaFadeDither`; альфа-тест — дизеринг отсечения или смешивание, смотря по
контенту), `graphics-original-switches` (Original даёт `-SaFadeAlpha` и смешивание).

## Отвергнутые варианты

- Дизеринг всегда (и под SMAA / FXAA / без сглаживания): неподвижный узор бага 39 возвращается.
- Оставить смешивание по умолчанию (ADR 0152): в deferred затухающая модель на время перехода
  теряет свет и тени, хотя временное сглаживание уже убирает видимость узора.
- Отдельная опция реестра для способа затухания: правило зависит от сглаживания, а не от вкуса;
  выбор «смешиванием» нужен только как способ вернуть exe, и он — значение `lodfade`.
- Решать по значению опции `aa`, а не по `r.AntiAliasingMethod`: хост сам заменяет метод (DLAA без
  плагина → TSR, апскейлер TSR при SMAA, Game menu по меню игры); переменная — то, что рисуется.
- Дизеринг альфа-теста через саму проверяемую альфу (умножить шум на альфу): меняет порог проверки
  exe (100/255, 140/255) на краях листвы. Дизеринг отсечения его не трогает.

## Измеренный результат

Не измерено. Координатор: шаги 1–4 выше на пакете с контентом после `ue_world_alphatest_dither.py`;
числа и вывод по кадрам — сюда.

## Как вернуть поведение exe / выключить

`-SaFadeAlpha`; в меню F10 — `lodfade` = «Per object blended» или «Original» (после перезапуска),
режим Original; любое не временное сглаживание (`-SaGfx=aa:smaa`) — сразу. Альфа-тест:
`ue_world_alphatest_dither.py --remove`. `-SaFadeDither` — дизеринг при любом сглаживании.

## Где код

- `Source/SaGameCore/Public/GraphicsSettings.h`, `Source/SaGameCore/Private/GraphicsSettings.cpp`
  (`ChooseWorldFade`, `IsTemporalAntiAliasing`), `GraphicsSettingsCatalog.cpp` (`lodfade`),
  `tests/graphics_settings_behavior.cpp` (`WorldFadeFollowsTheAntiAliasing`)
- `Source/SaUnreal/Private/SaWorldStreamer.cpp` (`FadesDither`, `ModelDithersFade`,
  `BaseDithersClip`, `ComponentFor`, `Draw`), `Source/SaUnreal/Public/SaWorldStreamer.h`
- `tools/ue_world_alphatest_dither.py`, `tools/setup_content.ps1`, `tools/fade_dither_bench.ps1`,
  `tools/scenarios.json`
- Заменяет `docs/adr/0152-lod-fade-dither-measure.ru.md`
