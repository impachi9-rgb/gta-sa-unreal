# ADR 0197: RT-отражения стекла машин и воды; RT-тени локальных источников (фары, фонари)

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** отклонение от exe

## Контекст

Этап 3b плана `docs/notes/ray-tracing.ru.md`. Этап 2 (ADR 0184, 0189) дал RT-отражения Lumen на
непрозрачных lit-копиях: дорогах и кузовах. Стекло машин (`M_GtaCarVertex_Alpha`, смешиваемый,
unlit, со своим env-map exe) и вода остались без отражений: Lumen отражает на прозрачной
поверхности только через front-layer translucency reflections, а для них нужен lit-материал.
Владелец (RTX 5070) просит ещё RT-тени фар и фонарей.

Что делает exe:

* Стекло — тот же конвейер `CCustomCarEnvMapPipeline::CustomPipeRenderCB` (0x5D9900), что и кузов:
  env-map прибавляется в пиксельной стадии до смешивания, поэтому вес env-map умножен на
  прозрачность (`car-envmap.ru.md`, `tools/ue_car_vertex_material.py`).
* Вода на PC (`CWaterLevel::RenderWater` 0x6EF650, `water.ru.md`) ничего не отражает:
  waterclear256 × цвет вершины, смешивание; вне квадрата камеры — два слоя с разным масштабом
  текстуры и альфой.
* `CPointLights` (`point-lights.ru.md`): список шага (фонари 2dfx, фары, стоп-сигналы, огонь,
  взрывы) освещает только педов, машины и объекты, нарисованные после него, повершинно: дополнительные
  направленные источники и `m_fDynamicLighting` (`GenerateLightsAffectingObject` 0x6FFBB0). Мир
  (здания, дороги) они не освещают, теней не отбрасывают; пятна фар на дороге — текстуры света
  `CShadows`. Свет фар в списке — в **центре машины** (`CVehicle::DoVehicleLights`, 0x6E2753:
  позиция матрицы, направление вперёд, радиус 20 м, белый), стоп-сигналы — 4 м позади, принадлежат
  машине. В порте источников Unreal не было ни одного.

## Решение

1. **Стекло и вода** (при `reflections:rt`, без нового значения опции):
   * `tools/ue_rt_translucent_materials.py` делает рядом с родителями, не меняя их,
     `/Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Lit` и `/Game/SaMaterials/Water/M_GtaWater_Lit`:
     DefaultLit, Translucent как родитель, Translucency Lighting Mode = Surface ForwardShading
     (`TLM_SurfacePerPixelLighting`), Allow Front Layer Translucency. Emissive — цвет exe без
     изменений, BaseColor 0, Metallic 0 (солнце стекло и воду не красит),
     `Specular = ReflectionSurface.r × Reflections`, `Roughness = lerp(1, ReflectionSurface.g,
     Reflections)` (`Reflections` — `MPC_GtaSun`, 1 пока отражения идут). У стекла env-map в
     пиксельной стадии × `(1 − ReflectionSurface.b × Reflections)`, как у кузова (ADR 0184): двух
     отражений нет. Один Custom-узел, скалярный (HLSL 2021, баг 338).
   * Хост: `SaReflections::GlassParent` отдаёт копию вместо `M_GtaCarVertex_Alpha` при создании
     машины (`SaVehicle.cpp`), `WaterSurfaceParent` — вместо `M_GtaWater` для поверхности
     (туман воды и дно — свои материалы, `SaBootstrapWater.cpp`). `ReflectionSurface` стекла ставит
     `SetCarMaterial` (имя копии кончается на `_Lit`) по `sa::reflections::GlassSurface` — F0 как у
     `CarSurface` (флаги и сила env-map exe), шероховатость 0,05 (стекло — зеркало; см. «Стекло» ниже);
     воды — `SetWaterMaterial` по `sa::reflections::WaterSurface`: F0 0,02 (Specular
     0,25), roughness 0,08 (как мокрая дорога «в лужах»; нормали сетки плоские — волны двигают только
     вершины, шероховатость заменяет рябь текстуры). Пока отражения идут —
     `r.Lumen.TranslucencyReflections.FrontLayer.Enable=1`.
   * **Сохранение энергии (после кука, кадр `beach-12`).** Unreal рисует прозрачное как
     `lerp(за ним, Emissive + R × F, Opacity)` (`BasePassPixelShader.usf`, `MATERIALBLENDING_TRANSLUCENT`;
     F — `EnvBRDFApprox` в `GetImageBasedReflectionLighting`). Если оставить цвет exe C и прозрачность
     A как есть, отражение неба ложится **поверх** цвета моря: к горизонту F → 1 и море светилось
     насыщенным голубым ярче неба (дальнее море exe 58/159/206, с отражением 109/255/255 — упор).
     Копия теперь берёт долю отражения F (та же `EnvBRDFApprox` по Specular/Roughness копии и
     вершинной нормали, × `Reflections`) и пишет `Opacity = A + (1 − A) F`,
     `Emissive = C (1 − F) A / Opacity`: итог `F × R + (1 − F) × lerp(за ним, C, A)` (с множителем
     Opacity при отражении, равным 1 там, где F велико) — отражение заменяет свою долю смешивания exe, а
     не добавляется к ней. У стекла так же: прозрачность больше не гасит отражение под косым углом.
     При `Reflections` 0 F = 0 — C и A родителя.
   * **Стекло (после второго кука, кадры `glass-glancing`).** Сначала стекло брало `CarSurface`, где
     шероховатость — от степени блика exe: у лобового Infernus (`vehiclegeneric256`, wave, specularity
     0,25) это 0,52 → упор 0,38, край трассировки Lumen: отражение размыто, а его вес EnvBRDF даже под
     скользящим углом не больше 0,29 (у зеркала 0,74). Кадры спереди и под скользящим углом — неба на
     стекле нет, копия при этом работает (env-map погашен, стекло чуть синее). Степень блика — форма
     блика солнца, а не гладкость стекла; `GlassSurface` берёт F0 env-map и шероховатость
     `kGlassRoughness` 0,05. Материалы не меняются.
   * Нет копии в Content или она не пишет передний слой — строка
     `Reflections: ... is not cooked ...` / `... does not write the front translucent layer ...`,
     стекло и вода как в exe. `-SaReflectionsNoGlass`, `-SaReflectionsNoWater` выключают по одному.
2. **Опция `localshadows`** (Off / RT, «Street lamp and headlight shadows», `-SaLocalShadows`,
   `-SaGfx=localshadows:rt`), Restart, Quality. Original, Modern по умолчанию, пресеты — Off. RT
   требует `light` = Sun / Sun RT (`needsSetting`, как отражения: свет ложится только на lit-копии)
   и RT в запуске (`IsValueAvailable`); иначе одна строка `Local shadows: ray-traced local lights are
   off: <why>` (`sa::localshadows::Choose`, солнце проверяется первым).
   * Ядро (`LocalLightShadows.h`): `Select` берёт из списка CPointLights шага точечные
     (`kPointLight`) и направленные (`kDirectional`) источники с цветом, чья освещённая сфера ближе
     радиуса бюджета к камере (`max(0, d − range)`), ближние первыми (при равенстве — ярче, затем
     порядок списка), не больше `maxLights`. Бюджет по умолчанию 8 источников в 60 м
     (`-SaLocalShadowsMax` до 16, `-SaLocalShadowsRadius` до 200 м): цена — один теневой луч на
     пиксель в радиусе каждого источника, ограничена при любой сцене (в списке exe до 32 источников).
     Анти-свет (`kAntiLight`) и только-туман — без аналога в Unreal, пропускаются.
   * Отображение (выбор этого отклонения): цвет — цвет CPointLights (уже с затуханием `AddLight`
     по расстоянию до камеры); сила — unitless без обратных квадратов, `π × 1`: поверхность под
     источником в полную силу получает BaseColor × цвет — нормировка солнца (`SunLight.h`), а
     BaseColor lit-копии — C × доля солнца; спад `(1 − x²)^0.74` — МНК-подгонка спада exe
     `min(1, 2(1 − x))` (худшее отклонение < 0,25, тест); направленный — прожектор с внешним конусом
     60° (cos 0,5, где `GenerateLightsAffectingObject` гасит свет), внутренним 0 (Unreal возводит
     линейную маску конуса в квадрат — в exe она линейна).
   * **Фары:** источник Unreal направленного света без владельца (фары) сдвинут на 3 м вперёд по оси
     (`-SaLocalShadowsHeadlightOffset`, 0 — место exe): из центра машины RT-тень — кузов самой
     машины. Длинная машина (автобус) частично затеняет свои фары.
   * Хост (`SaBootstrapLocalShadows.cpp`): после `RelightWithPointLights` шага — выбор; в кадре —
     пул `UPointLightComponent`/`USpotLightComponent` на одном акторе (Movable, unitless, без
     обратных квадратов, `CastRaytracedShadows = Enabled`, радиус источника 5 см, SpecularScale 0 и
     без непрямого/объёмного света, как солнце), позиции интерполированы между шагами (`Match`:
     тот же тип и владелец в 5 м). `r.RayTracing.Enable` — общий запрос `SaRayTracing`
     (новый пользователь `LocalShadows`). Солнце выключено руками — источники гаснут.
   * Повершинный свет CPointLights педов и машин exe остаётся и складывается с новыми источниками
     (строка в логе): на машине у фонаря света больше, чем в exe. Мир (здания, дороги) освещается
     источниками впервые.

## Отвергнутые варианты

- **Новое значение опции для стекла/воды** — отражения стекла и воды — то же решение «RT-отражения»,
  без отдельной цены выбора; выключаются ключами `-SaReflectionsNoGlass/-NoWater`.
- **RT-прозрачность Lumen** (`r.RayTracedTranslucency.Allowed`, `LumenReflectionTracing.cpp`) —
  трассирует и преломление всего прозрачного (дороже), а включённая отключает и
  `r.RayTracing.Translucency`, и front-layer отражения (справка переменной); front-layer —
  штатный путь отражений Lumen на стекле, остаётся единственным включённым.
- **ThinTranslucent** (модель затенения стекла) — меняет смысл BaseColor/Opacity (пропускание), вид
  при выключенных отражениях пришлось бы подбирать заново; DefaultLit с BaseColor 0 даёт цвет exe.
- **Lit-копия воды для тумана и дна** — у них нет отражения в задаче; копия только поверхности.
- **Вычесть свет CPointLights из повершинного освещения машин, когда есть источник Unreal** —
  меняет порт CPointLights (оракул `point_lights`) ради опции; двойной свет на машинах записан
  как отклонение.
- **Источник фары в центре машины, исключить машину из теней** — в Unreal нельзя исключить
  примитив из теней одного источника; без теней машины пропали бы и её тени от солнца.
- **Источники без бюджета (все 32 CPointLights)** — цена RT-теней растёт с числом источников и их
  радиусом без предела; бюджет ближних — привычная схема движков.

## Измеренный результат

Проверено: ядро — `ctest -R "local_light_shadows|reflections|graphics_settings|sun_light|point_lights"`
проходит, проверка DLL-интерфейса собрана; 6 из 6 намеренных поломок пойманы (анти-свет и туман
проходят в выбор, сдвиг фары назад, солнце не проверяется, вода шероховата 0,5, сортировка без
расстояния, `localshadows` включена в пресете). Скрипт материалов прогнан во **временном проекте**
с копией `Content\SaMaterials` главного checkout (`build\rt-translucent\project`, главный Content не
тронут): dry-run «would create» обе копии, прогон — «2 copies saved»; `material_compile_check.ps1
-Content <копия>` — 333 пакета, материалов без карты шейдеров 0, ошибок компиляции 0 (обе копии
скомпилированы для SM6 и SM5 с RT).

Игровой таргет `SaUnreal Win64 Development` собран `tools\build_branch.ps1` (a46f7c5c, 493 действия,
3,5 мин, новых предупреждений нет); пакет ветки — `tools\branch_package.ps1` (`build\package-branch3`,
контент main). Кадры (D3D12, 2560×1440, `port_ab_frames -Spectator -Rhi d3d12`) — в главном checkout
`build\original-frames\rt-local\`; там `-on` — **без** опции, `-off` — с ней (ключ идёт в «off»):

* `street-23` (Грув 23:00, Admiral с фарами `-SaVehicleLightsOn`, `localshadows`): в логе
  `1 point and 1 spot lights drawn of 2 candidates`, прожектор фары на 2483,0 (машина 2480, сдвиг
  3 м вперёд), точечный — фонарь 12 м, цвет 0,30/0,17/0,06. Разница кадров мала: средняя 0,28/255,
  1,5 % пикселей больше 6/255 (свет фары на дороге впереди). Причина: источник добавляет свет к
  BaseColor lit-копии = C × доля солнца (0,40), а C ночью тёмный (предосвещение exe). Тени есть
  там же, где свет, и так же слабы. Сила — решение владельца: `-SaLocalShadowsIntensity`
  (шаги координатора, п. 4).
* `windscreen-12`, `beach-12` (`reflections`): копии стекла и воды в пакете main не кукнуты — в логе
  `... M_GtaCarVertex_Alpha_Lit ... is not cooked`, `water as the executable`, стекло и вода «вкл»
  равны «выкл»; видно только отражение кузова (этап 2). Камера `windscreen-12` смотрит на заднее
  стекло. Кадры стекла и моря с копиями — шаг координатора 3 после кука.
* **После кука (main 0045e707, `build\original-frames\rt-local\after-cook\`):** вода отражает
  (`water reflects`), но к горизонту море — насыщенный голубой ярче неба: в пикселе 1700×650
  `beach-12` exe 58/159/206, с отражениями 109/255/255 (небо над горизонтом 70/206/255). Причина —
  отражение складывалось с цветом exe (см. «Сохранение энергии» выше), исправлено в скрипте
  материалов; новые кадры — после повторного прогона скрипта и кука (шаги координатора). Камера
  `windscreen-12` смотрела на заднее стекло: новая — спереди машины на лобовое
  (`2487.8,-1665,15.6` → `2493,-1668,14.4`; heading 60°, вперёд `(−sin h, cos h)`).
  Новый скрипт прогнан во временном проекте (`build\rt-translucent\project`): «2 copies saved»,
  `material_compile_check.ps1 -Content <копия>` — 333 пакета, 0 без карты шейдеров, 0 ошибок.
  Кук своей копии Content для кадров не делался: на D 13,8 ГБ свободно.
* **Стекло, кадры `build\original-frames\rt-local\glass-*` (Infernus, 12:00, камера спереди
  низко `ws-low` и сбоку-спереди под скользящим углом `ws-diag`).** Копия стекла в кадре работает:
  при `-ExecCmds="r.Lumen.TranslucencyReflections.FrontLayer.Enable 0"` (`glass-frontlayer-test`)
  лобовое тёмное (среднее 9/9/8), со слоем — 16/19/22 и видны отражённые провода: front-layer
  отражение доходит до стекла. Сила мала по делу: F0 лобового — сила env-map exe (wave 24/255 →
  F0 0,08, упор), а смешивание exe тоже умножало env-map на альфу стекла 0,5; в байтовом
  пространстве дисплея небо не ярче 1, и 8 % неба — это 10–20/255 синевы. Шероховатость 0,05
  (`GlassSurface`) против 0,38 (`CarSurface`) прибавила +1,5…+5/255 и чёткость (`glass-glancing`
  против `glass-mirror`, оба «вкл»). Стекло ярче exe — отдельное решение владельца (F0 выше
  силы env-map — отклонение от exe), не сделано.
* Ensure `StaticMesh ... missing RayTracingProxy` (`StaticMeshSceneProxy.cpp:385`) — во всех шести
  прогонах, и без опций этой ветки: не отсюда.

Цена, `perf_routes -Routes lscentre` (1440p, D3D12, 1 прогон), `light:sun,reflections:rt` против того
же с `localshadows:rt`: GPU p50 5,72 / 5,72 мс, кадр p50 6,07 / 6,08, p99 6,94 / 6,98 мс. Маршрут
идёт в 12:00, и список CPointLights там пуст (`0 candidates`): это цена «опция включена, источников
нет», а не цена RT-теней. Цена 8 источников ночью **не измерена**: `perf_routes` ставит
`-SaClock=12:00` первым, переопределить нечем (нужен ключ часов маршрута в `perf_routes.ps1`).

## Шаги координатора (главный checkout, после слияния)

1. `tools\run_content_scripts.ps1 "ue_rt_translucent_materials.py --dry-run"` — ожидание: «would
   create /Game/SaMaterials/Peds/M_GtaCarVertex_Alpha_Lit from ... (two-sided True, env map gated
   True)», «would create /Game/SaMaterials/Water/M_GtaWater_Lit from ... (two-sided False, env map
   gated False)», «dry run, nothing saved». Затем `tools\run_content_scripts.ps1
   ue_rt_translucent_materials.py` — «2 copies saved»; прогон сам вызовет
   `tools\material_compile_check.ps1` (0 без карты шейдеров). Ошибка «MPC_GtaSun has no
   Reflections» — сначала `ue_lit_materials.py` (ADR 0184).
2. `tools\package.ps1 -Full` (кук двух копий).
3. Кадры стекла и моря днём, выкл/вкл (`-on` — с отражениями):
   ```
   tools\port_ab_frames.ps1 -Package build\package-play -Rhi d3d12 -Res 2560x1440 -Out build\original-frames\rt-local\after-cook2 -Spectator -Extra "-SaNoScripts -SaNoPopulation -SaGfx=light:sun -SaVehicle=infernus -SaVehicleAt=2493,-1668,60,13.9" -On "-SaReflections" -Shots 'windscreen-12|12:00|2487.8,-1665,15.6|2493,-1668,14.4','beach-12|12:00|330,-1830,12|330,-1990,0'
   ```
   В логе «-on»: `Reflections: ... water reflects`, `(N of them glass)` с N > 0. Смотреть: на
   лобовом стекле отражение неба и окружения вместо env-map; море к горизонту не ярче неба над ним
   (пиксель 1700×650 был 109/255/255), у берега — пирс.
   После изменения скрипта (энергия, повторный прогон): `tools\run_content_scripts.ps1
   "ue_rt_translucent_materials.py --dry-run"` — «would replace» обе копии; затем без `--dry-run` —
   «2 copies saved» (копии пересоздаются из родителей), `tools\package.ps1 -Full`, кадры командой выше.
4. Решение владельца по виду: сила света `localshadows` (`-SaLocalShadowsIntensity`), бюджет 8/60 м.

## Как вернуть поведение exe / выключить

`reflections:off` — стекло и вода как в exe (хост не берёт копии и не трогает переменные);
`-SaReflectionsNoGlass`, `-SaReflectionsNoWater` — по одному. `localshadows:off` (по умолчанию,
Original) — ни одного источника Unreal. Убрать копии из Content:
`tools\run_content_scripts.ps1 "ue_rt_translucent_materials.py --remove"` (хост пишет, что их нет).

## Где код

- Ядро: `Source/SaGameCore/Public/LocalLightShadows.h`, `Private/LocalLightShadows.cpp`;
  `Reflections.h/.cpp` (`WaterSurface`); каталог `GraphicsSettingsCatalog.cpp` (`localshadows`);
  тесты `tests/local_light_shadows_behavior.cpp`, `tests/reflections_behavior.cpp` (`Water`),
  `tests/graphics_settings_behavior.cpp` (`RayTracedLocalShadows`)
- Хост: `Source/SaUnreal/Private/SaBootstrapLocalShadows.cpp`, `SaLocalShadows.h`,
  `SaBootstrapReflections.cpp` и `SaReflections.h` (`GlassParent`, `WaterSurfaceParent`,
  `SetWaterMaterial`), `SaVehicle.cpp`, `SaBootstrapWater.cpp`, `SaRayTracing.h/.cpp`
  (`EUser::LocalShadows`), `SaGraphicsOptions.cpp`, `SaBootstrapGameMode.cpp/.h`
- Материалы: `tools/ue_rt_translucent_materials.py`; кадры: `tools/port_ab_frames.ps1 -Rhi d3d12`
- План: `docs/notes/ray-tracing.ru.md`, этап 3b
