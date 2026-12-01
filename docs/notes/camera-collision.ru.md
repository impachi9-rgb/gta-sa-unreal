# Конус камеры по миру (CameraCollision)

Ветка `agent/camera-collision` (от main `b158370`). Порт в ядро `SaGameCore` реализации
колбэка `sa::CameraCollisionWorld` из `FollowCamera.h` — свипа сферы камеры по кэшу
коллизий, как в gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`). Имена — gta-reversed
`afbc26d7` (там функции есть, но расходятся с exe, см. ниже); порт по дизассемблеру.

Файлы: `Source/SaGameCore/Public/CameraCollision.h`, `Private/CameraCollision.cpp`,
`tests/camera_collision_behavior.cpp`, `tests/camera_collision_comparison.cpp`,
`tools/prepare_camera_collision_oracle.py`. Общие файлы: в `CollisionWorld.h` только
добавлены `AdvanceScanCode`, `TakeScan`, `CameraToIgnoreThisObject` (публичные обёртки над
уже существующими scan code и `CameraToIgnore`); в конец `CMakeLists.txt` — цели и опции
`SA_CAMERA_COLLISION_EXE` / `SA_CAMERA_COLLISION_CONTENT`; в конец `THIRD_PARTY_NOTICES.md` —
свой раздел. FollowCamera*, Collision*.cpp, CollisionWorld*.cpp не менялись.

## Что перенесено (адреса exe)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CCollision::CameraConeCastVsWorldCollision` | 0x41B000 | бисекция по кэшу, два кэша по 100 записей |
| `CCollision::BuildCacheOfCameraCollision` | 0x41AC40 | секторы, scan code, pIgnoreEntity, флаги bCamCollideWith* |
| `CCollision::CheckCameraCollisionBuildings` | 0x41A820 | CSector::m_buildings, double-sided |
| `CCollision::CheckCameraCollisionObjects` | 0x41AB20 | CRepeatSector::m_objects, CameraToIgnoreThisObject |
| `CCollision::CheckCameraCollisionVehicles` | 0x41A990 | списки машин пустые — не вызывается |
| `CCollision::SphereCastVsEntity` | 0x419F00 | наполнение кэша (сферы, треугольники/face groups, боксы) |
| `CCollision::SphereCastVsCaches` | 0x4181B0 | повтор записей кэша для меньшей сферы |
| `CCollision::SphereCastVersusVsPoly` | 0x415CF0 | свип сферы против треугольника |
| `CCollision::SphereCastVsSphere` | 0x417F20 | через TestSphereSphere 0x411E70 и TestLineSphere 0x417470 |
| `CCollision::SphereCastVsBBox` | 0x415590 | TestLineBox 0x412C70 против бокса, раздутого на радиус |
| `CCollision::PointInPoly`, `GetPrincipleAxis` | 0x415730, 0x4156D0 | |
| `CCollision::ClosestSquaredDistanceBetweenFiniteLines` | 0x415A40 | |
| `CCollision::GetBoundingBoxFromTwoSpheres` | 0x415230 | берёт радиус только первой сферы |
| `CCamera::IsExtraEntityToIgnore` | 0x50CE80 | `extraEntitiesToIgnore` |
| `CColSphere::Set`, `CColLine`, `CColBox::Set` | 0x40FD10, 0x40EF50→0x15611B0, 0x40EE70→0x1567850 | конструкторы (Hoodlum-заглушки) |

Состояние, которое в exe — статики/глобалы, лежит в экземпляре `sa::CameraCollision`:
кэши (в exe — массивы на стеке 0x41B000, указатели gpColCache 0x9655CC / 0x9655C8),
gColCacheNumEntries 0x9655D8, gbTryDoubleSidedCollision 0x9655E4, gnLeft/Bottom/Right/Top
0x96559C/98/94/90, gLastRadiusUsedInCollisionPreventionOfCamera 0xB6EC6C, bCamCollideWith*
0x8A5B14..16, CCamera::m_pExtraEntity (+0xC4C, счётчик +0xC48). pIgnoreEntity,
gCurCamColVars и scan code — поля `CollisionWorld` (как у мировых запросов).

## Как это работает

1. **Кэш** (0x41AC40). Бокс двух сфер (радиус lookAt), сфера вокруг бокса
   (`центр = min + size·0.5`, `r = |size|·0.5`). Секторы: левый/нижний `max(floor(x·0.02+60), 0)`,
   правый/верхний `min(…, 119)`; новый scan code. По секторам (y внешний, x внутренний):
   здания (gbTryDoubleSidedCollision = 1 на время зданий), машины, объекты. Каждая сущность —
   один раз за проход (scan code ставится до остальных проверок); пропускаются pIgnoreEntity,
   у объектов — CameraToIgnoreThisObject; bounding sphere сущности (GetBoundCentre + радиус
   модели) должна пересекать сферу вокруг бокса (`R² > d²`).
2. **SphereCastVsEntity**. Нет usesCollision или сущность в m_pExtraEntity — пропуск. Сферы
   переводятся в пространство модели (Invert, оба с радиусом lookAt), свип по bounding box
   модели. Затем в кэш (≤ 99 записей; при заполнении — сразу «попадание»): сферы с
   последней, треугольники — по face groups (группы в порядке «последняя в файле — первая»,
   внутри first..last) или с последнего, боксы с последнего. У зданий для треугольников с
   `|n.z| < 0.05` проверяется и обратный свип (B→A); такая запись хранит индекс `0xFFFF − t`.
   Первая запись сущности хранит сущность, остальные — nullptr.
3. **Свип** (0x41B000). `low = minDistance`, `high = 1`, `range = 1 − minDistance`;
   цикл: `d = range·0.5 + low`, сфера lookAt радиусом `r·d` движется на `(camera − lookAt)·d`;
   если хоть одна запись кэша задета, кэш заменяется задетыми записями и `high = d`, иначе
   `low = d`; `range = high − low`; пока `range > 0.001`. Результат: `distance = d` последнего
   шага (может лежать по любую сторону границы в пределах 0.001), 0xB6EC6C = `r·d`, true.
   Если кэш пуст — false и distance не трогается. Если в кэше что-то есть, но ни один шаг
   не попал, всё равно true с d ≈ 1.

## Расхождения с gta-reversed afbc26d7 (порт следует exe)

- CameraConeCastVsWorldCollision: `range` проверяется после обновления (0x41B13C), в upstream —
  до (лишний шаг). В 0xB6EC6C пишется радиус последней сферы (0x41B16B), в upstream — доля.
- CheckCameraCollisionObjects: объект пропускается, если камера его игнорирует **или** он
  pIgnoreEntity (0x41AB78..0x41AB8E); в upstream `&&`.
- SphereCastVsEntity: сферы, треугольники без групп и боксы — с последнего; face groups —
  начиная с последней группы файла (0x41A1E1: `tris − 0x20 − k·0x1C`); в upstream всё вперёд.
  Порядок важен: при заполнении кэша (99) он решает, что попало в кэш; оракул ловит
  перестановку групп (696 расхождений на мутации).
- Обратная грань: `|n.z| < 0.05` (0x41A2EA); в upstream `std::abs(n.z < 0.05f)`.
- SphereCastVsEntity (0x41A01F / 0x41A05A) даёт обеим сферам в пространстве модели радиус
  первой; upstream «исправил» это и берёт радиус каждой сферы. Follow-камера передаёт
  равные радиусы, так что на неё это не влияет.
- PointInPoly: для оси Y (код 2) ноль векторного произведения считается «отрицательной»
  стороной (C0|C3, 0x415828), для X и Z — «положительной» (C0, 0x41578A); upstream
  использует единую формулу. На данных оракула ноль не встретился (мутация не различима).

## Сверка с exe (Unicorn)

`tools/prepare_camera_collision_oracle.py` + `tests/camera_collision_comparison.cpp`, CMake:
`-DSA_CAMERA_COLLISION_EXE=<gta_sa.exe> -DSA_CAMERA_COLLISION_CONTENT=<…/content>` (тест
`camera_collision_executable_comparison`, фикстура `build/…/camera_collision_oracle/`,
~2.5 мин). Мир — тот же, что в `prepare_world_lines_oracle.py` (переиспользованы `Emulator`,
`load_world`, `World`): 44 845 сущностей из IPL игры, модели, матрицы и списки секторов
строит код exe (CEntity::Add / CPhysical::Add). Заглушки: FindPlayerPed (фиктивный пед),
FindPlayerVehicle → 0, CTaskManager::FindTaskByType → 0 (пеший игрок без задачи посадки);
кэш плоскостей CalculateTrianglePlanes обойдён, как в оракуле линий (плоскости от
CColTrianglePlane::Set). Всё остальное — оригинальный код, x87 PC=24.

6000 случаев (seed `0x43414D43`): 2481 у зданий Grove Street (196 сущностей в
x 2380..2560, y −1760..−1600), 892 у CObject, 2627 по карте (у случайных сущностей и 4 % —
в случайных точках). Камера на 0.2..12 м от lookAt в случайном направлении (25 % — сквозь
ту же сущность, 2 % — в той же точке), радиус как у follow-камеры (`dist·0.65·0.2939`,
≥ 0.65) или случайный, minDistance `0.3/dist`, `0.18/dist` или случайный; случайные
pIgnoreEntity (871), m_pExtraEntity (711), gCurCamColVars 0..19, флаги bCamCollideWith* (816).
Для каждого случая сравниваются отдельно **BuildCacheOfCameraCollision** (результат, секторы,
число записей и каждая запись: тип, сущность, индекс) и **CameraConeCastVsWorldCollision**
(результат, distance и 0xB6EC6C побитово). Итог последнего прогона — **0 расхождений** из
12 000 сравнений; попаданий конуса 2660 (Grove 1257, объекты 416, карта 987). В кэшах
18 144 записи треугольников (из них 4745 обратных граней), 2773 боксов, 224 сфер;
29 случаев упираются в предел 99 записей.

Мутации порта, пойманные оракулом: порядок face groups (696), `&&` в фильтре объектов (557),
0xB6EC6C = доля (2401), проверка range до обновления (2653), `sN = vv` вместо sD в
ClosestSquaredDistance (142). Не различимы на данных: ноль в PointInPoly для оси Y; радиус
второй сферы (follow-камера всегда передаёт равные радиусы).

`camera_collision_behavior` (без exe): помощники (бокс двух сфер, главная ось, PointInPoly,
расстояние свипа до ребра, SphereCastVsSphere/BBox), стена-бокс и стена из треугольников
(distance у грани, 0xB6EC6C = r·d, обратные грани в кэше), промах, pIgnoreEntity,
m_pExtraEntity, bCamCollideWithBuildings, объекты (m_nCameraAvoidObject 0 и 3, двери,
gCurCamColVars из привязанной камеры), и кадр `FollowCamera::ProcessFrame` со стеной за CJ.

CTest 34/34 (Release x64, MSVC; с оракулами линий, follow camera, player control и этим).

## Интерфейс для хоста

```cpp
sa::CollisionWorld world;               // заполнен как в docs/notes/line-tests.ru.md
sa::FollowCamera camera;
sa::CameraCollision cone(world);        // один на камеру; хранит кэши и статики
cone.camera = &camera;                  // gCurCamColVars → world.cameraCollisionVars перед
                                        // кастом, 0xB6EC6C → camera.State().lastCollisionRadius
cone.extraEntitiesToIgnore = {heldObjectIndex};  // CCamera::m_pExtraEntity (предмет в руках)
world.ignoreEntity = -1;                // CWorld::pIgnoreEntity (обычно не задан)
const auto out = camera.ProcessFrame(pad, ped, in, &cone, &hooks);
```

- Пед игрока в `CollisionWorld` не хранится (списков педов нет), поэтому его исключать не
  нужно; предмет в руках, если он добавлен как объект, — в `extraEntitiesToIgnore`
  (в exe это делает CCamera::CameraGenericModeSpecialCases 0x50CD30).
- Без `cone.camera` хост сам ставит `world.cameraCollisionVars` (gCurCamColVars камеры) и,
  если нужно состояние как в exe, копирует `cone.LastRadiusUsed()` в
  `camera.State().lastCollisionRadius` после кадра с попаданием.
- Флаги `collideWithBuildings/Objects/Vehicles` по умолчанию включены (как в образе exe).

## Не перенесено / не проверено

- Машины: CheckCameraCollisionVehicles (IsThisVehicleSittingOnMe, gpLastSittingOnEntity,
  относительная скорость) — в мире нет машин; флаг bDontCollideWithFlyers у машины игрока в
  CheckCameraCollisionBuildings; подмена pIgnoreEntity машиной из задачи посадки
  (CTaskComplexEnterCar::GetCameraAvoidVehicle 0x63A690) — без машин не нужна.
- CheckPeds / CheckCameraCollisionPeds (0x4154A0 / 0x415320) конусом не вызываются.
- Переполнение scan code (uint16 + ClearScanCodes в exe, uint32 в порте) — на результат не
  влияет.
- Модели COL1: как и остальные примитивы, порт читает сжатые вершины `ColModel::vertices`
  (загрузчик сжимает их, с exe не сверено — в конвертированном content записей COLL нет).
- Реальное x87-железо (оракул — Unicorn), UE-сборка и рантайм, Source/SaUnreal не менялся.
