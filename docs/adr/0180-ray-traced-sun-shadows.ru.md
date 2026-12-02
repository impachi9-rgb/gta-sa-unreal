# ADR 0180: Поддержка трассировки лучей и RT-тени солнца («Sun RT»)

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** отклонение от exe

## Контекст

Владелец (RTX 5070) просит RTX как опции Modern graphics. Рендерер с ADR 0159 только отложенный,
D3D12 SM6: в логе на его карте «D3D12 ray tracing tier 1.1 and bindless resources are supported»,
но проект собран с `r.RayTracing=False` (CSV: `raytracing="0"`). В exe ни солнечного света, ни
RT нет: тени — стенсильные объёмы и тени педов (ADR 0155). Солнце с CSM-тенями уже есть как
опция «Sun» (ADR 0155). План этапов и их гейты — `docs/notes/ray-tracing.ru.md`; это этап 1.

## Решение

1. **RT в пакете, выключен на ходу.** `r.RayTracing=True` и `r.SkinCache.CompileShaders=True`
   (`Config/DefaultEngine.ini`; без кэша скинов при RT движок падает фатальной ошибкой,
   `RenderCore/Private/RenderUtils.cpp`, скелетных мешей в порте нет). `r.RayTracing.EnableOnDemand`
   по умолчанию 1 → режим `Dynamic`; `r.RayTracing.Enable=0` в профиле устройства `Windows`
   (`Config/DefaultDeviceProfiles.ini`): BLAS не строятся, TLAS не обновляется
   (`Engine/Private/Rendering/RayTracingGeometryManager.cpp`: геометрия RT строится только при
   `IsRayTracingEnabled()`). Профиль, а не `[ConsoleVariables]`: приоритет `SetByDeviceProfile` ниже
   `SetByGameOverride`, которым хост её включает, а `SetByConsoleVariablesIni` выше.
   Параметры сцены RT — значения движка, записанные явно: отбрасывание инстансов дальше 300 м или
   меньше 1° (`r.RayTracing.Culling 3`, `Radius 30000`), any-hit шейдеры masked-материалов в лучах
   тени (`r.RayTracing.Shadows.EnableMaterials 1`), прозрачные не отбрасывают
   (`r.RayTracing.Shadows.Translucency 0`). Мир — `UInstancedStaticMeshComponent` на модель
   (`r.RayTracing.Geometry.InstancedStaticMeshes` 1 по умолчанию): один BLAS на меш, инстансы — в TLAS.
2. **Значение «Sun RT» опции `light`** (Off / Sun / Sun RT; ключи `-SaSunLight -SaSunRayTraced`,
   `-SaGfx=light:sunrt`). Original, Modern по умолчанию (Off) и пресеты (Ultra = Sun) не меняются.
   Описание говорит, что нужно: карта с RT (NVIDIA RTX, AMD RX 6000+) и Direct3D 12. В меню значение
   доступно только при `GetRayTracingMode() != Disabled` (`FSaGraphicsOptions::IsValueAvailable`).
3. **Хост солнца** (`SaBootstrapSunLight.cpp`) выбирает тени при создании света
   (`sa::sunlight::ChooseShadows`, ядро, тест `sun_light_behavior`):
   * RT: `CastRaytracedShadow = Enabled`, **0 каскадов** (проход глубины CSM не рисуется; RT-свет
     считается затенённым без карт теней, `ShadowRendering.cpp`, `CheckForProjectedShadows`),
     дальность тени 300 м — тень направленного света гаснет на её дальности и в RT
     (`DirectionalLightComponent.cpp`, `GetDirectionalLightDistanceFadeParameters`), а дальше 300 м
     отбрасывающих нет в сцене RT; полутень — угловой размер солнца 0,5357° (`-SaSunAngle`);
     `r.RayTracing.Enable=1` на уровне игры.
   * Без RT в запуске (D3D11, нет DXR, пакет без RT): каскады ADR 0155, одна строка
     `ray-traced shadows need a ray tracing card ...`.
   * Опция выключена на ходу (`SaSunLight::SetOn(false)`) — `r.RayTracing.Enable` обратно 0.
4. **Lit-копии** (`tools/ue_lit_materials.py`): дальний клип в непрозрачности получает глубину 0 и в
   трассировке (Ray Tracing Quality Switch за Shadow Pass Switch): any-hit шейдер считает глубину
   попадания от камеры (`RayTracingMaterialHitShaders.usf`, `TranslatedWorldPositionToSvPosition`),
   и в дождь (клип ~100 м) отбрасывающий за клипом вырезал бы себя из тени. Новых родителей нет: все
   непрозрачные и alpha-test родители мира, педов и машин уже имеют копии.

## Отвергнутые варианты

- **RT включён всегда (`r.RayTracing.Enable=1`)** — BLAS всех мешей и обновление TLAS каждый кадр
  даже без RT-эффекта; цель этапа — «ничего не стоит без опции».
- **`r.RayTracing.EnableOnDemand=0`** (RT решается при старте) — то же по цене, но без переключения
  на ходу, а меню и сценарии переключают опции.
- **Отдельная опция «RT shadows» рядом с `light`** — имела бы смысл только при `light=Sun`; третье
  значение той же опции не даёт выбрать бессмысленное сочетание и не требует зависимостей в реестре.
- **Оставить каскады вместе с RT** — двойная работа: RT-свет каскады не использует.
- **`r.RayTracing.Shadows.Translucency=1`** ради `M_GtaWorld_Alpha` (модели noZBufferWrite) —
  движок называет его «very expensive»; эти модели редки. Проверка цены — `-dpcvars=`.

## Измеренный результат

**Не измерено.** RT-шейдеры появляются только после полного кука главного checkout, а worktree
кукать не может. Проверено: ядро (`ctest -R "sun_light|graphics_settings"`, 5 из 5 намеренных
поломок пойманы: каскады при RT, флаг отката, дальность RT, RT без доступности, ключ значения);
игровой таргет `SaUnreal Win64 Development` собран (`tools\build_branch.ps1`, a6369494). Редактор (DLL ядра) не собирался.

## Шаги координатора (главный checkout, после слияния)

1. `tools\run_content_scripts.ps1 "ue_lit_materials.py --dry-run"`, затем
   `tools\run_content_scripts.ps1 ue_lit_materials.py` — заодно пересоздаёт копии из нынешних
   родителей (их с тех пор меняли `ue_world_alphatest_dither.py` и `ue_world_no_prelight.py`;
   в Content главного checkout нет копий `M_GtaPedVertex_AlphaTest`, и нет самого
   `M_GtaWorld_AlphaTestOpaque` — его делает `ue_world_blend_modes.py`). Ожидание: «N copies saved»,
   0 ошибок; ошибка соединения `RayTraced` — имя пина, скрипт пробует `RayTraced` и `Ray Traced`.
2. `tools\package.ps1 -Full -CleanCook` — RT-шейдеры SM6 и hit-группы всех материалов (холодная
   компиляция дольше обычного кука, дальше DDC). Урок ADR 0159 / `34d91032`: кук идёт на Null RHI с
   `r.CreateShadersOnLoad=0` профиля `WindowsEditor`; RT-шейдеры там не создаются
   (`ShaderResource.cpp` регистрирует их только при `GRHISupportsRayTracing`), падения рабочих
   графов это не повторяет — если кук упадёт в `ShaderResource.cpp`, это первое, что смотреть.
3. PSO: `tools\record_pso.ps1 -Clean` и `tools\package.ps1 -Full`, если после шага 2 на маршрутах
   появились рывки компиляции PSO (включение RT могло поменять ключи шейдеров базового прохода).
   RT-пайплайн (hit-группы) собирается при первом включении RT и в кэш PSO не входит.
4. Замер (короткий, GPU-замок берёт скрипт):
   ```
   tools\perf_routes.ps1 -Game build\package-play\Windows\SaUnreal.exe -Label rt-off -Routes lscentre,fastdrive
   tools\perf_routes.ps1 -Game build\package-play\Windows\SaUnreal.exe -Label sun-csm -Routes lscentre,fastdrive -Extra "-SaGfx=light:sun"
   tools\perf_routes.ps1 -Game build\package-play\Windows\SaUnreal.exe -Label sun-rt -Routes lscentre,fastdrive -Extra "-SaGfx=light:sunrt"
   python tools\perf_routes_report.py build\perf-routes\rt-off build\perf-routes\sun-csm build\perf-routes\sun-rt
   ```
   `rt-off` сравнить с последним ночным замером (цена «RT в пакете, выключен»). В логе `sun-rt`:
   `Ray tracing is enabled (dynamic)`, `Sun light: shadows ray traced to 300 m (0 cascades)`,
   `Ray tracing: asked for sun shadows (r.RayTracing.Enable is 1)` (`LogSaRayTracing`, с ADR 0184; раньше `Sun light: ray tracing on`).
5. Кадры одного вида, CSM против RT:
   ```
   tools\port_ab_frames.ps1 -Package build\package-play -Out build\frames\rt-shadows -Extra "-SaNoScripts -SaNoPopulation -SaGfx=light:sun" -Off "-SaSunRayTraced" -Shots 'grove-12|12:00|2500,-1676,17|2508,-1666,13','trees-12|12:00|2290,-1362,40|2200,-1380,22','grove-19|19:00|2500,-1676,17|2508,-1666,13'
   ```
   (`-off` — с RT, `-on` — CSM.) Затем заполнить «Измеренный результат» и цену значения «Sun RT»
   в каталоге.
6. `-d3d11 -SaGfx=light:sunrt`: строка отката, каскады, без падения.

## Кук с RT потерял материалы (баг 338) и проверка компиляции

Первый чистый кук с `r.RayTracing=True` сохранил мир, педов и машины без карты шейдеров («Cooking
a material resource (in M_GtaWorld hierarchy) that doesn't have a valid ShaderMap»), игра
рисовала всё материалом по умолчанию: чёрный мир, 12 FPS. Координатор вернул `r.RayTracing=False`.

**Причина** (кук одних `Content\SaMaterials` во временном проекте с RT, 2026-12-03): не экранный
код (SvPosition, `View.TemporalAAParams` компилируются в hit-шейдерах), а HLSL 2021. С RT кук
строит для каждого материала hit-шейдеры (`RayTracingMaterialHitShaders.usf`,
`PathTracingMaterialHitShader.usf`), а DXC собирает их как HLSL 2021: там `?:` и `&&` требуют
скалярного условия. Растровые шейдеры (HLSL 2018) векторное условие принимали. 36 материалов,
166 ошибок пяти видов:

- `TexS/ColS/DayS/EnvS = X <= 0.0031308 ? X * 12.92 : 1.055 * pow(X, 1.0 / 2.4) - 0.055;`
  (float3, кодирование sRGB; мир, педы, машины, FX, короны, вода и копии `_Lit`);
- `Inside *= (Stencil > 0.5 && Stencil < 1.5) ? 0.0 : 1.0;` (декали теней педов, Stencil — вектор).

**Решение.** Те же выражения в форме HLSL 2021: `select(X <= 0.0031308, ..., ...)` и
`select(and(Stencil > 0.5, Stencil < 1.5), 0.0, 1.0)`. `select`/`and` определены в
`Engine/Shaders/Public/Platform.ush` для всех шейдеров, растровые тоже; вычисляют то же самое
(векторный `?:` HLSL 2018 считает обе ветви и выбирает по компонентам). Генераторы
(`ue_world_import.py`, `ue_world_day_colours.py`, `ue_ped_import.py`, `ue_ped_vertex_material.py`,
`ue_car_vertex_material.py`, `ue_ped_shadow_materials.py`) пишут новую форму; готовый Content
переводит `tools/ue_material_hlsl2021.py` (идемпотентен, `--dry-run`, `--audit`). Исключать
материалы из BVH не понадобилось.

**Инструмент.** `tools\material_compile_check.ps1` кукает папки `Content\` (по умолчанию
`SaMaterials`, только чтение) во временном проекте `build\material-check\project` с настройками
рендера из `Config/DefaultEngine.ini` и `r.RayTracing=True` (`-AsConfigured` — как в конфиге) и
падает на материале без карты шейдеров, с ошибкой компиляции и её строкой. Проект отдельный, так
что `Saved\Cooked`, `Saved\Shaders` и ключи шейдеров главного checkout не трогаются, и проверку
можно гонять во время кука. Запускается сам: в конце `tools\run_content_scripts.ps1`, если скрипты
сохранили материал в `Content\SaMaterials` (`-NoMaterialCheck` — пропустить), и шагом
`tools\setup_content.ps1` после проходов материалов. Отвергнуто: `r.ShaderDevelopmentMode` и
ShaderCompileWorker вручную (нет итога «какой материал остался без карты»); Python
`recompile_material` (компилирует для платформы редактора, без решения кука, и на Null RHI);
кук главного проекта с `-CookDir` (пишет в `Saved\` главного checkout, в том числе
`ShaderStableInfo-*.shk`, которые нужны `record_pso.ps1`).

**Проверено:** временный проект с копией `Content\SaMaterials` главного checkout (2026-12-03):
`material_compile_check.ps1` на Content главного checkout — 36 материалов без карты шейдеров,
166 ошибок пяти видов (4 мин); на копии после `ue_material_hlsl2021.py` (94 строки в 36
материалах) — 0 материалов без карты, 0 ошибок, 72 карты шейдеров скомпилированы заново с
`r.RayTracing:1` (1,3 мин, глобальные RT-шейдеры уже в DDC). Сам Content главного checkout не
менялся. **Не проверено:** полный кук игры с RT, игра с RT, кадры; материалы вне
`Content\SaMaterials` (экземпляры со своими статическими параметрами, если появятся) проверка
не кукает — `-Dir`.

### Шаги координатора после бага 338 (главный checkout)

1. `tools\run_content_scripts.ps1 "ue_material_hlsl2021.py --dry-run"` — ожидание
   «94 line(s) in 36 material(s)» (или больше, если с тех пор появились копии).
2. `tools\run_content_scripts.ps1 ue_material_hlsl2021.py` — в конце прогон сам вызовет
   `tools\material_compile_check.ps1`; ожидание: «materials without a shader map: 0», exit 0.
3. Слить коммит «r.RayTracing=True again» этой ветки (или вернуть строку руками), затем
   шаги 2-6 выше (`tools\package.ps1 -Full -CleanCook` и дальше). В логе кука не должно быть
   «doesn't have a valid ShaderMap».

## Как вернуть поведение exe / выключить

Опция по умолчанию выключена: без `light:sunrt` / `-SaSunRayTraced` ничего не трассируется
(`r.RayTracing.Enable` 0). Значения «Off» и «Sun» — как до этапа. Убрать RT из пакета:
`r.RayTracing=False` в `Config/DefaultEngine.ini` и полный кук; хост тогда откатывает «Sun RT» к
каскадам. `r.RayTracing.Enable=0`, удержанный выше уровня игры (строка `[ConsoleVariables]`, `-ini:Engine:[ConsoleVariables]:r.RayTracing.Enable=0`, консоль), тоже даёт откат к каскадам: хост сначала включает
RT и, если переменная осталась 0, выбирает каскады.

## Где код

- Ядро: `Source/SaGameCore/Public/SunLight.h`, `Private/SunLight.cpp` (`ChooseShadows`),
  `Private/GraphicsSettingsCatalog.cpp`; тесты `tests/sun_light_behavior.cpp`,
  `tests/graphics_settings_behavior.cpp`
- Хост: `Source/SaUnreal/Private/SaBootstrapSunLight.cpp`, `SaSunLight.h`, `SaGraphicsOptions.cpp`
- Конфиг: `Config/DefaultEngine.ini`, `Config/DefaultDeviceProfiles.ini`
- Материалы: `tools/ue_lit_materials.py`; HLSL 2021: `tools/ue_material_hlsl2021.py`;
  проверка компиляции: `tools/material_compile_check.ps1` (вызовы в `tools/run_content_scripts.ps1`,
  `tools/setup_content.ps1`)
- План: `docs/notes/ray-tracing.ru.md`; солнце: ADR 0155, `docs/notes/sun-light.ru.md`
