# Отражения и блик машин (CCustomCarEnvMapPipeline)

Ветка `agent/car-envmap`. Жалоба: машины выглядят неосвещёнными, «плоскими». На PC направленный
свет педов и машин равен нулю (`dynamic-light.ru.md`), объём машине даёт конвейер
`CCustomCarEnvMapPipeline`: отражение окружения, «волна» по второму набору UV и блик
фиксированного конвейера D3D9 со своим источником `g_GameLight`. Источник истины — дизассемблер
gta_sa.exe 1.0 US (`tools/exe_disasm.py`); gta-reversed (`Pipelines/CustomCarEnvMap`) — только
карта имён.

## Как в exe

`CustomPipeRenderCB` (0x5D9900) вызывается для каждого атомика машины и идёт по его мешам
(материалам).

- `specIntensity = gSpecIntensity (0x8D12D0) * 1.85`. `gSpecIntensity` ставит
  `CRenderer::SetupLightingForEntity` (0x553E40): 1 в начале, затем множитель света сущности
  (0x553EEB, тот же, что уходит в `SetLightColoursForPedsCarsAndObjects`). Для «обугленной»
  сущности (`bRenderScorched`) остаётся 1.
- Флаги материала лежат в `RpMaterial::surfaceProps.specular` (+0x10), их ставит
  `CustomPipeMaterialSetup` (0x5DA560): бит 0 — EnvCam, бит 1 — EnvWave (имя текстуры
  отражения начинается с `x`), бит 2 — specular. Env нужен байт shininess ≠ 0 и текстура;
  specular — specularity ≠ 0 и текстура, найденная при чтении (0x5D9880).
- Данные плагина (0x5D8BE0 из 0x5D9660): scale и transScale × 8 в `int8`, shininess × 255 в
  `uint8`, всё через `_ftol` (усечение): shininess 0.09 → 22.
- `noReflections` = флаги атомика (`GetAtomicId`, 0x732370) & 0x6000 (низкодетальные атомики
  и атомики с «уникальными» материалами). EnvCam и EnvWave при нём выключены; specular при
  нём остаётся только с качеством эффектов ≥ 2 (`g_fx.GetFxQuality()`, 0x49EA50).
- **Specular** (нужно ещё `D3DRS_LIGHTING`): `spec = min(1, specIntensity * specularity * 2)`,
  `power = specularity * 100`; `RwD3D9SetLight(1, &g_GameLight)`, `RwD3D9EnableLight(1, 1)`,
  `D3DRS_SPECULARENABLE = 1`, `D3DRS_LOCALVIEWER = 0`, `D3DRS_SPECULARMATERIALSOURCE = MATERIAL`.
  После отрисовки меша свет 1 и specular выключаются (0x5D9F0B).
- **`g_GameLight`** (0xC02CB0) раз в кадр заполняет `PreRenderUpdate` (0x5D8870, из
  `CCarFXRenderer::PreRenderUpdate`, вызов 0x53DFCE перед `RenderRoads`): направленный свет
  вдоль `at` кадра `pDirect` (нормализован `CVector::Normalise`), **diffuse 0.25, ambient 0.75,
  specular 0.65**, range 1000, attenuation0 1. То есть у материала с бликом свет 1 добавляет не
  только блик: ambient материала умножается на (1 + 0.75), а diffuse получает 0.25 · max(N·L, 0)
  от солнца. Это и есть «освещённость» кузова на PC.
- **EnvCam** (0x5D9B4A): стадия 1 = `MULTIPLYADD` (CURRENT + TEXTURE · TFACTOR), TFACTOR —
  серый `min(255, ftol(shininess/255 · specIntensity · 254))`; координаты —
  `D3DTSS_TCI_CAMERASPACENORMAL`, `D3DTTFF_COUNT3 | PROJECTED`, матрица `D3DTS_TEXTURE1`:
  scaleX, scaleY на диагонали, в третьей строке (u, v, 1). Итог: `(nx·sx/nz + u, ny·sy/nz + v)`
  от нормали в пространстве вида. Сдвиг (0x5D84C0): `u = -((x - ftol(x/s)·s)/s)`,
  `s = transScale · 50` м, по позиции кадра клампа (машины); то же для y.
- **EnvWave** (0x5D9CB8, нужен второй набор UV — `rpGEOMETRYTEXTURED2`): стадия 1 =
  `BLENDFACTORALPHA` (TEXTURE поверх CURRENT по альфе TFACTOR), альфа
  `min(255, ftol(specIntensity · 24))`; координаты — UV1 плюс (u, v) (0x5D8590): состояние
  атомика (offsetU, prevPos) обновляется, только если у материала ещё не тот `renderFrame`:
  доля позиции в плитке `transScale · 50` м (зеркально в чётных плитках), сумма по x и y;
  `offsetU ± |prev − curr|` (минус при движении против оси «вперёд» машины), с заворотом в
  [0, 1); `u = −offsetU`, `v = clamp(up.x + up.y, 0, 0.1)`, а при `up.z < 0` — `1 − v`.
- **Материал D3D** (0x5DA790, без prelight): при `rpGEOMETRYMODULATEMATERIALCOLOR` и цвете ≠
  непрозрачный белый diffuse = цвет · `surfaceProps.diffuse`, ambient = цвет · сумма ambient-светов
  (`AmbientSaturated`, 0x8E2418 — простая сумма, 0x7561ED) · `surfaceProps.ambient`;
  `D3DRS_AMBIENT` = белый. Иначе цвет считается белым. Перед этим (0x5D9E43) восемь
  «маркерных» цветов (слоты покраски и фары) заменяются чёрным — к моменту отрисовки их уже
  подменил `SetEditableMaterials`.
- Стадия 0 (0x5DA6A0): текстура × diffuse. Блик прибавляется после стадий, затем туман.
- Текстуры из словаря с точечным фильтром игра переводит в линейный
  (`RwTextureGtaStreamRead`, 0x730F58: 1 → 2, 3 → 4), поэтому отражение всегда сглажено.

Расхождения с gta-reversed (afbc26d7): в формулах нет; `isBlownUp` там — исправление
SilentPatch под `notsa::IsFixBugs()`, в exe его нет.

## Порт: ядро

`Source/SaGameCore/Public/CarEnvMap.h`, `Private/CarEnvMap.cpp`:

- `CarEnvMapFtol` (0x821B40), `PackCarEnvMapMaterial` (0x5D8BE0), `CarEnvMapMaterialFlags`
  (0x5DA560);
- `CarEnvMapRenderMesh` — один меш колбэка: условия, spec/power, матрица и TFACTOR EnvCam,
  преобразование и альфа EnvWave с состоянием атомика и штампом кадра материала;
- `CarEnvMapPreRenderUpdate` — `g_GameLight`;
- `IsCarEditableMaterialColour`, `CarEnvMapSetMaterial` — D3DMATERIAL9 из 0x5DA790;
- `LightCarVertex` — повершинный свет фиксированного конвейера D3D9 с этим материалом
  (свет 0 — направленный свет игры, свет 1 — `g_GameLight`), `CarEnvMapPixel` — стадии текстур
  и прибавление блика. Это уже не код exe, а правила Direct3D 9 (см. «Допущения»).
- `EntityLights::fxEnvMapLightMult` — `gSpecIntensity`; его ставит
  `SetLightColoursForPedsCarsAndObjects` (в exe это два соседних вызова с одним значением).

## Проверка

- `tools/prepare_car_envmap_oracle.py` (CMake: `SA_CAR_ENVMAP_EXE`), тест
  `car_envmap_executable_comparison`: оригинальный `CustomPipeRenderCB` исполняется в Unicorn
  (x87 PC=24) на атомике из одного меша, обёртки Direct3D RenderWare заменены регистраторами;
  состояние снимается в момент вызова отрисовки. Побитово совпали 6747 записей:
  403 упаковки данных плагина, 144 набора флагов, 200 `g_GameLight`, 6000 мешей (1359 EnvCam,
  1378 EnvWave, 2382 со specular): включение света 1 и `SPECULARENABLE`, D3DMATERIAL9
  (diffuse, ambient, specular, power), операция стадии 1, матрица `D3DTS_TEXTURE1`, TFACTOR,
  состояние волны и штамп кадра после вызова. Входы: случайные позиции ±3000 м, наклоны и
  перевороты, движение вперёд/назад/вбок, флаги атомика, качество эффектов 0–3, свет выключен,
  материалы с обоими флагами env (в exe побеждает волна — её блок идёт вторым).
- `car_envmap_behavior` — поведенческие проверки без exe (те же формулы на понятных числах,
  свет вершины и стадии).
- Не сравнивалось с exe: сам результат Direct3D (свет вершины, деление проекции, сложение
  стадий) — это поведение D3D9, а не кода игры; ambient/emissive материала для prelit-геометрии
  (у машин её нет) в ядре не разведены.

## Порт: хост UE

- `SaVehicleContent`: из `extras.gtasa` материала читаются `surfaceProperties` (ambient,
  diffuse), `envMap` / `reflection` (scale, transScale, shininess — упаковываются как в exe),
  `specular.factor`, текстура отражения (картинка glb по имени или файл по uri); флаги —
  `CarEnvMapMaterialFlags` (волна — `mode: wave`, конвертер выводит его из буквы `x`).
  Читается `TEXCOORD_1`.
- `tools/ue_car_vertex_material.py` → `/Game/SaMaterials/Peds/M_GtaCarVertex`: вершинная стадия
  считает свет как D3D (материал 0x5DA790, свет 1 с ambient 0.75 / diffuse 0.25, блик с
  half-вектором `normalize(L + (0, 0, −1))` в пространстве вида) и координаты стадии 1;
  пиксельная — текстура × свет, волна (lerp по альфе) или EnvCam (+ текстура × серый, деление
  на nz в пикселе), + блик, туман. Параметры: `SurfaceProps`, `GameLight`, `Specular`,
  `EnvTransform`, `EnvParams`, `EnvTexture` (значения по умолчанию дают прежнюю картинку).
- `ASaVehicle`: `SetLights` передаёт направление `g_GameLight`; `DrawVisual` каждый кадр
  отрисовки вызывает `UpdateEnvMap` — `CarEnvMapRenderMesh` на каждый материал с позицией
  машины между шагами (интерполированной) — и шлёт в материал только изменившиеся параметры.
  Непрозрачным секциям в UV1 кладётся второй набор UV.

## Проверка в игре (offscreen)

Ядро: ctest 108/108 с опциями оракулов main и `SA_CAR_ENVMAP_EXE`. Игровая цель
`SaUnreal Win64 Development` собирается; упаковка BuildCookRun
(`-map=/Game/Maps/WorldStream`) в `build/package-check` ветки, материал скукан без ошибок шейдера.
Снимки (1280x720, `-RenderOffscreen -SaBootstrapCapture`, полдень, погода 0, Grove Street):

```
SaUnreal.exe /Game/Maps/WorldStream -RenderOffscreen -d3d11 -ResX=1280 -ResY=720 -windowed -nosound
  -SaNoAudio -SaNoScripts -SaNoPopulation -SaClock=12:00 -SaWeather=0 -SaVehicle=infernus
  -SaVehicleAt=2493,-1668,60,13.9 -SaCamera=2488.5,-1663.5,14.6 -SaLookAt=2493,-1668,13.2
  -SaBootstrapSmokeSeconds=25 -SaBootstrapCapture -SaCaptureName=envmap_infernus
```

infernus и greenwoo: капот и крыша (обращены к солнцу) светлее бортов, на них блик; борта и
колёса темнее прежнего (surface ambient). Волна при 17 % альфы на стоящей машине едва заметна.
С эталонным кадром оригинальной игры снимки не сравнивались; в движении не снималось.

## Отклонения (явные)

- **Освещение материала изменилось для всех машин**: раньше цвет × ambient-свет (surface
  ambient считался 1). Теперь как в exe: × `surfaceProps.ambient` (у ванильных машин обычно
  0.5, см. данные) и, для материалов с бликом, × 1.75 + 0.25 · N·L. Материалы без блика стали
  темнее, кузов получил затенение по солнцу.
- **Состояние волны одно на машину**, штампы кадра материала — свои у каждой машины. В exe
  состояние своё у каждого атомика (кузов, двери, капот…), а штамп — у материала модели:
  за кадр волну двигает только первый атомик, нарисованный с этим материалом, — в том числе
  только первая из нескольких машин одной модели; остальные стоят со своим смещением. Порядок
  отрисовки атомиков exe в порте не воспроизводится, поэтому у порта волна едет на всей машине
  и на каждой машине. Ядро квирк хранит и проверено на нём.
- **Позиция** для сдвига отражений — интерполированная между шагами 30 Гц (кадр отрисовки),
  оси — последнего шага.
- **Качество эффектов** принято 2 («высокое»); влияет только на атомики с флагами 0x6000,
  которых хост не рисует (vlo-LOD и повреждённые детали не выводятся).
- Деление проекции EnvCam защищено от nz = 0 (|nz| < 1e-6 → 1e-6); D3D там даёт бесконечность.
- **С опцией RT-отражений** (ADR 0184, только с солнцем Modern) lit-копия `M_GtaCarVertex` гасит
  env-map там, где материал получает RT-отражение (`ReflectionSurface.b`), а силу env-map и степень
  блика переводит в Specular и Roughness (`sa::reflections::CarSurface`). Блик exe (свет 1)
  остаётся. Стёкла (`M_GtaCarVertex_Alpha`) — со своим env-map, как без опции.

## Допущения (не проверены по exe)

- Вид D3D у RenderWare: x вправо, y вверх, z вперёд (первый столбец обратной матрицы камеры
  со знаком минус) — совпадает с пространством вида UE, поэтому нормаль берётся из
  `TRANSFORM_View`. Знак u у EnvCam зависит от этого.
- Блик D3D считается только на вершинах, обращённых к свету (N·L > 0), как в реализациях
  фиксированного конвейера; в документации D3D9 этого условия нет.
- Геометрия машин имеет `rpGEOMETRYMODULATEMATERIALCOLOR` и не имеет prelight; `D3DRS_LIGHTING`
  включён. Свет 0 RenderWare (pDirect) даёт только diffuse (на PC его цвет ноль).

## Не перенесено

- Отражения и блик на **полупрозрачных материалах** (стёкла рисуются `M_GtaWorld_Alpha`):
  в данных у части стёкол есть `envMap` и `specular`.
- Запасные пути без `M_GtaCarVertex` (`M_GtaPedVertex` с цветами на CPU, `M_GtaPed`) — без
  отражений, блика и surfaceProps.
- Обугленные машины (`bRenderScorched`: свет 0.18, `gSpecIntensity` = 1 — в exe остов блестит),
  `CPointLights` (ночные фонари) — как и раньше, см. `dynamic-light.ru.md`.
- MatFX-материалы (`dualTexture`, `bumpMap`), грязь (`dirt`), коэффициент `envMap.coefficient`
  (MatFX; конвейер машин его не читает).
- Попутно замечено (не трогалось): базовые текстуры машин хост фильтрует по сэмплеру glb
  (точечный), а игра переводит точечный фильтр в линейный (0x730F58).

## Содержимое

`M_GtaCarVertex.uasset` пересоздаётся скриптом (Content не в git):
`UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript -script=<путь без пробелов>/ue_car_vertex_material.py
-unattended -nop4 -NullRHI`. Старый код хоста с новым материалом рисует как раньше.

## Баг 311: мерцание деталей машин — на неподвижной машине не воспроизводится

Проверено после исправления ночного блика (confident-tesla):

- Неподвижные машина и камера (Infernus у Гроув-стрит, `tools\port_ab_frames.ps1 -Burst 30`, область
  машины 380,300–840,480, пакет ветки): полдень без марева (`-SaNoWeatherFx`) — 0,000 % «мигающих»
  пикселей (меняются 0,15 %), камера ближе — 0,000 %; полночь — 0,019 % на весь кадр. С TAA
  (`-SaGfx=aa:taa`) так же. Z-fighting наклеек на неподвижной машине дал бы мигание — его нет.
  Днём с маревом мигают 1,4 % кадра — контуры на фоне неба (heat haze), не машина.
- Текстуры машин: все 573 текстуры TXD машин в `models/gta3.img` чистого оригинала и
  `generic/vehicle.txd` (включая `vehicleenvmap128`, `xvehicleenv128`, `vehiclespecdot64`) —
  один уровень, без флага автомипов (`tools/txd_mip_report.py`); в конвертированном контенте все
  3709 ссылок — `mipmaps: false`. Порт грузит их так же — один уровень, линейный фильтр
  (`SaVehicle.cpp`). Блик и свет считаются на вершинах, как D3D (`M_GtaCarVertex`). Источник
  мерцания при движении (выборка уровня 0 без мипов на мелких гранях) у порта и exe один и тот же.

Что осталось: мерцание в движении (машина едет или камера кружит). Нужен кадр/запись оригинала в движении
с тем же местом, либо инструмент: серия кадров с медленно движущейся камерой вокруг неподвижной машины
у обоих (FrameCapture умеет только неподвижные кадры) и сравнение доли «мигающих» пикселей на машине.
Если подтвердится, что в порту мерцает сильнее, — вариант исправления за опцией: мипы для текстур машин,
построенные при загрузке (как ADR 0031 для мира), с сохранением альфа-покрытия для DXT1-деталей,
рисуемых альфа-тестом.
