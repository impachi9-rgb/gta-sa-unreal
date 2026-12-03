# Трассировка лучей (RTX): план по этапам

Продолжение `ray-tracing-study.ru.md`. Исследование рекомендовало сначала солнце и растровые тени
(вариант A, ADR 0155, сделано), а RT — потом и вместе с апскейлом. Теперь рендерер только отложенный,
D3D12 SM6 (ADR 0159), и главное препятствие исследования (forward + MSAA) снято: RT-эффекты
включаются на ходу в том же пакете. Владелец (RTX 5070) просит RTX. Всё ниже — **отклонения от
exe** за опциями Modern graphics: Original и значение Modern по умолчанию дают кадр exe.

Общие правила для всех этапов:

* Опция говорит, что ей нужно (карта с DXR, Direct3D 12) и в меню недоступна, где RT нет
  (`FSaGraphicsOptions::IsValueAvailable`). Сохранённое значение на такой машине откатывается к
  растровому варианту и пишет это в лог один раз.
* Без включённой RT-опции RT ничего не стоит: `r.RayTracing.Enable=0`, BLAS не строятся.
* Изменения Content и кука делает координатор по командам из ADR этапа: в worktree нет `Content/`.
* Замеры — короткие (`perf_routes -Routes lscentre,fastdrive -Runs 1..3`), без долгих наборов.

## Этап 1. Поддержка RT и RT-тени солнца (эта ветка, ADR 0180)

Сделано в коде:

1. Проект кукается с `r.RayTracing=True` (`Config/DefaultEngine.ini`) и `r.SkinCache.CompileShaders`
   (без него движок останавливается фатальной ошибкой при включённом RT; скелетных мешей в порте нет,
   кэш не работает). `r.RayTracing.EnableOnDemand` по умолчанию 1: режим «dynamic», RT включается
   переменной `r.RayTracing.Enable`, которая в профиле устройства `Windows` равна **0**
   (`Config/DefaultDeviceProfiles.ini`; приоритет профиля ниже игрового, так что хост её
   переопределяет, а строка `[ConsoleVariables]` переопределила бы хост).
2. Значение **«Sun RT»** опции `light` (`GraphicsSettingsCatalog.cpp`), ключи
   `-SaSunLight -SaSunRayTraced` (или `-SaGfx=light:sunrt`). Хост солнца
   (`SaBootstrapSunLight.cpp`) выбирает тени при создании света (`sa::sunlight::ChooseShadows`):
   RT-затенение направленного света (`CastRaytracedShadow = Enabled`), **0 каскадов** (проход глубины
   CSM не рисуется), дальность тени 300 м (= `r.RayTracing.Culling.Radius`, дальше отбрасывающих нет
   в сцене RT; на этой же дальности движок гасит тень направленного света), полутень по угловому
   размеру солнца 0,5357° (`-SaSunAngle`). Тогда же хост ставит `r.RayTracing.Enable=1`.
   Если RT в запуске нет (`GetRayTracingMode() == Disabled`: D3D11, карта без DXR, пакет без RT) —
   каскады ADR 0155 и одна строка в логе.
3. Lit-покрытие: все непрозрачные и alpha-test родители мира, педов и машин уже имеют lit-копии
   (ADR 0155). Расширение для RT — в `tools/ue_lit_materials.py`: в копиях дальний клип непрозрачности
   получает глубину 0 и в трассировке (Ray Tracing Quality Switch), а не только в проходе теней:
   any-hit шейдер RT-тени считает глубину попадания от камеры.

Дыры покрытия, известные и оставленные (в RT-тени их видно так же, как в CSM, кроме последней):

* Без lit-копий (свет не падает, тень на них не ложится): прокси HLOD за 400 м, разбиваемые объекты,
  объекты скриптов (ADR 0176), пикапы, объекты кат-сцен, оружие в руках, слой затухания мира.
  Их хосты вне этой ветки (`SaWorldHlod.cpp`, `SaBootstrapBreakObjects.cpp`,
  `SaBootstrapScriptObjects.cpp`, `SaBootstrapPickups.cpp`).
* `M_GtaWorld_Alpha` (модели noZBufferWrite, смешивание): в CSM отбрасывает тень как masked
  (`CastDynamicShadowAsMasked`), в RT — **нет**: прозрачные материалы в RT-тени не участвуют при
  `r.RayTracing.Shadows.Translucency=0` (`RayTracingInstanceMask.cpp`,
  `BlendModeToRayTracingInstanceMask`). Проверка: `-dpcvars=r.RayTracing.Shadows.Translucency=1`
  («очень дорого» по справке движка).

**Гейт этапа 1** (закрывает координатор; команды — ADR 0180, «Шаги координатора»):

- [x] ядро: `ctest -R "sun_light|graphics_settings"` проходит, 5 намеренных поломок пойманы;
- [x] игровой таргет `SaUnreal Win64 Development` собран `tools\build_branch.ps1` (a6369494);
- [ ] `ue_lit_materials.py` прогнан в главном checkout без ошибок, копии компилируются в куке;
- [ ] `tools\package.ps1 -Full -CleanCook` прошёл (RT-шейдеры SM6), затем `tools\record_pso.ps1`;
- [ ] без опции: в логе `Ray tracing is enabled (dynamic)` и `r.RayTracing.Enable` = 0; кадр и
      время кадра на `lscentre`/`fastdrive` в пределах шума против пакета до этапа (цена «ничего»);
      время старта и память (RT-шейдеры создаются при загрузке, `r.CreateShadersOnLoad=1`) записаны;
- [ ] с `-SaGfx=light:sunrt`: в логе `Sun light: shadows ray traced to 300 m (0 cascades)`, GPU p50
      и рывки на `lscentre`/`fastdrive` против `light:sun`; первый кадр с RT (сборка RT-пайплайна)
      записан отдельно;
- [ ] кадры одного вида: CSM против RT (Грув-стрит 12:00, деревья вида бага 167);
- [ ] D3D11 (`-d3d11`) с `light:sunrt`: откат к каскадам и строка в логе, без падения.

## Этап 2. RT-отражения: лужи, машины (ADR 0184)

Отражения в UE 5.8 — только Lumen Reflections (отдельного `RayTracingReflections` нет), допустим
режим «standalone» без Lumen GI (`r.Lumen.Reflections.Allow`, `ShouldRenderLumenReflections`).

Сделано в коде (подробности, формулы и шаги координатора — ADR 0184):

1. Опция `reflections`: Off / RT (`-SaReflections`, `-SaGfx=reflections:rt`). RT — Lumen HW с hit
   lighting, без Lumen GI (`r.ReflectionMethod=1` на уровне игры только пока отражения идут). Только
   при `light=Sun`/`Sun RT` (общее условие значения в реестре: `Value::needsSetting`, экран
   пропускает) и при RT в запуске (`IsValueAvailable`); иначе одна строка и ничего не меняется.
   `r.RayTracing.Enable` теперь общий для теней солнца и отражений (`SaRayTracing.h`).
2. Материалы (`tools/ue_lit_materials.py`, ядро `sa::reflections`): машины — Specular из силы
   env-map exe при нормальном падении (F0 ≤ 0.08), Roughness из степени блика (Фонг → микрограни,
   ≤ 0.38, чтобы Lumen трассировал), env-map копии гасится там, где есть отражение. Мокрый асфальт —
   плёнка воды от `CWeather::WetRoads` (F0 до 0.02, roughness 0.38 → 0.08), дорожные копии — по
   таблице замера `tools/road_textures.py` (77 текстур, баг 341, ниже). Без опции копии рисуют как
   до этапа.
3. **Не перенесено на этапе 2:** стекло машин и окна, вода — сделаны на этапе 3b (ADR 0197), кроме
   окон мира (`M_GtaWorld_Alpha`).

**Гейт этапа 2** (закрывает координатор; команды — ADR 0184, «Шаги координатора»):

- [x] ядро: `ctest -R "reflections|graphics_settings|sun_light"` проходит, 5 намеренных поломок пойманы;
- [x] игровой таргет `SaUnreal Win64 Development` собран `tools\build_branch.ps1` (309408a7);
- [ ] `ue_lit_materials.py` прогнан, `material_compile_check.ps1` без материалов без карты шейдеров;
- [ ] отражения видны на мокрой дороге ночью и на кузове днём, env-map exe не удваивается;
- [ ] GPU-цена на `lscentre`/`fastdrive` записана; без опции цена «ничего» (кадр и время как с `light:sun`);
- [ ] Original и Modern по умолчанию без изменений; `-d3d11` — откат с одной строкой.

### Баг 341: мокрая дорога в дождь выглядела сухой (ADR 0189)

Market, ~1000, -1147, 24, 09:19, дождь, `light:sun,reflections:rt`. Причины, по порядку проверки:

1. **Текстуры.** Куски дороги там — `road_lawn09/15/16/18/19/20/22/23` (TXD `roads_lawn`); асфальт
   — `snpedtest1` (так же почти весь ЛС и аэропорт), плюс `crossing_law` (зебра), тротуары
   `sidewalk4_lae`, `sidelatino1_lae`, `newpavement`, `starpave_law`. Правило имён ADR 0184
   пропускало только `crossing_law`: асфальт держал Specular 0. Теперь таблица из замера: где
   ездят машины (`nodes*.dat`, проезжая часть по числу полос × 5,4 м) над мощёной коллизией;
   `snpedtest1` — 94 % площади на проезжей части, тротуары — 0 %. LOD-модели коллизии не имеют и
   не мерятся: дальние LOD-дороги остаются сухими.
2. **Граф материала.** `ReflectRoad` × `MPC_GtaSun.WetRoadSurface` → Specular/Roughness lit-копий
   `M_GtaWorld*` подключены (`tools/ue_lit_materials.py`, `road_surface`); на исправленном кадре
   асфальт отражает — значит, параметры доходят до шейдера.
3. **Небо.** Лучи Lumen кончались на 200 м (`LumenMaxTraceDistance` по умолчанию), сфера неба —
   2 км: промах ничего не давал (Sky Light нет), серое небо не отражалось. Теперь пока отражения
   идут, `r.Lumen.TraceDistanceScale` = 10,5 (2,1 км). Цена не измерена.
4. **Lumen и туман/дождь.** Отражения в дождь идут: на кадре «после» видны небо на скользящих
   углах и машина в асфальте. Туман exe запечён в emissive копий, поэтому отражения тоже в тумане.
5. **Счётчик машин** — накопительный по вызовам; экземпляры принадлежат машине
   (`ASaVehicle::Materials`) и уходят с ней. Лог теперь: «car materials N live of M set»; на
   прогоне 25 с живых столько же, сколько выдано (машины ещё не удалялись). Утечки по коду нет;
   долгий прогон с удалением машин не делался.

Кадры (дождь 16, `-SaReflectionsWet=1`, камера 996,-1147,25.6 → 1060,-1147,22, d3d12):
`build\original-frames\bug341\before.png` (пакет main 700e9abc) и `after.png` (ветка 28506b9b на
контенте main).

**Предложение (решение владельца, не сделано).** Мокрый асфальт в жизни ещё и темнее сухого
(вода в порах снижает альбедо примерно вдвое), а F0 воды 0,02 даёт заметное отражение только на
скользящих углах. Сейчас диффуз и emissive копии не меняются с мокростью. Варианты: (а) затемнять
BaseColor/Emissive дорожных копий на долю `WetRoads` (нужна величина — замер по кадрам оригинала с
PS2/мобильными отражениями или по фото); (б) оставить как есть — отражение без смены цвета. Цвет
дороги exe на PC от `WetRoads` не меняется, поэтому (а) — новое отклонение и решается владельцем.

## Этап 3a. RT-GI и RT-AO поверх солнца (ADR 0196)

Сделано в коде (формулы, отвергнутое и полные замеры — ADR 0196):

1. Опции `gi` и `ao` (Off / RT; `-SaGlobalIllumination`, `-SaAmbientOcclusion`, `-SaGfx=gi:rt,ao:rt`),
   условия как у `reflections`: `light` = Sun/Sun RT и RT в запуске, иначе одна строка в логе.
   Ядро `sa::gi` (`GlobalIllumination.h`): выбор, переменные движка, баланс солнца. Хост
   `SaBootstrapGlobalIllumination.cpp`, `LogSaGlobalIllumination`.
2. GI — Lumen HW (`r.DynamicGlobalIlluminationMethod=1`). С отражениями ADR 0184 их лучи сохраняют
   hit lighting (`r.Lumen.HardwareRayTracing.LightingMode=2`), а `r.Lumen.TraceDistanceScale` отражений
   (2,1 км) теперь удлиняет и лучи GI.
3. AO: без GI — RTAO как static fraction на **весь** цвет (затемняет и цвет exe в emissive); с GI —
   short-range AO Lumen (HW), только на непрямой свет: RTAO при Lumen GI движок не считает.
4. **Предосвещение и GI.** Emissive lit-копий (цвет exe × (1 − k)) остаётся в сцене Lumen: убрать
   его можно только в материале. GI как есть даёт +0,7 % на свету и +4,1 % в тени — двойной свет.
   Под GI доля `k` = 0,42 и прямое солнце × 0,97: средняя яркость на свету и в тени та же, что без
   GI (Грув 12:00: +0,2 % / +1,5 %; 23:00: −1,2 % / −2,0 %), GI только перераспределяет свет. В
   закрытом интерьере GI светлее на 4–7 % (отскок стен). Материалы и контент не меняются.

**Гейт этапа 3a** (закрывает координатор):

- [x] ядро: `ctest -R "gi_behavior|graphics_settings|reflections|sun_light"`, 5 из 5 поломок пойманы;
- [x] игровой таргет собран `tools\build_branch.ps1` (ветка `claude/dazzling-nobel-d2b315`);
- [x] кадры off/on: Грув 12:00 и 23:00, дом CJ (area 3) 12:00 — `build\original-frames\rt-gi\`;
- [x] цена: `lscentre` 1440p, GPU p50 `sun` 4,23 → `gi` 7,19, `ao` 7,29, `gi+ao` 8,42 мс; `sunrt` 6,33 →
      `sunrt+gi+ao+reflections` 11,17 мс (по одному прогону);
- [ ] владелец смотрит кадры и решает, оставить ли баланс (средняя яркость как без GI) или
      дать GI светлее;
- [ ] RTAO зернистый (1 луч на пиксель): решить про `r.RayTracing.AmbientOcclusion.SamplesPerPixel`
      по цене;
- [ ] `-d3d11` с `gi:rt,ao:rt`: строка отката без падения — не проверено;
- [ ] сцена Lumen: карточки поверхностного кэша в куке не проверялись отдельно, GI на кадрах есть.

## Этап 3b. Стекло машин, вода, RT-тени локальных источников (ADR 0197)

Сделано в коде (подробности, отображения и шаги координатора — ADR 0197):

1. **Стекло машин и вода отражают** при `reflections:rt`. Lumen отражает на прозрачной
   поверхности только через front-layer translucency reflections: материалу нужны освещение
   «Surface ForwardShading» и Allow Front Layer Translucency
   (`UMaterial::IsTranslucencyWritingFrontLayerTransparency`). `tools/ue_rt_translucent_materials.py`
   делает две lit-копии рядом с родителями, не трогая их: `M_GtaCarVertex_Alpha_Lit` (все
   смешиваемые материалы машин) и `M_GtaWater_Lit` (поверхность воды; туман воды и дно — свои).
   В копии Emissive — цвет exe как был, BaseColor 0, Specular/Roughness из `ReflectionSurface` ×
   `MPC_GtaSun.Reflections`; у стекла env-map гасится там, где есть отражение (как у кузова).
   Хост берёт копию только пока отражения идут (`SaReflections::GlassParent`, `WaterSurfaceParent`)
   и ставит `r.Lumen.TranslucencyReflections.FrontLayer.Enable=1`. Стекло — `CarSurface` (те же флаги
   env-map exe), вода — `WaterSurface` (F0 0,02, roughness 0,08). Смешивание взвешивает отражение
   прозрачностью, как в exe оно взвешивало env-map. Без копий в Content — строка в логе, вид exe.
   **Не перенесено:** смешиваемые материалы мира (`M_GtaWorld_Alpha`: витрины, заборы).
2. **Опция `localshadows`** (Off / RT, «Street lamp and headlight shadows», `-SaLocalShadows`):
   в порте не было ни одного источника света Unreal — CPointLights в exe освещает повершинно только
   педов, машины и объекты, и ничего не отбрасывает тень. Теперь список CPointLights шага
   (`sa::localshadows::Select`) — до 8 точечных/прожекторных источников Unreal в 60 м от камеры с
   RT-тенями, ближние первыми, с интерполяцией между шагами. Фары: в exe свет фар — в центре машины
   (0x6E2753), RT-тень оттуда — кузов самой машины; источник Unreal сдвинут на 3 м вперёд по оси.
   Отображение спада, конуса и силы — в `LocalLightShadows.h`. Требует солнце (lit-копии) и RT.

**Гейт этапа 3b** (закрывает координатор; команды — ADR 0197, «Шаги координатора»):

- [x] ядро: `ctest -R "local_light_shadows|reflections|graphics_settings"` проходит, 6 намеренных
      поломок пойманы;
- [x] `ue_rt_translucent_materials.py` прогнан во временной копии `SaMaterials` (не в главном
      Content): 2 копии сохранены, кук с RT — 0 материалов без карты шейдеров;
- [x] игровой таргет собран `tools\build_branch.ps1` (a46f7c5c);
- [ ] `ue_rt_translucent_materials.py` прогнан в главном checkout, пакет `-Full`;
- [ ] кадры стекла и моря с копиями в пакете (до кука копий кадры «вкл» стекла/воды равны «выкл»);
- [x] источники фар и фонарей на кадре 23:00 (`build\original-frames\rt-local\street-23-*`): есть, но
      слабы — свет ложится на C × доля солнца (ADR 0197); сила — решение владельца;
- [x] цена `lscentre` вкл/выкл: 5,72 / 5,72 мс GPU p50, но днём без источников; ночная цена не измерена.

## Этап 3. Lumen GI

Самое далёкое от exe: GI добавляет свет и уводит палитру timecycle (исследование, «Цвета
timecycle»). Нужны: доля предосвещения, заменяемая GI (`BaseColor` ближе к чистой текстуре), sky
light из ambient timecycle вместо ambient в цвете, emissive окон и вывесок ночью, сцена в линейном
пространстве вместо байтов дисплея (`sky-dither.ru.md`), distance fields или HW RT карточки для
14 тыс. мешей. Отдельная опция «GI» поверх «Sun RT».

Гейт: палитра суток на кадрах 06:00/12:00/19:00/23:00 против exe в пределах, о которых договорились
с владельцем; цена GPU; без опции — кадр exe.

## Этап 4. DLSS 4.5 / DLAA

По пути вендорских плагинов ADR 0153 (`docs/notes/upscalers.ru.md`): плагин NVIDIA ставит
разработчик локально, в репозиторий и пакет он не входит (лицензия). Порт только ставит его
переменные (`r.NGX.DLSS.Enable`, `r.NGX.DLAA.Enable`); значения `aa:DLAA`, `upscaler:DLSS`,
`framegen:DLSS` уже есть и выключены, пока плагина нет. Для RT это главный рычаг цены: внутреннее
разрешение 67 % снимает около половины цены RT-эффектов. С RT нужен и Ray Reconstruction
(денойзер DLSS) — проверить, есть ли его переменная в плагине для 5.8.

Гейт: имена переменных подтверждены по документации плагина (сейчас — с форума NVIDIA);
DLAA/DLSS выбираются в меню на машине с плагином; кадр и цена против TSR.

## Пользовательский HLSL и RT (баг 338)

С `r.RayTracing=True` каждый материал компилируется ещё и в hit-шейдеры трассировки и path
tracer'а, а их DXC собирает как **HLSL 2021**: `?:`, `&&`, `||` только со скалярным условием.
Векторное условие в Custom-узле (`X <= 0.0031308 ? ... : ...` на float3) — ошибка компиляции,
материал уходит в кук без карты шейдеров, и игра рисует материал по умолчанию (чёрный мир первого
кука с RT). Правило для всех `tools/ue_*.py`: векторный выбор — `select(c, a, b)`, `and(a, b)`,
`or(a, b)` (`Engine/Shaders/Public/Platform.ush`, есть во всех шейдерах). Старый Content
переводит `tools/ue_material_hlsl2021.py`; `tools\material_compile_check.ps1` кукает
`Content\SaMaterials` с RT во временном проекте и падает на материале без карты шейдеров (сам
запускается после `run_content_scripts.ps1`, если тот сохранил материал). Подробности, найденные
ошибки и шаги — ADR 0180, раздел «Кук с RT потерял материалы».

## Что проверено и что нет

См. ADR 0180. Проверено: ядро и каталог (тесты, 5 поломок пойманы), исходники UE 5.8 из установки
(пути в ADR). **Не проверено:** кук с RT, запуск игры с RT, кадры, цена — для этого нужен полный
кук главного checkout (шаги координатора в ADR 0180).
