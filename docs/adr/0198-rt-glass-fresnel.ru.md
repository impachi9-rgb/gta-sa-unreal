# ADR 0198: RT-стекло машин отражает по Френелю стекла, смешивание с премультипликацией

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** отклонение от exe

## Контекст

С `reflections:rt` стекло машин отражает зеркально (ADR 0197, `GlassSurface`), но очень слабо:
на кадре лобового Infernus в полдень отражение неба даёт 16/19/22 против 9/9/8 без него. Владелец
просил, чтобы в RT стекло читалось как настоящее.

Причин слабости две (ADR 0197, «Стекло, кадры»):

1. F0 стекла — сила env-map exe (wave 24/255 → F0 0,08 с упором; камера — shininess/255);
2. lit-копия `M_GtaCarVertex_Alpha_Lit` смешивается как обычная прозрачная (`BLEND_Translucent`):
   движок пишет `lerp(сзади, Emissive + F × отражение, Opacity)`, и отражение умножается на
   непрозрачность `A' = A + (1 − A) F`. У лобового A = 0,5: в лоб доля отражения A'·F ≈ 0,54·0,08,
   у ракурса спереди (|N·V| ≈ 0,4) — 0,57·0,15 ≈ 0,086.

У настоящего стекла (n = 1,5) отражается доля F по Френелю: 4 % в лоб, почти всё по касательной.
Пропускаемый свет при этом — `(1 − F)`; тонировка стекла (C, A exe) остаётся в пропущенной доле.

## Решение

Только при `reflections:rt` и только для смешиваемых материалов машин:

- **F0 = 0,04** (`kGlassF0`, Specular 0,5) у стекла, у которого в exe есть env-map или блик
  (`GlassSurface(..., GlassStrength::Physical)`); шероховатость прежняя, 0,05. Какие материалы
  отражают — как в exe: без env-map и блика ничего.
- Новая lit-копия **`/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Fresnel_Lit`**
  (`tools/ue_rt_translucent_materials.py`, рядом с прежней) — те же узлы, что у `_Lit`, но
  смешивание **`BLEND_AlphaComposite`** (премультипликация): движок пишет
  `Emissive + F × отражение + сзади × (1 − Opacity)` (`BasePassPixelShader.usf`,
  `MATERIALBLENDING_ALPHACOMPOSITE`; front-layer translucency её принимает:
  `IsTranslucentBlendMode` — всё, кроме Opaque/Masked). Формулы ADR 0197 те же:
  `Opacity = A + (1 − A) F`, `Emissive = C (1 − F) A / Opacity`, только Emissive уже умножен на
  Opacity: `C (1 − F) A`. Итог пикселя ровно
  `F × отражение + (1 − F) × lerp(сзади, C, A)` — отражение с полным весом Френеля
  (`EnvBRDFApprox` движка: 0,044 в лоб, 0,115 при |N·V| 0,4, 0,90 по касательной при
  шероховатости 0,05), энергия сохраняется (тест `GlassFresnel`: доли отражения, цвета и того, что
  сзади, в сумме 1).
- Хост (`SaReflections::GlassParent`) берёт Fresnel-копию по умолчанию; сила для материала
  (`SetCarMaterial`) определяется по имени взятого родителя, так что без Fresnel-копии стекло
  падает на прежнюю копию с силой exe и пишет это одной строкой.

Вода не меняется (`M_GtaWater_Lit`, прямое смешивание, F0 0,02).

## Отвергнутые варианты

- **Поднять только F0 до 0,04 на прежней копии** — у Infernus F0 уже 0,08; слабость — от
  умножения на A', поднятие F0 его не снимает.
- **Подобрать Specular так, чтобы A'·F_движка = F_стекла** — `EnvBRDFApprox` линеен по F0 при
  F0 ≥ 0,02, решаемо попиксельно, но при A ≲ 0,4 нужный F0 выше 0,08, а Specular движка ≤ 1: не
  достаётся, и это подгонка вместо честного смешивания.
- **Отдельный аддитивный проход отражения** — второй меш на каждое стекло, двойная сортировка
  прозрачности; премультипликация даёт то же одним проходом.

## Измеренный результат

Ядро: `reflections_behavior` проходит (Glass, GlassFresnel); 3 из 3 намеренных поломок пойманы
(F0 стекла не переопределён; доля отражения умножена на A' в режиме Physical; F90 = F0 в
`EnvBrdfApprox`). Модельный расчёт (тест): при A 0,3 и |N·V| 0,4 доля отражения 0,115 против
0,061 у силы exe.

Кадры — см. «Кадры» ниже.

## Как вернуть поведение exe / выключить

`-SaReflectionsGlassExe` — прежняя копия `M_GtaCarVertex_Alpha_Lit` и сила env-map exe (вид ADR
0197). `-SaReflectionsNoGlass` — стекло как в exe без отражений; `reflections:off` — всё как в exe.
Убрать копию: `ue_rt_translucent_materials.py --only=Fresnel --remove` (хост падает на прежнюю).

## Где код

- Ядро: `Source/SaGameCore/Public/Reflections.h`, `Private/Reflections.cpp` (`GlassStrength`,
  `kGlassF0`, `GlassSurface`, `EnvBrdfApprox`, `GlassBlend`); тест `tests/reflections_behavior.cpp`
  (`Glass`, `GlassFresnel`)
- Хост: `Source/SaUnreal/Private/SaBootstrapReflections.cpp`, `SaReflections.h`
- Материалы: `tools/ue_rt_translucent_materials.py` (`COLOUR_PREMULTIPLIED_SHADER`, `--only=`)
- Заметка `docs/notes/ray-tracing.ru.md`, этап 3b
