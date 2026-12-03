# ADR 0196: RT-GI (Lumen HW) и RT-AO, баланс GI против предосвещения exe

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** отклонение от exe

## Контекст

Этап 3a плана `docs/notes/ray-tracing.ru.md`. Владелец (RTX 5070) просит «полный RTX»: RT-тени
солнца (ADR 0180) и RT-отражения (ADR 0184, 0189) есть, GPU занят мало, предел — поток рендера.
В exe ничего этого нет: мир освещён предосвещением в цветах вершин плюс ambient таймцикла,
педы и машины — светом CPU/вершинного шейдера; ничего не отражается от поверхностей и не
затеняется на ходу.

Lit-копии солнца (ADR 0155, `tools/ue_lit_materials.py`) рисуют цвет exe C так: Emissive
`C (1 − k)`, BaseColor `C k` (k = `MPC_GtaSun.SunShare`, 0,4), а солнце нормировано так, что ровная
поверхность на свету получает `C k` обратно: на свету кадр — exe, в тени темнее на `k × shadow`.
Lumen GI добавляет `BaseColor × непрямой свет`. В нём отскок солнца и отскок emissive соседей
(то есть предосвещения), а в предосвещение отскок и ambient уже запечены. Если просто включить GI,
предосвещение освещается второй раз.

Что есть в UE 5.8 (исходники установки):

* Lumen GI: `r.DynamicGlobalIlluminationMethod`, вид берёт его каждый кадр
  (`Engine/Private/SceneView.cpp`, `StartFinalPostprocessSettings`). Аппаратный RT —
  `r.Lumen.HardwareRayTracing` (1 по умолчанию). Карточки поверхностного кэша строятся и без
  distance fields (`r.GenerateMeshDistanceFields=False` у проекта; `StaticMesh.cpp`, ветка без DF
  вызывает `BeginCacheMeshCardRepresentation`), кук их не вырезает на SM6 deferred.
* Исключить emissive из сцены Lumen нельзя ни переменной, ни флагом примитива: карточка
  захватывает emissive материала (`LumenCardBasePass.ush`), `CombineFinalLighting` его прибавляет.
  Убрать его можно только в материале (`#if LUMEN_CARD_CAPTURE` в Custom-узле).
* AO: без Lumen GI `DiffuseIndirectComposite.usf` умножает весь цвет сцены на
  `lerp(1, AO, AmbientOcclusionStaticFraction)`. Это RTAO (`r.RayTracing.AmbientOcclusion`) или SSAO,
  и так затемняется и emissive, то есть цвет exe. С Lumen GI этой ветки нет (`!= SCREEN_PROBE_GATHER`),
  RTAO не считается (`IndirectLightRendering.cpp`: RTAO только при `DiffuseIndirectMethod != Lumen`),
  а свой short-range AO Lumen накладывает только на непрямой свет.

## Решение

1. **Опции `gi` и `ao`** (Off / RT; `-SaGlobalIllumination`, `-SaAmbientOcclusion`;
   `-SaGfx=gi:rt,ao:rt`), Quality, Restart. Original, Modern по умолчанию и пресеты — Off. Как у
   `reflections`: RT требует `light` = Sun/Sun RT (`Value::needsSetting`) и RT в запуске
   (`FSaGraphicsOptions::IsValueAvailable`). Выбранное всё же без солнца или без RT даёт одну строку
   `Global illumination: GI is off: <причина>` (`sa::gi::Choose`, сначала солнце).
2. **Ядро** `sa::gi` (`GlobalIllumination.h/.cpp`): выбор методов, список переменных движка с
   значением для каждого режима (выключенный режим — значения проекта и движка, поэтому выключение
   их восстанавливает) и баланс солнца под GI:
   * GI — Lumen HW: `r.DynamicGlobalIlluminationMethod=1`; вместе с отражениями
     `r.Lumen.HardwareRayTracing.LightingMode=2`: попадания лучей отражений считаются по hit lighting,
     как в standalone-режиме ADR 0184 (без этого Lumen GI переводит их на поверхностный кэш).
   * AO без GI — RTAO на весь цвет: `r.RayTracing.AmbientOcclusion=1`,
     `r.AmbientOcclusionStaticFraction=1`. AO с GI — short-range AO Lumen с аппаратной трассировкой
     (`r.Lumen.ScreenProbeGather.ShortRangeAO=1`, `...ShortRangeAO.HardwareRayTracing=1`); с GI без
     `ao` short-range AO выключен (0), иначе опция `ao` ничего не решала бы.
   * Баланс: под GI доля lit-копий `kGiShare` = 0,42 (вместо 0,4) и прямой свет солнца × `kGiSunScale`
     = 0,97; `IndirectLightingIntensity` солнца — 1 (без GI 0, как было). Правило: в среднем по кадру
     поверхности на солнце и в тени сохраняют яркость кадра без GI, а GI только перераспределяет свет
     (тени светлее там, куда отражается свет, темнее в углах, перенос цвета). Числа — замер ниже.
3. **Хост** `SaBootstrapGlobalIllumination.cpp` (`SaGlobalIllumination.h`, `LogSaGlobalIllumination`):
   выбор при поднятом RHI, переменные на уровне игры (только после выбора), общий
   `r.RayTracing.Enable` через `SaRayTracing` (новый пользователь `IndirectLighting`). Следует за
   солнцем, выключенным руками, и за отражениями. Хост солнца берёт долю, масштаб и отскок из
   `SaGlobalIllumination::Balance`. Калибровка: `-SaGiShare=`, `-SaGiSunScale=`.
4. **Материалы не меняются.** Emissive lit-копий остаётся в сцене Lumen (см. «Отвергнутые»), его
   отскок входит в замеренный баланс. Шагов контента для координатора нет.
5. Инструменты: `tools/gi_balance.py` (средняя яркость GI-кадров против кадра exe и кадра солнца по
   маскам «на свету» и «в тени»), `tools/port_ab_frames.ps1 -On` (ключ только для прогона «on») и
   `-Rhi d3d12`.

## Отвергнутые варианты

- **GI как есть (k 0,4, солнце 1).** Замер: на свету +0,7 %, в тени +4,1 % к кадру без GI —
  предосвещение освещается второй раз (в интерьере больше).
- **Убрать emissive из захвата карточек Lumen** (`#if LUMEN_CARD_CAPTURE` в lit-копиях) и заменить
  ambient небесным светом из ambient таймцикла. Для этого нужно разделить C на текстуру,
  предосвещение и ambient внутри шейдеров мира, педов и машин (цвет exe уже собран с туманом и
  зажатием в байтах дисплея), нужен новый кук. Кадров с таким контентом в worktree не снять (нет
  `Content/`), а замер выше показывает: отскок emissive мал, баланс его покрывает. Это вариант для
  этапа 3 («полный» GI с небом), не для 3a.
- **Общая сила GI** (`IndirectLightingIntensity` пост-процесса) вместо доли и солнца: любой GI > 0
  делает поверхность на свету ярче C, ослабление только уменьшает эффект и не убирает двойной свет.
- **RTAO вместе с Lumen GI.** Движок его не считает и не накладывает; при GI правильный AO — свой
  short-range AO Lumen.
- **Постоянный масштаб солнца 0,9 (только по полудню).** Ночью GI почти ничего не добавляет, и
  освещённое темнело бы на 4,6 %; 0,97 делит ошибку между днём и ночью.

## Измеренный результат

Ветка `claude/dazzling-nobel-d2b315`: игровой таргет из `tools\build_branch.ps1` в копии пакета
main (`build\package-play`, контент 14:41 03.12) с exe ветки. D3D12, 2560×1440, `-ForceRes`,
`-RenderOffscreen`, ясно. Кадры — `build\original-frames\rt-gi\` главного checkout, имена
`<место>-<час>-<что>-on/off.png`. `gi_balance.py <exe> <sun> <gi>`: «lit» — где солнце оставляет цвет
exe (≥ 0,97), «shadow» — где темнит больше 10 %.

| Вид | Режим | lit к кадру солнца | shadow к кадру солнца |
|---|---|---|---|
| Грув 12:00 | GI как есть (0,4 / 1) | +0,7 % | +4,1 % |
| Грув 12:00 | GI 0,6 / 0,85 (первая прикидка) | −3,1 % | −18,7 % |
| Грув 12:00 | GI 0,42 / 0,9 | −1,0 % | +0,7 % |
| Грув 12:00 | **GI 0,42 / 0,97 (итог, в exe ветки)** | **+0,2 %** | **+1,5 %** |
| Грув 23:00 | GI 0,42 / 0,9 | −4,6 % | −1,2 % |
| Грув 23:00 | **GI 0,42 / 0,97 (итог)** | **−1,2 %** | **−2,0 %** |
| Грув 12:00 | AO без GI (RTAO) | −0,2 % | −15,9 % |
| Дом CJ (area 3) 12:00 | GI 0,42 / 0,97 | +4,1 % | +6,6 % |
| Дом CJ 12:00 | GI + AO | +4,1 % | +6,5 % |

Изменение на пиксель (ст. откл.) у GI днём около 6/255: средняя яркость та же, свет перераспределён
(зелёный отскок в тени газона, светлее тень пальмы и фасады в тени). Ночью около 2/255. В закрытой
комнате GI добавляет 4–7 %: отскок emissive стен, солнца туда почти не попадает. Short-range AO Lumen
под GI почти не виден (до 0,5 %): он ложится только на непрямую часть. RTAO без GI заметен у
оснований стен, под крыльцом, у кустов, но зернистый (1 луч на пиксель, денойзер движка).
Ночью с итоговыми числами GI меняет кадр меньше чем на 1/255 на пиксель. Маска «не меняется ни в одном
кадре» забирает 67 % пикселей, поэтому «lit» ночью — только 4,8 % кадра.

Наблюдение не про этот ADR: в интерьере кадр солнца на 36 % темнее exe в тени (солнце проходит в
комнату, CJ и стол отбрасывают тени), так было и до этапа 3a.

Цена, `perf_routes -Routes lscentre -Runs 1`, 2560×1440, GPU p50 (тёплые кадры):

| Режим | GPU p50, мс | кадр p50, мс |
|---|---|---|
| `light:sun` | 4,23 | 4,59 |
| `light:sun,gi:rt` | 7,19 | 7,71 |
| `light:sun,ao:rt` | 7,29 | 7,66 |
| `light:sun,gi:rt,ao:rt` | 8,42 | 8,94 |
| `light:sunrt` | 6,33 | 6,64 |
| `light:sunrt,gi:rt,ao:rt,reflections:rt` | 11,17 | 11,60 |

В шаг от `sun` к любой RT-опции входит включение RT вообще (BLAS/TLAS): от `sunrt` всё вместе
(GI, AO, отражения) стоит +4,8 мс. GI отдельно от `sunrt` не мерилась. Один прогон на режим,
шум не оценён.

Ядро: `ctest -R "gi_behavior|graphics_settings|reflections|sun_light"` проходит, 5 из 5 намеренных
поломок пойманы (метод AO, значение по умолчанию переменной, отскок солнца, `ao` в пресетах, hit
lighting без отражений).

## Как вернуть поведение exe / выключить

`gi` и `ao` = Off (по умолчанию; в Original всегда). Без них хост ничего не трогает. Калибровка:
`-SaGiShare=<0..1>`, `-SaGiSunScale=<0..1>`.

## Где код

- Файлы: `Source/SaGameCore/Public/GlobalIllumination.h`, `Source/SaGameCore/Private/GlobalIllumination.cpp`,
  `Source/SaGameCore/Private/GraphicsSettingsCatalog.cpp`, `Source/SaUnreal/Private/SaBootstrapGlobalIllumination.cpp`,
  `Source/SaUnreal/Private/SaGlobalIllumination.h`, `SaBootstrapSunLight.cpp` (доля, масштаб, отскок),
  `SaRayTracing.h/.cpp`, `SaGraphicsOptions.cpp`, `SaBootstrapReflections.cpp` (строка лога),
  `tests/gi_behavior.cpp`, `tests/graphics_settings_behavior.cpp`, `tools/gi_balance.py`,
  `tools/port_ab_frames.ps1`
- Заметка: `docs/notes/ray-tracing.ru.md`, этап 3a
