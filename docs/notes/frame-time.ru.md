# Пики времени кадра (баг 20)

Ветка `claude/frame-hitches-c0a320`. Жалоба: в среднем ~360 FPS, но отдельные кадры до
12 мс. Цель — найти причины замером и убрать те, что на стороне движка; симуляция (30 Гц,
интерполяция) не меняется.

## Метод

- `tools/run_frame_profile.ps1` запускает пакет вне экрана (`-RenderOffscreen`, без окна,
  BelowNormal, без звука, 2560x1440 — разрешение пользователя) с CSV-профайлером Unreal с
  первого кадра (`-csvCaptureFrames=10000000 -csvGpuStats`). Игровой режим по окончании
  `-SaBootstrapSmokeSeconds`/`-SaFlythrough` сам завершает захват и ждёт записи файла.
  Пути: `fly` — `-SaFlythrough=240` по маршруту `-SaFlyRoute` по умолчанию (Гроув-стрит,
  Лос-Сантос, Флинт, Сан-Фиерро, Боун, Лас-Вентурас) со скриптами, населением и трафиком;
  `trace` — повтор трассы (`-SaTraceInput`); `play` — опции Play.cmd. Все цифры ниже — путь
  `fly`. `-UseBuild` кладёт exe этого checkout в `build\package-trace` (паки пакета main,
  свой exe) — так проверялись правки без перепаковки.
- `tools/frame_profile_report.py` — перцентили (50/99/99.9, max) кадра и потоков, кадры с
  шагом симуляции и без, и для каждого медленного кадра: какой поток его держал, какие
  колонки `Exclusive/`, `GPU/` движка и `SaUnreal/` порта превысили свою медиану сильнее
  всего. `tools/frame_profile_scopes.py` — стоимость создания машины трафика и пешехода по
  областям.
- `Source/SaUnreal/Public/SaProfile.h`: категория CSV `SaUnreal` — области вокруг шага
  (`StepPed`, `StepVehicle`, `StepStreaming`, `StepPopulation`, `StepTraffic`,
  `StepScripts`, …), кадра (`DrawFrame`, `WorldDraw`, `StreamerDraw`, …), создания машины
  (`TrafficCarSpawn`, `CarBuildMeshes`, `CarMeshComponent`, `CarSharedMeshBuild`),
  пешехода (`SpawnAmbientPed`) и счётчики за кадр (`StepsThisFrame`, `ComponentsCreated`,
  `FadesChanged`, `DirtyComponents`, `DirtyInstances`, `TrafficCarsCreated`, …).
- Вне экрана времена не равны полноэкранным; кроме того, они плывут от прогона к прогону с
  нагрузкой машины (p50 одного и того же exe был 1.65 и 2.08 мс в разное время). Поэтому
  каждое исправление проверено A/B в одной сессии, подряд: тот же exe с диагностическим
  ключом, возвращающим прежний путь (`-SaCarProceduralMeshes`, `-SaFadeRenderState`), и
  без него. Работа «за пользователя» (вручную по глазам) не понадобилась: инструмент
  отвечает на вопрос «кто съел кадр» напрямую.

## Что нашлось (база `before-fly`, exe с замерами, без исправлений)

p50 1.65 мс, p99 5.19, p99.9 11.23, max 62.1; кадры с шагом 30 Гц: p99 11.8, p99.9 20.2;
без шага: p99 5.0, p99.9 6.7. Медленных кадров (> 5.65 мс) 2.7 в секунду.

1. **Создание машины трафика** (главная причина пиков на игровом потоке, ~0.8 в секунду при
   полёте): `TrafficCarSpawn` медиана 6.1 мс, до 14.7; плюс `EndOfFrameUpdates` ~3 мс в том
   же кадре (render-прокси новых компонентов). Каждая машина строила ~20
   `UProceduralMeshComponent` из массивов вершин (`CarMeshComponent` 4.2 мс), копировала
   всю модель с пикселями текстур (`CarModelCopy` 1.2 мс).
2. **Первый пешеход модели**: `SpawnAmbientPed` до 8 мс — чтение и разбор GLB скелета на
   игровом потоке.
3. **Смена прозрачности в стримере** (главная причина пиков render thread): `Draw` звал
   `MarkRenderStateDirty` на весь instanced-компонент модели при любой смене альфы. Перед
   медленными кадрами render thread в среднем 37 таких компонентов (обычно 0.6), и в них
   `RemovePrimitiveSceneInfos`, `CacheMeshDrawCommands`, `RenderOther` до 10–25 мс.
4. Редкие кадры шага со скриптами 20–60 мс (`StepScripts`: LOAD_SCENE с
   `FlushAsyncLoading`, машина, созданная скриптом) — синхронная загрузка, как и в
   оригинале; не трогались.
5. Неиспользуемые подсистемы движка в кадре: физика Chaos ~0.05 мс в среднем, Niagara/
   эффекты ~0.01, навигация ~0, без пиков.

## Исправления (все на стороне движка; симуляция, порядок и число созданий не менялись)

- **Общие меши машины** (`SaVehicle.cpp`): при M_GtaCarVertex каждая часть модели — один
  `UStaticMesh` на модель (неповреждённые и повреждённые атомики отдельно, по слоту
  материала на секцию), машина создаёт лёгкие `UStaticMeshComponent` со своими MID.
  Буферы вершин заполняются тем же преобразованием, что делал ProceduralMesh
  (`ConvertProcMeshToDynMeshVertex` + `InitFromDynamicVertex`, 4 набора UV той же
  точности, касательная по умолчанию, цвет (0,0,0,255), отсечение индексов и вырожденных
  треугольников). Render data готовится в рабочем потоке чтения модели
  (`SaPrepareVehicleMeshes`), на игровом потоке остаются `NewObject` и `InitResources`.
  Видимость повреждённых частей переключается компонентом целиком (`ShowDamageNode`).
  Без M_GtaCarVertex (освещение вершин на CPU) остаётся ProceduralMesh.
- **Модель не копируется**: `ASaVehicle` держит `TSharedPtr<FSaVehicleModel>` (только
  чтение); пиксели освобождаются лишь у неразделённой модели.
- **Скелет пешехода** читается из GLB в пуле потоков вместе с запросом меша модели
  (`StartPedSkinRead`); `SpawnAmbientPed` берёт готовый результат (ждёт, если не готов).
- **Прозрачность** уходит `MarkRenderInstancesDirty()`: компонент шлёт в сцену только
  изменённые custom data инстансов, прокси не пересоздаётся.

## Числа

A/B в одной сессии (`after3-fly-procedural` против `after3-fly`; общие меши, остальное
одинаково):

| | прежние меши | общие меши |
|---|---|---|
| создание машины, медиана / max | 5.93 / 8.24 мс | 0.68 / 8.81 мс |
| `EndOfFrameUpdates` в этих кадрах | 3.47 мс | 0.08 мс |
| кадр, p99.9 | 12.64 мс | 7.41 мс |
| кадры с шагом, p99 / p99.9 | 12.63 / 22.73 мс | 5.94 / 21.11 мс |
| игровой поток, p99.9 | 8.63 мс | 3.97 мс |
| кадров > 6 мс в секунду | 8.95 | 1.22 |

После переноса render data в рабочий поток (`after4-fly`): создание машины max 8.8 → 2.9 мс,
`CarSharedMeshBuild` max 6.4 → 0.29 мс, кадры с шагом p99.9 8.2 мс. Пешеход
(`after2-fly`): `SpawnAmbientPed` max 8.1 → 0.55 мс.

A/B прозрачности (`after5-fly-fadestate` против `after5-fly`):

| | MarkRenderStateDirty | MarkRenderInstancesDirty |
|---|---|---|
| кадр, p99 / p99.9 | 5.15 / 6.11 мс | 5.06 / 5.64 мс |
| кадры без шага, max | 25.75 мс | 10.52 мс |
| render thread, max | 28.37 мс | 19.43 мс |
| кадров > 6 мс в секунду | 0.58 | 0.22 |

Итог относительно базы (разные сессии, нагрузка машины разная — абсолютные величины
сравнивать осторожно): `before-fly` p99.9 11.23 мс, кадры с шагом p99.9 20.2, медленных
(> 6 мс) 1.91/с → `after5-fly` p99.9 5.64, кадры с шагом p99.9 8.4, 0.22/с.

Картинка: снимки сцены `drive` (CJ в Greenwood, камера за машиной) с общими мешами и с
`-SaCarProceduralMeshes`, с новой прозрачностью и с `-SaFadeRenderState` отличаются не
больше, чем два прогона одного режима (шум дизеринга и стриминга текстуры земли). Мир виден
(инстансы создаются с альфой 0, без доставки custom data он был бы невидим).

## Сборка мусора

По профилям `before-fly`, `after3-fly`, `after5-fly` (колонки
`Exclusive/GameThread/GarbageCollection`, `GarbageCollectionFull`, `GC/Count`): полная сборка
идёт раз в ~61 с (`gc.TimeBetweenPurgingPendingKillObjects=61.1` из BaseEngine.ini), её
разметка стоит не больше 0.8 мс. Видимая часть — инкрементальная очистка после неё: около
10 кадров подряд ровно по 2 мс (`gc.IncrementalGCTimePerFrame`, по умолчанию 0.002 с). В
`after5-fly` 4 из 48 кадров дольше 6 мс содержат эти 2 мс; до исправления машин (`before-fly`)
очисток было в 4 раза больше (120 кадров против 27–32: каждая машина оставляла ~20
компонентов и MID).

Настройки (`Config/DefaultEngine.ini`, `[ConsoleVariables]`):

- `gc.IncrementalGCTimePerFrame=0.0005` — очистка по 0.5 мс на кадр вместо 2: та же работа
  растягивается на ~40 кадров (~0.1 с при 360 FPS), задолго до следующей сборки.
- Инкрементальная разметка (`gc.AllowIncrementalReachability`) не включена: разметка и так
  ≤0.8 мс, а в 5.8 она помечена experimental.
- Кластеры (`gc.CreateGCClusters=True`) уже включены движком по умолчанию — не трогались.
- Интервал между сборками не менялся: очистка теперь режется по времени, и от интервала
  зависит только её длительность, не высота пика.

Эффект настройки не измерен (новый прогон не запускался по времени); проверить — тем же
путём `fly` колонку `Exclusive/GameThread/GarbageCollection`: максимум должен стать ~0.5 мс.

## Плагины (дополнение к заданию)

Пакет монтировал 184 плагина движка. В кадре все неиспользуемые подсистемы вместе стоят
~0.1 мс в среднем без пиков (физика Chaos ~0.05, Niagara ~0.01, навигация ~0), так что на
пики они не влияют; выигрыш ожидается в запуске и памяти, его измеряет координатор после
перепаковки.

Как отключены: в `SaUnreal.uproject` у каждого ненужного игре плагина запись
`{"Enabled": true, "TargetAllowList": ["Editor"]}` — редактор сохраняет все плагины (импорт
glTF через Interchange, `ue_*.py` через Python), игровая цель их не получает. Другие пути
не годятся: `DisablePlugins` в `SaUnreal.Target.cs` UBT отклоняет (на установленном движке
игра собирается в общем окружении), а `DisableEnginePluginsByDefault` отключил бы их и в
редакторе. Игровая цель после правки собирается с 58 плагинами в квитанции вместо 233
(оставшиеся — редакторские и платформенные без модулей игры).

**Остаются в игре (4):**

| Плагин | Зачем |
|---|---|
| ProceduralMeshComponent | модуль хоста: машины без M_GtaCarVertex, тело CJ, оружие, пикапы, взрывы |
| XInputDevice | геймпад (управление `CPad`) |
| WindowsDeviceProfileSelector | выбор профиля устройства на старте Windows |
| ACLPlugin | кодек сжатия анимаций; оставлен на случай приготовленных анимаций скелетных мешей пешеходов |

**Только для редактора (178), по группам и причинам:**

- Редактор и инструменты разработки — в игре не нужны: AssetManagerEditor, AssetTags,
  BlueprintHeaderView, BlueprintMaterialTextureNodes, Bridge, CameraShakePreviewer,
  ColorGrading, ConsoleVariables, ContentBrowserAssetDataSource, CurveEditorTools,
  DataValidation, EaseCurveTool, EditorDataStorage, EditorDataStorageFeatures,
  EditorPerformance, EditorScriptingUtilities (уже был), EditorTRSGizmo,
  EngineAssetDefinitions, EnvironmentQueryEditor, Fab, GeometryMode, GizmoFramework,
  LightMixer, MaterialAssetWizard, MeshModelingToolset, MeshPainting, NamingTokens,
  ObjectMixer, PluginUtils, ProjectLauncher, PropertyAccessEditor, ProxyLODPlugin,
  PythonScriptPlugin (уже был), Scribble, SequenceValidator, SequencerAnimTools,
  SkeletalMeshModelingTools, SpeedTreeImporter, ToolPresets, TweeningUtils, UMGWidgetPreview,
  UVEditor, LevelSequenceEditor, LevelSequenceNavigatorBridge, AnimatorKit,
  InterchangeEditor, InterchangeTests, AlembicImporter, GLTFExporter, DatasmithContent,
  VariantManager, VariantManagerContent, AutomationUtils, AutomatedPerfTestTools,
  BackChannel, FileSandbox, UObjectPlugin, TraceUtilities, WorldMetrics, GameplayInsights,
  AudioInsights, AudioInsightsRuntime, AudioModulationInsights, ChaosVD, DumpGPUServices,
  GPUReshape, PixWinPlugin, RenderDocPlugin, InputDebugging.
- Импорт Interchange — нужен только редактору (импорт GLB); материалы мира и пешеходов
  переназначены на `/Game/SaMaterials` (`ue_world_import.py`, `ue_ped_import.py`), машины
  читаются из GLB в рантайме: Interchange, InterchangeAssets, InterchangeAxfAssets, BaseMaterial.
- Эффекты и частицы — хост рисует взрывы, огонь и спрайты сам (ProceduralMesh): Niagara,
  NiagaraPreviewContent, NiagaraSimCaching, ChaosNiagara, Cascade.
- Физика и разрушение Chaos — вся физика в ядре, компоненты без коллизии: ChaosCaching,
  ChaosCloth, ChaosEditor, ChaosSolverPlugin, ChaosUserDataPT, Dataflow, GeometryDataflow,
  Fracture, GeometryCollectionPlugin, PlanarCut, PhysicsControl, Buoyancy, CableComponent.
- Анимация и риггинг Unreal — анимации портированы (`AnimBlendClump`, поза через
  `UPoseableMeshComponent`): ControlRig, ControlRigModules, ControlRigPhysics,
  ControlRigSpline, RigVM, RigLogic, IKRig, FullBodyIK, DeformerGraph, AnimationData,
  AnimationSharing, FacialAnimation, MetaHumanSDK, HairStrands, Mutable, MutableAssetUserData,
  SkeletalMerging, ComputeFramework, GeometryCache.
- Ввод и камеры Unreal — ввод через InputCore и порт `CPad`, камеры портированы:
  EnhancedInput, GameplayCameras, EngineCameras.
- Мир и окружение Unreal — мир строит стример порта: Water, Landmass, PCG, Paper2D,
  ActorLayerUtilities, ArchVisCharacter, CustomMeshComponent, GeometryProcessing,
  SignificanceManager, StateTree, PropertyBindingUtils, ModelViewViewModel, CharacterAI,
  AISupport.
- Секвенсор и медиа — катсцены и видео портом не используют Sequencer/Media: ActorSequence,
  TemplateSequence, SequencerScripting, Takes, AvfMedia, ImgMedia, MP4Utilities,
  MediaCompositing, MediaPlate, TmvMedia, WebMMedia, WmfMedia, WebMMoviePlayer,
  WindowsMoviePlayer, AppleImageUtils, CompositeCore.
- Звук сверх AudioMixer — звук порта (`SaAudio`) идёт через AudioMixer движка: Metasound,
  AudioCapture, AudioSynesthesia, AudioWidgets, ResonanceAudio, SoundFields, Synthesis,
  WaveTable.
- Сеть, онлайн, совместная работа — SA-MP позже и не через подсистемы Unreal:
  OnlineBase, OnlineServices, OnlineSubsystem, OnlineSubsystemNull, OnlineSubsystemUtils,
  OodleNetwork, MsQuic, ConcertMain, ConcertSharedSlate, ConcertSyncClient, ConcertSyncCore,
  TcpMessaging, UdpMessaging, RuntimeTelemetry, ChunkDownloader, LauncherChunkInstaller,
  MobilePatchingUtils, PlatformCrypto, SQLiteCore, GlobalConfigurationData,
  LocalizableMessage.
- Платформы и устройства не Windows: AndroidFileServer, AndroidPermission, GooglePAD,
  LocationServicesBPLibrary, ExampleDeviceProfileSelector.
- Шумоподавление и ML: NFORDenoise, NNEDenoiser, NNERuntimeORT.

Риск, который снимает только перепаковка: если какой-то приготовленный ассет ссылается на
контент плагина из списка (например, на `/InterchangeAssets/...`), он загрузится с
материалом по умолчанию или не загрузится. Проверка координатора: перепаковать, прогнать
сценарии, искать в логах `failed to load`, `Failed to find object`, `/InterchangeAssets`,
`/Niagara`; сравнить время запуска (от начала лога до `Engine is initialized` и первого
`LoadScene`), `peak_ram_mb` и кадры этим инструментом с прежним пакетом. Если что-то из
списка окажется нужно, его запись убирается из `SaUnreal.uproject`.

## Что не сделано и не проверено

- Финальный прогон всех исправлений вместе после слияния с main и путь `play` не
  запускались (ограничение по времени); последние полные числа — `after5-fly` (до слияния).
- Пакет не пересобран; проверено только exe этого checkout с паками пакета main.
- Повреждения машины (смена неповреждённых и повреждённых частей) с общими мешами на экране
  не проверялись; логика видимости переписана по частям, не по секциям.
- Не тронуто: пики `StepScripts` (синхронные загрузки скриптов), редкий шаг трафика с
  физикой машин до 17 мс (`TrafficCarsStep`), render thread `RenderOther` без явной
  причины; первая машина модели всё ещё создаёт текстуры на игровом потоке (до ~2.5 мс).
- В логах до и после правок есть чужой ensure: NaN-трансформ в `DrawAmbientPeds`
  (`NewTransform.IsValid()`, затем `!InOutWorldBounds.ContainsNaN()`).
- Общие меши живут до конца игры (кэш по имени модели, ~десятки моделей).

## Толпа пешеходов и тени в реальном времени (баг 81)

Сцена: `tools/run_frame_profile.ps1 -Path play -Clock 13:22 -Extra "-SaNoScripts -SaPedAt=2488,-1666,0
-SaVehicleAt=2488,-1656,90 -SaTestCrowd=2488,-1656,24"`, 2560x1440 вне экрана, эффекты 3 (Very high,
как у пользователя), 24 пешехода вокруг машины перед CJ. Колонки по кадрам —
`tools/frame_profile_columns.py`; на каждые 5 с лог `Ped shadows: effects ...` (запросы, слоты, захваты).

Что нашлось:

* Сами пешеходы дёшевы: поза всех (`DrawAmbientPeds`) 0.06–0.09 мс за кадр, шаг их физики и задач
  ~0.1 мс; кадры с 24 педами в кадре на 0.06–0.25 мс дольше кадров без толпы.
* Дорого — тени в реальном времени при Very high: до 16 педов ближе 15 м получают
  `USceneCaptureComponent2D`, и каждый захват рендерился отдельным рендером сцены
  (~0.5–0.6 мс на захват по render thread и GPU). 16 захватов — ~9 мс, это и есть 400 → 100 FPS.
* Попутная ошибка: владелец тени в пуле был `id + 1`, а у педов с отрицательным id (тестовые,
  `-SaTestPedAt`, `-SaTestCrowd`) получался отрицательный владелец = «свободный слот»: такие педы
  никогда не получали тень в реальном времени (только блоб). Теперь id отображается в
  неотрицательное число.

Исправления: захват рендерится проходами основного рендера (`bRenderInMainRenderer`, show flags без
освещения, тумана, постобработки и теней); `SnapshotAmbientPed` больше не выделяет память на каждом
шаге (массивы меняются местами), рабочие массивы `DrawAmbientPeds` живут между кадрами.

A/B одним exe подряд (`-SaShadowCaptureSeparate` — прежний отдельный рендер), 4–7 захватов в кадре:

| | отдельный рендер (до) | основной рендер (после) |
|---|---|---|
| кадр, среднее / p50 / p99 | 5.17 / 4.93 / 7.11 мс | 2.68 / 2.63 / 3.48 мс |
| game thread, среднее | 1.54 мс | 1.32 мс |
| render thread, среднее | 5.17 мс | 2.67 мс |
| GPU, среднее | 5.17 мс | 2.67 мс |
| `DrawPedShadows` (game thread) | 0.19 мс | 0.11 мс |

Без толпы в той же сцене кадр 2.51–2.55 мс: после исправления толпа с тенями стоит ~0.15 мс.
Не проверено: 16 захватов одновременно (в прогоне не было больше 7 педов ближе 15 м сразу), полный
экран, путь с `M_GtaPedShadow_Blur` (материал не создан: скрипт запускается в основном checkout) и
стоимость прохода custom depth для stencil педов при `r.CustomDepth=3` (в пакете ещё старый конфиг).

## Просадка по дороге к пляжу (баг 152)

Жалоба: по дороге от места появления (Гроув-стрит) до пляжа Санта-Мария FPS упал с ~400 до ~60 и
медленно вернулся. Ветка `agent/frame-drop-152`.

### Как воспроизводилось

- `tools/frame_profile_timeline.py` (новый) — кадр, потоки, draw calls и выросшие колонки по окнам
  в несколько секунд: падение FPS на секунды видно как окно, а не как отдельные медленные кадры.
- Пролёт `-SaFlythrough` по дороге Гроув → Айдлвуд → Коммерс → Верона → Санта-Мария на высоте
  20 м: 400 → ~190 FPS в плотном городе (draw calls 100 → 900, GPU и игровой поток), до 60 не
  падает. На 20 м не появляется трава, а это и оказалось главным.
- `-SaFlyAboveGround=<м>` (новый): пролёт держится на этой высоте над коллизией — улица на высоте
  камеры машины. Маршрут по улицам травы почти не встречает (`PlantsRebuilt` 0).
- Езда: `-Path play -Extra "-SaNoScripts -SaPedAt=556,-1700,20 -SaDrive -SaVehicleAt=560,-1700,180
  -SaKeyPress=6:W:50000,10:D:40000"` — CJ в машине на песчаном холме у пляжа (точка со снимка
  пользователя 527,-1697), газ и руль вправо; машина упирается и стоит, камера рядом, ~800 растений
  в кадре. Здесь p99 кадра 16 мс — ровно «60 FPS» пользователя.
- В пролёте со скриптами в фоне играет вступительная катсцена PROLOG1 (`DrawCutscene` до 1.4 мс
  игрового потока); для замеров маршрута — `-SaNoScripts`.

### Причина

Трава (`CPlantMgr`, docs/notes/plants.ru.md) пересобиралась в `UProceduralMeshComponent` на каждом
шаге, когда список растений менялся (а при движении камеры он меняется на каждом шаге: альфа от
расстояния, изгиб от ветра): `ClearAllMeshSections` + `CreateMeshSection` пересоздают прокси сцены
(копия ~26 тыс. вершин на игровом потоке, удаление и добавление примитива, `EndOfFrameUpdates`
0.8–1.5 мс). Перестройка ~4.9 мс игрового потока, на каждом втором кадре при 60 Гц шага.
Не стример: дальность и загрузки ни при чём.

### Исправление

`USaImmediateMeshComponent` (`SaImmediateMeshComponent.*`) — компонент для геометрии, которую игра
строит заново каждый шаг (как immediate mode RenderWare): постоянный список секций (материал на
секцию), новые вершины уходят в существующий прокси командой render thread (`InitFromDynamicVertex`
заполняет буферы секции заново), прокси пересоздаётся только при смене материалов. Вершины те же,
что строил прокси ProceduralMesh (`ConvertProcMeshToDynMeshVertex`, 4 набора UV, цвет как раньше).
Массивы вершин переиспользуются: набор, который render thread уже отпустил, берётся снова с
прежней ёмкостью (без пула перестройка стоила 3.5 мс из-за выделения 2.3 МБ на каждом шаге).
Трава — секция на каждую из 8 текстур `txgrass`. `-SaPlantsProceduralMesh` — прежний путь для A/B.

### Числа (A/B одним exe подряд, 2560x1440 вне экрана, 08:40, ясно)

Езда у пляжа (`beach-before` = `-SaPlantsProceduralMesh`, `beach-after`; без первых 12 с):

| | до | после |
|---|---|---|
| FPS (кадров / время) | 207 | 322 |
| кадр p50 / p95 / p99 / p99.9 / max | 3.21 / 9.90 / 10.55 / 11.74 / 12.29 мс | 2.89 / 4.43 / 5.04 / 5.83 / 6.83 мс |
| игровой поток, среднее | 4.38 мс | 2.60 мс |
| `PlantsRebuild`, среднее за кадр | 1.10 мс | 0.13 мс |
| `EndOfFrameUpdates` | 0.82 мс | 0.18 мс |

Другой прогон той же сцены (`sand-old` / `sand-new2`): кадр среднее 7.72 → 3.39 мс, p99 16.06 →
5.68 мс; без травы вовсе (`-SaNoPlants`) 3.03 мс — трава теперь стоит ~0.4 мс.

Маршрут по улицам Гроув → Санта-Мария (`route2-before` / `route2-after`, 80 с, `-SaNoScripts
-SaFlyAboveGround=3`, без первых 5 с): 429 → 469 FPS, p50 2.26 → 2.10, p95 3.07 → 2.91, p99 3.67 →
3.45, p99.9 5.16 → 4.64, max 9.67 → 11.05 мс. Травы на этом пути нет (`PlantsRebuilt` 0), так что
разница — разброс прогонов; без скриптов маршрут просадки не даёт. Со скриптами тот же пролёт шёл
~190 FPS: в фоне вступительная катсцена и население скриптов.

Картинка: сцена `plants-grass` (Гленн-парк, 320 растений) с `-SaPlantsProceduralMesh` и без —
средняя разница 0.2 из 255, 0.01 % пикселей больше 16 (у головы CJ — фаза анимации), трава та же.

### Что не сделано и не проверено

- Полноэкранная игра и пакет не проверялись: exe ветки с паками пакета main, вне экрана.
- Езда по всему маршруту машиной не воспроизведена (нет автопилота для машины игрока): пролёт по
  улицам + стоящая у пляжа машина. Инструмент, которого не хватает: `-SaDriveRoute` (машина игрока
  едет по точкам под управлением порта автопилота).
- Пролёт на 20 м со скриптами в плотном городе (~190 FPS, draw calls до ~1000, GPU до ~5 мс) не
  разбирался дальше катсцены. Трава всё ещё рисуется прозрачной в обе стороны (как в exe), GPU ~0.3 мс.
- Остальные ProceduralMesh, пересобираемые каждый кадр (вода `DrawWater` ~0.2 мс у моря, погодные
  спрайты, частицы машин), можно перевести на тот же компонент; не измерено, где это заметно.
- Катсцена PROLOG1: 6 объектов стоят до 1.4 мс игрового потока за кадр — не разбиралось.
- Пробное исправление «стоящие объекты не перерисовывать» (`DrawMovingObjects`) откачено: ни в
  одном замере объектов из dummy не было (`ObjectPoses` 0), польза не показана.

## Цена кадра при 1440p (баг 254, ADR 0195, 2026-12-03)

### Метод

`tools\perf_ab.ps1` (новое: `-Scene lscentre` — Першинг-сквер, мир предзагружен, CJ среди машин и
педов, 60 с; `-Settings default|<файл>` — настройки меню по умолчанию или файл пользователя),
2560x1440 с `-ForceRes`, D3D12 вне экрана, прогоны base, new, new, base. Важно: без `-ForceRes`
окно 2560x1440 больше рабочей области и сжимается до ~888x500 — ранние замеры ветки (и
`perf_routes.ps1` до 6230c030) шли в этом разрешении, там кадр упирался в render thread и картина
другая (тени педов −1,0…1,2 мс, стенсил −0,6…0,8 мс, HLOD −0,1…0,4, вода в парке −0,3 по
`-SaProfileSystems`).

### Куда уходит кадр при 1440p (до, p50)

Кадр упирается в GPU: GPU 4,7 мс (парк) / 4,5 мс (центр), render thread ждёт.
`TemporalSuperResolution` 2,50, `Postprocessing` 0,38, `SaStencilShadowVolumes` 0,33–0,37,
`SaStencilShadows` 0,18–0,30, base pass 0,23–0,25, prepass 0,18 мс.

### Что сделано

- Размытие real-time тени педа — проходы exe на render thread (`SaPedShadowBlur.cpp`) вместо
  `DrawMaterialToRenderTarget`: render thread `Material_UpdateDeferredCachedUniformExpressions`
  0,26–0,45 → 0 мс. Кадр сам по себе не ускорился (упирается в GPU).
- Стенсил-тени: маска и reach без копий, reach только в пикселях тени: GPU `SaStencilShadows`
  0,18–0,30 → 0,045 мс.

### Числа (мс, два прогона каждой стороны)

| сцена, настройки | кадр p50 до → после | кадр p99 до → после | GPU p50 до → после |
|---|---|---|---|
| park, по умолчанию | 5,055 / 5,026 → 4,802 / 4,777 | 6,02 / 6,11 → 5,80 / 5,73 | 4,74 / 4,72 → 4,47 / 4,47 |
| park, пользователя | 5,006 / 5,121 → 4,825 / 4,797 | 5,70 / 6,30 → 5,75 / 5,38 | 4,72 / 4,74 → 4,49 / 4,48 |
| lscentre, по умолчанию | 4,826 / 4,833 → 4,701 / 4,760 | 5,85 / 5,90 → 5,91 / 5,89 | 4,51 / 4,52 → 4,40 / 4,38 |
| lscentre, пользователя | 4,994 / 5,092 → 4,728 / 4,692 | 6,28 / 13,26 → 6,15 / 5,69 | 4,64 / 4,51 → 4,39 / 4,37 |

p99 13,26 — один прогон base с подгрузкой (игровой поток p99 10,3 мс), не система теней.

### Что не сделано и почему

- TSR — самый дорогой проход (2,5 мс). `r.TSR.History.ScreenPercentage=100`: TSR 1,77 мс, кадр
  p50 3,95 мс (один прогон). Позже (ADR 0209) замерено по три прогона на двух маршрутах (GPU
  −0,84 / −0,75 мс) и сделано умолчанием; `-SaTsrHistory200` возвращает 200 %.
- Записи параметров MID — уже только при изменении (UE и `SaVehicle.cpp`); трава — уже на месте
  (ADR 0169); объёмы стенсил-теней — уже параллельно (ADR 0165), их GPU-цена — растеризация.
- `FX.AllowGPUParticles=0` — без разницы, отклонено.
- Не проверено: полноэкранная игра, D3D11/MSAA, сцены с толпой (Very high — несколько real-time
  теней), заметно ли это пользователю на его мониторе.
