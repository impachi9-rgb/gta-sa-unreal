# Мировые запросы линий и сфер (CWorld) → SaGameCore

Ветка `agent/line-tests`, worktree `sa-unreal-agent5`, база `8ce9cd8` (main).
Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`); gta-reversed
`afbc26d7` — только карта имён. Установка `gta sa glb` только читалась.

## Что сделано

- `CollisionTests.h/.cpp` (черновик) теперь в CMake-сборке и сверен с exe:
  `TestLineSphere` (0x417470), `TestLineTriangle` (0x413AC0),
  `TestLineOfSight` (0x417730 → тело Hoodlum 0x1564C40). Код не менялся,
  уточнены комментарии.
- `CollisionWorld.h` дополнен (существующие функции и их поведение не
  менялись), реализация — новый `CollisionWorldQueries.cpp`:

| Функция порта | Адреса exe |
| --- | --- |
| `AddDummy` | CEntity::GetBoundRect 0x534120 + CEntity::Add(rect) 0x5347D0 (список CSector::m_dummies) |
| `AddObject` | CPhysical::Add 0x544A30 (CRepeatSector::m_objects, без зажима к карте) |
| `ProcessLineOfSight(…, Query)` | CWorld::ProcessLineOfSight 0x56BA00, …Sector 0x56B5E0, …SectorList 0x566EE0 |
| `GetIsLineOfSightClear` | 0x56A490, …SectorClear 0x568AD0, …SectorListClear 0x564970 |
| `ForEachClearSector` | обход секторов 0x56A490 (с ранним выходом) |
| `ProcessVerticalLine(…, Query, poly)` | 0x5674E0, …Sector 0x564500, …SectorList 0x5632B0 |
| `ProcessVerticalLineFillGlobeColPoints` | 0x567620, 0x564420, 0x5636A0 (gaTempSphereColPoints 0xB9B250, счётчик 0xB7CD7C) |
| `FindGroundZForCoord` | 0x569660 |
| `FindRoofZFor3DCoord` | 0x569750 |
| `TestSphereAgainstWorld` | 0x569E20, …SectorList 0x566140 (CCollision::ProcessColModels) |
| `CameraToIgnore` (private) | CWorld::CameraToIgnoreThisObject 0x563F40, CGarages::IsModelIndexADoor 0x448AF0 |

Флаги запроса `CollisionWorld::Query`: buildings, vehicles, peds, objects,
dummies, seeThroughCheck, cameraIgnoreCheck (в exe — `ignoreSomeObjectsForCamera`),
shootThroughCheck. Состояние мира как глобалы exe: `ignoreEntity`
(CWorld::pIgnoreEntity 0xB7CD68), `cameraCollisionVars` (gCurCamColVars
0x8CCB80), `weaponSpreadRate` (CWorld::fWeaponSpreadRate 0xB7CD64).
Свойства поверхностей — `CollisionWorld::surfaces`
(`SurfaceInfos::MakeCollisionFilters()`), как и раньше.

Динамические сущности: машин и педов в мире нет — списки
CRepeatSector::m_vehicles/m_peds всегда пустые, флаги vehicles/peds ничего не
дают (в FillGlobe пустой список всё равно «сообщает», заполнено ли что-то, —
сохранено). Ветки педов (bIncludeDeadPeds/bIncludeBikers, AnimatePedColModelSkinned),
машин (особая колмодель, колёса bIncludeCarTyres) не перенесены. Объекты
(CObject) поддержаны как статические: модель, матрица, usesCollision и
данные камеры.

Особенности exe, сохранённые в порте:
- CameraToIgnoreThisObject проверяется только для списков объектов (во всех
  четырёх запросах): двери — никогда; m_nCameraAvoidObject 1 — при
  gCurCamColVars ≥ 10, 2 — никогда, 3 — при < 10, иначе всегда.
- fWeaponSpreadRate: в ProcessLineOfSightSector обнуляется на время зданий и
  возвращается для остальных списков, только если был > 0 (иначе остаётся 0).
  Расширяет bounding box, bounding sphere и сферы (не боксы и треугольники) на
  расстояние от начала линии до позиции сущности × spread и сужает обратно
  обратными операциями (float-дрейф модели сохраняется).
- Индекс CRepeatSector — непережатые индексы `& 15`, CSector — зажатые 0..119.
- FillGlobe: при попадании до конца линии точка сохраняется, scan code
  сущности ставится в current − 1, и та же сущность проверяется снова с
  начала, смещённого на 0.1 м за точку. Линия, начинающаяся внутри бокса,
  попадает в своё начало, поэтому сплошной бокс проходится точками через
  0.1 м (до 32 точек). Сущность не возвращается; pIgnoreEntity не проверяется.
- FindGroundZForCoord/FindRoofZFor3DCoord: здания + dummies, без попадания 20.
  Существующий `FindGroundZFor3DCoord` (0x5696C0) — только здания, как в exe.
- TestSphereAgainstSectorList ставит scan code до проверок ignore,
  usesCollision и камеры; сравнивает |центр − GetBoundCentre| < r + R модели.

## Сверка с exe (Unicorn)

`tools/prepare_world_lines_oracle.py` + `tests/collision_world_comparison.cpp`,
CMake: `-DSA_LINES_EXE=<gta_sa.exe> -DSA_LINES_CONTENT=<…/content>` (тест
`collision_world_executable_comparison`; фикстура генерируется в
`build/…/lines_oracle/`, ~2 мин). Мир оракула — реальный: все не-LOD
размещения из `maps/gta.dat`, `maps/default.dat` и потоковых IPL
(`maps/streaming.json`), у модели которых есть запись COL2/COL3: 44 845
сущностей (28 737 CBuilding, 13 637 CDummyObject, 2 471 CObject). Модели из
`data/object.dat` — dummies (15 % — CObject), остальные — здания;
usesCollision = флаг volumes колмодели (2 % случайно выключено); двери и
m_nCameraAvoidObject — частично из object.dat, частично случайно, для
покрытия. Матрицы — из IPL-кватерниона (передаются в фикстуре побитово).

В эмуляторе всё строит код exe: модели (CBaseModelInfo в ms_modelInfoPtrs,
CColModel/CCollisionData с face groups и плоскостями от CColTrianglePlane::Set),
сущности, списки секторов — настоящие CEntity::Add/CPhysical::Add c пулами
CPtrNodeSingleLink/DoubleLink/CEntryInfoNode, surfinfo.dat — оригинальным
загрузчиком (эмулятор оракула поверхностей). Порт строит мир из фикстуры
своими AddBuilding/AddDummy/AddObject. Результат последнего прогона, 0
расхождений, побитово (точка, нормаль, 6 байт поверхностей, сущность,
spread после запроса, CStoredCollPoly):

| Что | Сравнений |
| --- | --- |
| списки секторов (здания, dummies, все 5 списков repeat) | 29 568 |
| CWorld::ProcessLineOfSight | 8 000 |
| CWorld::GetIsLineOfSightClear | 6 000 |
| обход секторов GetIsLineOfSightClear (перехват 0x568AD0) | 3 000 |
| CWorld::ProcessVerticalLine | 6 000 |
| ProcessVerticalLine_FillGlobeColPoints | 2 000 |
| FindGroundZForCoord / FindRoofZFor3DCoord / FindGroundZFor3DCoord | по 2 000 |
| CWorld::TestSphereAgainstWorld | 4 000 |
| CCollision::TestLineSphere | 20 000 |
| CCollision::TestLineOfSight (с see/shoot) | 8 000 |
| CCollision::TestLineTriangle | 5 640 |
| биты see/shoot-through поверхностей exe vs `MakeCollisionFilters` | 256 |

Попаданий: LOS 3 013, clear заблокировано 2 298, вертикаль 3 033, globe 996,
сфера 1 798, TestLineOfSight 2 757, TestLineTriangle 3 269. Покрытие фильтров
(только порт, LOS без spread): переключение seeThrough меняет результат в 145
запросах, shootThrough — в 128, cameraIgnore — в 31; треть линий нарочно проходит через объекты и модели с
see/shoot-through материалами. Запросы задают случайные pIgnoreEntity,
gCurCamColVars, spread (в т. ч. отрицательный) и наборы списков.

Детали оракула: x87 PC=24 (FPCW 0x7F); guard-флаги 0x9659F8, 0x965A28,
0x9689D0 и новый 0x9659A8 (статическая CMatrix в TestLineOfSight); секция
Hoodlum 0xCB1000 выполняет проверки трассировки `push ss / pop ss / pushfd` —
для `pop ss` в GDT эмулятора задан плоский дескриптор данных ring 0 (SS=0x10),
код не патчится, TF читается нулём; кэш LRU CalculateTrianglePlanes обойдён
(плоскости заданы заранее), как в старом оракуле.
Удалён `tools/collision_tests_oracle.py` (черновик) — его tls/tlos вошли в
новый оракул.

## Расхождения с gta-reversed afbc26d7 (порт следует exe)

- ProcessLineOfSightSector: exe передаёт doCameraIgnoreCheck в список
  объектов (0x56B701–0x56B70A), upstream — false везде.
- FindGroundZFor3DCoord: exe — только здания (0x5696CF: dummies = 0),
  upstream — здания и dummies.
- CCollision::TestLineOfSight: exe пропускает see/shoot-through поверхности,
  upstream `ShouldTest` проверяет только их.
- GetIsLineOfSightClear: в одной строке/колонке exe идёт от сектора начала к
  сектору цели (как ProcessLineOfSight), upstream — сверху вниз.
- ProcessLineOfSightSectorList: usesCollision проверяется до камеры и до
  scan code; TestSphereAgainstSectorList: scan code ставится до проверок
  ignore/usesCollision/камеры (на результат не влияет, перенесено как в exe).
- CPhysical::Add не зажимает прямоугольник к карте (в upstream код под `#if 0`).
- ProcessVerticalLineTriangle (0x4147E0) пишет в CStoredCollPoly только
  вершины и m_bIsActual (0x414D29), не освещение.

## Освещение CStoredCollPoly (исправлено при слиянии)

Сначала считалось, что exe не пишет освещение в CStoredCollPoly, а
`sa::ProcessVerticalLine` пишет. Это неверно: за 0x414D29 (`m_bIsActual = 1`)
идут `movzx ecx, byte [edi+7]` / `mov [eax+0x28], ecx` (0x414D2D) — освещение
треугольника ложится в poly по смещению 0x28. Оракул читал байт 0x25
(выравнивание) вместо 0x28; при слиянии формат исправлен на `<9fB3xB`, а
сохранение/восстановление `poly->light` в мировом `ProcessVerticalLine` убрано.
`Collision.cpp` был прав.

## Не проверено / не перенесено

- Списки машин и педов, ветки педов/колёс/bIncludeDeadPeds/Bikers.
- Переполнение scan code: exe — uint16 с ClearScanCodes (0x563470) на 0xFFFF,
  порт — uint32 (на результат не влияет).
- FillGlobe: в exe CColPoint — неинициализированный слот стека; поля, которые
  линии не пишут (lightingA, depth), у первой точки — мусор стека. Порт и
  оракул начинают с нулей; depth не сравнивался.
- Большие здания (LOD-списки) запросы не обходят; оракул их не добавляет.
- Матрицы сущностей без статической матрицы (только курс) exe строит в
  GetMatrix из CSimpleTransform; здесь матрица всегда задана вызывающим
  (`EntityMatrixFromIpl` из `Placement.h` с exe побитово не сверен).
- Сборка UE и интеграция в GameMode не проверялись; Source/SaUnreal не менялся.

## Интерфейс для хоста

1. `AddModel` на каждую колмодель; для каждого не-LOD IPL-размещения:
   модель с записью в object.dat (m_nObjectInfoIndex ≠ −1) — `AddDummy`,
   иначе `AddBuilding`; `usesCollision = model.hasCollisionVolumes`.
   Превращённые в CObject (стриминг рядом с игроком) — `AddObject` с
   `ObjectCamera{door = (флаги модели & 0x7800) == 0x3800, avoid = колонка K
   object.dat}`. Порядок добавления = порядок голов списков.
2. `surfaces = SurfaceInfos::MakeCollisionFilters()`.
3. Камера: `cameraCollisionVars` перед запросами камеры; оружие:
   `weaponSpreadRate` перед ProcessLineOfSight (после запроса — как в exe).
4. `ignoreEntity` — индекс сущности или −1 (TestSphereAgainstWorld берёт
   свой параметр `ignore`).
