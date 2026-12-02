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
   `Sun light: ray tracing on (r.RayTracing.Enable is 1)`.
5. Кадры одного вида, CSM против RT:
   ```
   tools\port_ab_frames.ps1 -Package build\package-play -Out build\frames\rt-shadows -Extra "-SaNoScripts -SaNoPopulation -SaGfx=light:sun" -Off "-SaSunRayTraced" -Shots 'grove-12|12:00|2500,-1676,17|2508,-1666,13','trees-12|12:00|2290,-1362,40|2200,-1380,22','grove-19|19:00|2500,-1676,17|2508,-1666,13'
   ```
   (`-off` — с RT, `-on` — CSM.) Затем заполнить «Измеренный результат» и цену значения «Sun RT»
   в каталоге.
6. `-d3d11 -SaGfx=light:sunrt`: строка отката, каскады, без падения.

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
- Материалы: `tools/ue_lit_materials.py`
- План: `docs/notes/ray-tracing.ru.md`; солнце: ADR 0155, `docs/notes/sun-light.ru.md`
