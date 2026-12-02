# ADR 0184: RT-отражения (Lumen HW без Lumen GI) на мокрых дорогах и машинах

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** отклонение от exe

## Контекст

Этап 2 плана `docs/notes/ray-tracing.ru.md`. Этап 1 (ADR 0180) дал пакет с `r.RayTracing=1`, RT
выключенным на ходу (`r.RayTracing.Enable=0` в профиле устройства), и «Sun RT». Владелец (RTX 5070,
~156 FPS с «Sun RT») просит отражения. В exe на PC отражения — только env-map машин
(`CCustomCarEnvMapPipeline`, `car-envmap.ru.md`) и отражённый проход воды (`water.ru.md`); мокрый
асфальт ничего не отражает. Шероховатости и specular в данных SA нет.

В UE 5.8 отдельного `RayTracingReflections` нет, только Lumen Reflections. Без Lumen GI они работают
в режиме «standalone»: `ShouldRenderLumenReflections` (`Renderer/Private/Lumen/LumenReflections.cpp`)
требует `ReflectionMethod == Lumen` вида (его кадр берёт из `r.ReflectionMethod` каждый кадр,
`Engine/Private/SceneView.cpp`, `StartFinalPostprocessSettings`), `r.Lumen.Reflections.Allow`, и
либо Lumen GI, либо HW RT отражений с hit lighting (`UseHardwareRayTracedReflections` +
`IsHardwareRayTracedHitLightingSupported`); для standalone hit lighting включается сам
(`LumenHardwareRayTracing::GetHitLightingMode`). Сцена Lumen есть всегда (`DefaultLumenSceneData`
создаётся при `r.Lumen.Supported`=1, значение движка), платформа SM6 deferred подходит
(`DoesPlatformSupportLumenGI`).

## Решение

1. **Опция `reflections`** (Off / RT; `-SaReflections`, `-SaGfx=reflections:rt`), Restart, Quality.
   Original, Modern по умолчанию и пресеты — Off (пресеты не трогают: машина пресета может не
   уметь RT). Значение RT:
   * требует `light` = Sun или Sun RT: новое общее поле реестра `Value::needsSetting/needsValues`
     и `sa::gfx::ValueNeedsMet`; экран настроек пропускает значение, пока условие не выполнено в
     редактируемом профиле. Причина: отражения ложатся только на lit-копии материалов солнца —
     у unlit-материала нет specular;
   * доступно только при `GetRayTracingMode() != Disabled` (`FSaGraphicsOptions::IsValueAvailable`,
     как «Sun RT»);
   * выбранное всё же (ini, `-SaGfx=`) без солнца или без RT откатывается к «нет отражений» с одной
     строкой `Reflections: ray-traced reflections are off: <причина>` (`sa::reflections::Choose`,
     сначала проверяется солнце).
2. **Хост** (`SaBootstrapReflections.cpp`, `SaReflections.h`): пока отражения идут —
   `r.ReflectionMethod=1`, `r.Lumen.Reflections.MaxRoughnessToTrace=0.4` (значение движка по
   умолчанию из пост-процесса, записанное явно: на нём держится зажим ядра), запрос
   `r.RayTracing.Enable` через новый общий `SaRayTracing::Request` (переменная 1, пока её просит
   хоть один пользователь: тени солнца или отражения; раньше её держал только хост солнца).
   Lumen GI (`r.DynamicGlobalIlluminationMethod`) остаётся 0. Солнце выключено руками — отражения
   гаснут с ним (переменные обратно, `MPC_GtaSun.Reflections` 0). Без опции файл ничего не трогает.
3. **Материалы** (`tools/ue_lit_materials.py`, lit-копии ADR 0155; без опции Specular 0 и
   Roughness 1, как было):
   * **Машины** (`M_GtaCarVertex[_AlphaTest]_Lit`): `Specular = ReflectionSurface.r × Reflections`,
     `Roughness = lerp(1, ReflectionSurface.g, Reflections)`; сила env-map в пиксельной стадии
     (`EnvParams.xy`) × `(1 − ReflectionSurface.b × Reflections)` — отражающий материал теряет свой
     env-map, двух отражений нет. `ReflectionSurface` ставит хост машин (`SaVehicle.cpp`) по
     `sa::reflections::CarSurface`:
     - сила отражения при нормальном падении — как у env-map exe при `gSpecIntensity` 1: EnvCam
       прибавляет env × shininess/255 (TFACTOR, 0x5D9B4A), EnvWave смешивает с 24/255 (0x5D9CB8;
       волна побеждает); `Specular = сила / 0.08` с зажимом 1 (диэлектрик, F0 ≤ 0.08; обычный
       shininess машин 0.09 → 22 уже даёт 1). Только блик без env — F0 0.04 (Specular 0.5), env-map
       не трогается. Ни env, ни блика — нет отражения (как в exe);
     - шероховатость из степени блика exe (`power = specularity × 100`, 0x5D9900) обычным
       соответствием Фонга и микрограней: α = √(2/(power+2)), roughness = √α, зажим 0.05..0.38
       (ниже 0.4: Lumen трассирует только до неё, а без Lumen GI и небесного света дальше
       отражения нет вовсе). Env без блика — 0.2 (env-map exe — небо 128 px, читаемое зеркало).
   * **Дороги** (копии `M_GtaWorld`, `_AlphaTest`, `_AlphaTestOpaque`):
     `Specular = ReflectRoad × WetRoadSurface.r`, `Roughness = lerp(1, WetRoadSurface.g, ReflectRoad)`.
     `ReflectRoad` = 1 хост ставит общей копии экземпляра, чья `BaseColorTexture` — дорожная по
     имени (`sa::reflections::IsRoadTextureName`: части road/freeway/hiway/highway/tarmac/asphalt/
     junction/crossing/carpark, без dirt/grass/sand/gravel/sign/wall/verge/edge/roadside/wideside/
     rail/wheel/font/ruff; из 5135 имён текстур конвертированного Content 188 с дорожной частью,
     156 считаются дорогой). `MPC_GtaSun.WetRoadSurface` — `sa::reflections::WetRoadSurface` от
     `CWeather::WetRoads` каждый кадр: плёнка воды, Specular 0.25 × wet (F0 воды 0.02),
     roughness от 0.38 (чуть мокро) до 0.08 (лужи); сухо — (0, 1), отражения нет.
   * Новый Custom-узел один (ворота env-map машин), только скалярная арифметика — HLSL 2021
     (баг 338).
4. **Не перенесено, одна строка в логе:** стёкла машин и прочие смешиваемые материалы машин
   (`M_GtaCarVertex_Alpha` остаётся unlit со своим env-map exe; для отражений Lumen front-layer
   translucency нужна lit-копия с Surface Forward Shading и проверка её цены — отдельная работа);
   вода (свой отражённый проход exe). `M_GtaWorld_Alpha` (окна домов, смешиваемые) — без отражений.

## Отвергнутые варианты

- **Lumen GI вместе с отражениями** — этап 3: GI уводит палитру timecycle; отражения должны жить без
  него.
- **SSR (`r.ReflectionMethod=2`)** — дёшево, но только экранное: машина, уходящая из кадра, теряет
  отражение, края экрана пустые. Владелец просил RT.
- **Отражения поверх env-map машин** — два отражения одного неба; env-map гасится воротами.
- **Флаг отражений через статический переключатель материала** — две перестановки шейдеров на копию
  ради 0/1; параметр коллекции дешевле и переключается на ходу.
- **Дорога по типу поверхности коллизии** (`SURFACE_TARMAC`…) — материал рендера с коллизией не
  связан; имя текстуры — единственный признак в материале.
- **Specular для всех lit-копий мира** — мокрым были бы стены и крыши; в SA мокрыми делаются только
  дороги (`CWeather::WetRoads` влияет на сцепление и брызги, `VehicleFx.cpp`).

## Измеренный результат

**Не измерено:** нужны кук главного checkout с новыми копиями и запуск с RT (шаги ниже). Проверено:
ядро — `ctest -R "reflections|graphics_settings|sun_light"` проходит, проверка DLL-интерфейса
собрана; 5 из 5 намеренных поломок пойманы (солнце не проверяется при RT, env-map не гасится у
EnvCam, шероховатость мокрой дороги наоборот, бордюры «edge» как дорога, условие `needs` не
проверяется). Игровой таргет `SaUnreal Win64 Development` собран `toolsbuild_branch.ps1` (309408a7, 485 действий, без новых предупреждений); редактор (DLL ядра) не собирался — его ловушки экспорта проверяет `sa_core_dll_interface_check`, он собран. Не проверено: компиляция копий в
редакторе, кук с RT, кадры, цена GPU; промахи лучей (небо — сфера 2 км вокруг камеры, `FollowSky`;
войдёт ли она в сцену RT при `r.RayTracing.Culling 3`, неизвестно — без неё промах даёт чёрное, то
есть ничего не прибавляет).

## Шаги координатора (главный checkout, после слияния)

1. `tools\run_content_scripts.ps1 "ue_lit_materials.py --dry-run"` — ожидание: «would add
   Reflections, WetRoadSurface to /Game/SaMaterials/MPC_GtaSun», затем
   `tools\run_content_scripts.ps1 ue_lit_materials.py` — «N copies saved», 0 ошибок; в конце прогон
   сам вызовет `tools\material_compile_check.ps1` («materials without a shader map: 0»). Ошибка
   «no pixel stage Custom node (Tex, Params)» значит, что `M_GtaCarVertex` старше
   `ue_car_vertex_material.py` — сначала прогнать его.
2. `tools\package.ps1 -Full` (кук копий и MPC; RT-шейдеры уже в DDC с этапа 1). Если после него на
   маршрутах рывки PSO — `tools\record_pso.ps1 -Clean`, `tools\package.ps1 -Full`.
3. Без опции — цена «ничего»: `tools\perf_routes.ps1 -Game build\package-play\Windows\SaUnreal.exe
   -Label refl-off -Routes lscentre,fastdrive -Extra "-SaGfx=light:sun"` против прошлого замера
   `sun-csm`; в логе нет `LogSaReflections`.
4. С опцией:
   ```
   tools\perf_routes.ps1 -Game build\package-play\Windows\SaUnreal.exe -Label refl-rt -Routes lscentre,fastdrive -Extra "-SaGfx=light:sun,reflections:rt -SaReflectionsWet=1"
   python tools\perf_routes_report.py build\perf-routes\refl-off build\perf-routes\refl-rt
   ```
   В логе: `Ray tracing: asked for reflections (r.RayTracing.Enable is 1)`, `Reflections: Lumen
   hardware ray-traced reflections, hit lighting, no Lumen GI.`, `Reflections: on (r.ReflectionMethod 1)`,
   затем каждые 5 с `Reflections: on; wet roads 1.00 (specular 0.250, roughness 0.080), N road
   copies, M car materials.` с N, M > 0.
5. Кадры (мокрая дорога ночью, кузов днём):
   ```
   tools\port_ab_frames.ps1 -Package build\package-play -Out build\frames\rt-reflections -Extra "-SaNoScripts -SaGfx=light:sun -SaReflectionsWet=1 -SaVehicle=infernus -SaVehicleAt=2493,-1668,60,13.9" -Off "-SaReflections" -Shots 'grove-23|23:00|2500,-1676,17|2508,-1666,13','grove-12|12:00|2488.5,-1663.5,14.6|2493,-1668,13.2'
   ```
   (`-on` — с отражениями.) Смотреть: на кузове нет двух отражений неба (env-map погас там, где
   отражение есть), на мокрой дороге отражаются фонари и машины. Заполнить «Измеренный результат»
   и цену значения RT в каталоге.
6. `-d3d11 -SaGfx=light:sun,reflections:rt` — строка `... this run cannot trace rays ...`, кадр как
   с `light:sun`, без падения. `-SaGfx=reflections:rt` без солнца — строка `the sun option is off`.

## Как вернуть поведение exe / выключить

Опция по умолчанию выключена; Original её не включает. `reflections:off` — хост не трогает ни одной
переменной, `MPC_GtaSun.Reflections` 0, копии рисуют как до этапа (Specular 0, Roughness 1, env-map
машин). Убрать из Content: `tools\run_content_scripts.ps1 ue_lit_materials.py` из коммита до этого
ADR пересоздаст копии без входов отражений (лишние параметры MPC никому не мешают).

## Где код

- Ядро: `Source/SaGameCore/Public/Reflections.h`, `Private/Reflections.cpp`; условие значения —
  `GraphicsSettings.h` (`Value::needsSetting`, `ValueNeedsMet`), `GraphicsScreenModel.cpp`,
  каталог `GraphicsSettingsCatalog.cpp`; тесты `tests/reflections_behavior.cpp`,
  `tests/graphics_settings_behavior.cpp` (`RayTracedReflections`)
- Хост: `Source/SaUnreal/Private/SaBootstrapReflections.cpp`, `SaReflections.h`, общий запрос RT
  `SaRayTracing.h/.cpp` (из `SaBootstrapSunLight.cpp`), машины — `SaVehicle.cpp`
  (`SetCarParameters`), меню — `SaGraphicsOptions.cpp`
- Материалы: `tools/ue_lit_materials.py`
- План: `docs/notes/ray-tracing.ru.md`, этап 2
