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

Контент: в главный `Content` добавлен **один** ассет —
`/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Fresnel_Lit` (`ue_rt_translucent_materials.py
--only=Fresnel`, «1 copies saved»; прежние копии не тронуты); `material_compile_check` — 334
пакета, 0 без карты шейдеров, 0 ошибок. Игровой таргет собран `tools\build_branch.ps1` (58400299,
6,5 мин). Пакет `build\package-branch-glass` (`package.ps1 -Full -As branch-glass`, контент main +
exe ветки), `package-play` не тронут.

Кадры (D3D12, 2560×1440, Infernus в Грув, `-SaGfx=light:sun -SaReflections`) — главный checkout
`build\original-frames\rt-glass\`; `-on` — с `-SaReflectionsGlassExe` (вид ADR 0197), `-off` —
Френель. В логе `-off`: `car glass on, glass's Fresnel`, `(7 of them glass)`, строки «not cooked»
нет — копия взята.

* `glancing-12` (камера низко спереди, |N·V| ≈ 0,4): вклад front-layer отражения (кадр с
  `r.Lumen.TranslucencyReflections.FrontLayer.Enable 0` в `frontlayer-test\` как ноль) — на
  32 940 пикселях стекла в среднем **+12,8/255 (Френель) против +10,2/255 (сила exe)**, p95 16,3;
  отражение чёткое (небо и провода по всему лобовому), стекло под ним 26/25/20.
* `windscreen-12` (сверху спереди, |N·V| ≈ 0,7): +1/255 к прежнему — физически так и должно быть
  (F стекла 0,05 ≈ A'·F прежнего при F0 0,08).
* `windscreen-19` (19:30): разница не больше 7,7/255, в среднем 0,8.

**Вывод: цель «видимое, но правдоподобное отражение» этим решением не достигнута.** Френель и
смешивание сделаны верно (вклад вырос на 25 % на скользящем угле и не изменился там, где физика
велит), но цвета порта — байты дисплея (ADR 0197): небо ~190/255 при F ≈ 0,07–0,1 добавляет
~13/255. В реальности небо в линейном свете на порядки ярче салона, поэтому стекло «читается»;
смешивание в пространстве дисплея этот перепад теряет. Варианты — решение владельца: (1) вес
отражения в линейном свете (композиция стекла в линейном пространстве — новый инструмент/проход,
блендер не знает «что сзади»); (2) явный множитель силы стекла как отклонение
(`-SaGlassReflectionScale`). Ни один не сделан.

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
