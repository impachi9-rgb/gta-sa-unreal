# Свет машин и велосипеда (баг 33)

Ветка `claude/bike-light-d353e5`. Жалоба: BMX у стены освещён ровно, без затенения. Источник
истины — gta_sa.exe 1.0 US (MCP `sa-exe`); gta-reversed — карта имён. Продолжение
`dynamic-light.ru.md` (яркость поверхности) и `car-envmap.ru.md` (конвейер машин).

## Что было не так

1. **Машины скриптов не освещались вовсе.** `SetLights` (то есть `CVehicle::SetupLighting`)
   хост вызывал только для машины игрока, трафика и поездов. Машина `CREATE_CAR` (BMX в INTRO
   до посадки) и машины, из которых игрок вышел, оставались со значением по умолчанию
   `ASaVehicle::Lights` — белый ambient 1, directional 0: все материалы рисовались с полным
   цветом при любом времени суток и в любой тени, у рамы с бликом ambient ещё × 1.75
   (`g_GameLight`) — насыщение. В exe `CVehicle::PreRender` и `SetupLighting` идут для каждой
   рисуемой машины, вне зависимости от физики. Это и есть «плоский и яркий» BMX на снимке:
   до посадки он машина скрипта. (Замер 2026-11-14 в `status.ru.md`, где свет BMX совпал со
   светом CJ, был с BMX машиной игрока.)
2. **Полупрозрачные материалы машин освещал мировой материал.** Материалы `alphaMode BLEND`
   рисовались `M_GtaWorld_Alpha`: prelight 0 + мировой `Amb` из MPC (не `Amb_Obj`, без
   множителя сущности, без surfaceProps, без отражений и блика). У BMX это колёса (`bmxwheel`)
   и детали (`bmxdetail`) — большая часть модели. В exe альфа-атомики машины рисует тот же
   `CCustomCarEnvMapPipeline::CustomPipeRenderCB` с тем же светом: `CVisibilityPlugins` только
   сортирует и смешивает их.
3. Ядро: `GetAmbientRed_Obj`/`Green`/`Blue` (0x560360..0x560380) в exe читают поле как есть, без
   `gfLaRiotsLightMult` (умножают только `GetAmbientRed` 0x560330.. и `*_BeforeBrightness`
   0x560390..); порт умножал. Константа «трети» в `GetLightingFromCol` — 0x863C10 =
   `0x3EAAAA9F` (0.333333f), порт брал точную 1/3f (расхождение в 1 ulp у 20 из 3000 случаев).
   Найдено оракулом ниже.

Чего здесь **нет**: направленного света. На PC он равен нулю (`dynamic-light.ru.md`,
2026-11-13), поэтому материалы без блика (у BMX это всё, кроме рамы `paint primary`) и в exe
освещены одним ambient'ом, ровно. Затенение по солнцу на PC даёт только `g_GameLight`
(diffuse 0.25 · max(N·L, 0)) у материалов с бликом. Насколько ровным BMX выглядит в оригинале,
надо сверить кадром оригинала в том же месте; кадр не снимался.

## Как в exe

- `Light::SetLightsWithTimeOfDayColour` (0x7354E0), раз в кадр: ambient объектов
  `0xC886C4..CC = GetAmbient*_Obj() * CCoronas::LightsMult` (0x8D4B5C), при вспышке молнии
  (0xC812CC) — 1; directional `0xC886B4..BC = m_fIllumination (0xB7C544) * 0.99609375 (0x86C2F4)
  * LightsMult`, один серый; кадр света — матрица с at = −`m_vecDirnLightToSun` (0xB7CB14),
  right/up — векторные произведения с (0, 0, 1) (`RwFrameTransform` 0x7F0F70).
  `m_vecDirnLightToSun` пишет только `CTimeCycle::Initialise` (0x5BC026..0x5BC066):
  (cos(−3π/4)·cos(π/4), sin(−3π/4)·cos(π/4), sin(π/4)) после `Normalise` = (−0.5, −0.5, 0x3F3504F3),
  в любой час; это не вектор к солнцу `m_VectorToSun` (до 2026-11-25 порт брал его — баг 296,
  `moon-aa-296-300-301.ru.md`). Свет идёт сверху: at = (0.5, 0.5, −0.7071).
- `CVehicle::SetupLighting` (0x553F20): `ActivateDirectional`, затем
  `CRenderer::SetupLightingForEntity` (0x553E40):
  - `SetFxEnvMapLightMult(1.0)` — значение строит заглушка защиты 0x401FC0
    (`[0x1560700] + [0x4E9CA6]` = 0x4DB1FD17 + 0xF1CE02E9, перенос отбрасывается → 0x3F800000);
  - обугленная (`+0x40 & 0x20000000`): `WorldReplaceNormalLightsWithScorched(…, 0.18)` (0x7357E0)
    — цвет ambient-света 0.18, флаги directional-света (+2) = 0; возврат 0;
  - иначе `m = (GetLightingFromCol(1) * (1 − 0.05) + 0.05) * GenerateLightsAffectingObject(…)`,
    `SetFxEnvMapLightMult(m)`, `SetLightColoursForPedsCarsAndObjects(m)` (0x735D90):
    directional `0xC88694 = 0xC886B4 * m`, ambient `0xC886A4 = m_BrightnessAddedToAmbient +
    0xC886C4 * m` по каналам; `RpLightSetColor` (0x751A90) обоим светам.
- `CPhysical::GetLightingFromCol` (0x5447B0): `(B + R + G) * 0.333333f + яркость поверхности`
  (геттеры `*_BeforeBrightness` с множителем беспорядков); снаружи ещё `* (Σ postFx1 / 765 · 0.5
  + 0.5) + Σ postFx2 / 765 · 0.5`.
- Материал D3D (0x5DA790): альфа diffuse = альфа цвета материала (при модуляции и цвете не
  белый), иначе 1 — она же альфа освещённой вершины; стадия 0 умножает её на альфу текстуры.

## Порт: ядро

`EntityLighting.h` / `.cpp`:
- `EntityLightingTimeCycle` — всё, что эта цепочка читает из `CTimeCycle` (поля
  `m_CurrentColours` с их смещениями, множитель беспорядков, вектор к солнцу, добавка яркости);
  `EntityLightingInputs(const TimeCycle&)` заполняет её. Прежние функции с `const TimeCycle&`
  остались обёртками.
- `SetupLightingForEntity(cycle, frame, contactBrightness, pointLights, scorched)` — 0x553E40
  целиком, с обугленной веткой (раньше она жила в хосте, `ASaVehicle::SetLights`).
- Исправлены п. 3 выше.

## Проверка

- `tools/prepare_entity_lighting_oracle.py` (CMake: `SA_ENTITY_LIGHTING_EXE`), тест
  `entity_lighting_executable_comparison`: оригинальные `SetLightsWithTimeOfDayColour`,
  `GetLightingFromCol` и `SetupLightingForEntity` (с `SetLightColoursForPedsCarsAndObjects`,
  `SetFxEnvMapLightMult`, `WorldReplaceNormalLightsWithScorched`, `RpLightSetColor`,
  `GenerateLightsAffectingObject` без точечных светов и заглушкой 0x401FC0 из данных образа)
  в Unicorn, x87 PC=24; `RwFrameTransform` записывается. Побитово совпали 9000 записей:
  3000 tod (цвета кадра, at), 3000 col (внутри и снаружи), 3000 ent (444 обугленных: цвет
  ambient-света, выключение directional, gSpecIntensity 1, цвета сущности не тронуты).
  Входы: цвета 0/1/байтовые/случайные до 2, множитель беспорядков 1/0.5/случайный,
  LightsMult 0/1/случайный, вспышка, вектор к солнцу (в т.ч. вертикальный), добавка яркости.
- Нарочные поломки (6), все пойманы: множитель беспорядков у ambient объектов (639 ошибок),
  точная 1/3 (16806), gSpecIntensity обугленной 0 (445), красная добавка во всех каналах
  (2808, как у gta-reversed), множитель освещённости 1.0 вместо 0.99609375 (4005), порядок
  `(L + 0.05) * 0.95` (15380).
- `entity_lighting_comparison_behavior` — те же правила без exe; `entity_lighting_behavior`,
  `car_envmap_behavior`, `contact_lighting_behavior` проходят.
- Unreal: `SaUnreal Win64 Development` собирается. В игре не запускалось, материал не
  пересоздавался (у сессии нет `Content/`).
- Не сравнивалось с exe: `GenerateLightsAffectingObject` с точечными светами (не перенесён),
  сам свет вершины D3D9 (`car-envmap.ru.md`, «Допущения»).

## Порт: хост

- `ASaBootstrapGameMode::LightVehicle` — `SetupLightingForEntity` с яркостью поверхности машины
  и `bRenderScorched`; им освещаются машина игрока, трафик, поезда и **каждая машина скрипта**
  (кроме машины игрока и трафика) каждый кадр в `UpdateWorldParameters`, перед этим
  `CalculateLightingFromCollision`. `ASaVehicle::SetLights` больше не подменяет свет обугленной
  машины сам.
- `M_GtaCarVertex_Alpha` (если скукан) рисует полупрозрачные материалы машин тем же графом, что
  `M_GtaCarVertex`: свет машины, surfaceProps, отражения и блик (`UpdateEnvMap` теперь и для них).
  Прозрачность = альфа текстуры × альфа цвета материала. Второй набор UV у таких секций лежит в
  UV 3 (UV 1/2 остаются ночной парой для `M_GtaWorld_Alpha`). Без ассета — прежний
  `M_GtaWorld_Alpha` и предупреждение в логе один раз.

## Что сделать координатору

1. Пересоздать материалы в main checkout (Content не в git), скрипт идемпотентен и создаёт оба
   ассета: `UnrealEditor-Cmd SaUnreal.uproject -run=pythonscript
   -script=<путь без пробелов>/ue_car_vertex_material.py -unattended -nop4 -NullRHI`
   (скрипт скопировать в папку без пробелов). Затем полная упаковка (`package.ps1 -Full`): новый
   ассет `M_GtaCarVertex_Alpha` надо скукать.
2. Снимок без окна у старта INTRO (BMX до посадки) и тот же кадр оригинала — сравнить яркость
   рамы, колёс и деталей при том же времени.

## Отклонения и чего нет

- **Припаркованные машины скриптов не шагают физику**, поэтому их байты освещённости колёс —
  от последнего шага или конструктора `0x48` (день 8/15 · 0.5 = 0.267) для никогда не ехавшей;
  в exe машина после создания проходит `ProcessControl` и коллизию, и колёса берут освещённость
  земли под собой. Хост пишет об этом в лог один раз («Vehicle lights: parked script car …»).
  Правильное решение — шагать машины скриптов (отдельная задача).
- Точечные света (`CPointLights`) не перенесены: множитель 1, без дополнительных directional.
- Пространство цвета не менялось: оба материала машин считают в байтах игры (цвета и текстуры
  переводятся из линейных в sRGB в шейдере) и оставляют результат в байтах для
  `M_GtaDisplayDecode`.

## Баг 34: заднее колесо велосипеда «наизнанку»

- Модель: в `bmx.glb` у узлов `wheel_front` и `wheel_rear` нет отрицательного масштаба (матрицы
  единичные со сдвигом), меши у каждого колеса свои. Шина (`bmxtexpage`, 96 треугольников у
  обоих колёс) повёрнута гранями внутрь: и порядок вершин, и нормали смотрят к оси колеса
  (проверено скриптом по glb). Половина треугольников обода/спиц (`bmxwheel`) тоже смотрит
  внутрь — это двусторонние детали.
- exe: `CVehicle::SetupRender` (0x6D64F0) первой же командой ставит
  `rwRENDERSTATECULLMODE` (0x14) = 1 (`rwCULLMODECULLNONE`), проверено по дизассемблеру;
  `CVehicle::ResetAfterRender` (0x6D0E20) возвращает отсечение задних граней. Вся машина
  рисуется без отсечения, освещение вершин одно для обеих сторон.
- Порт рисовал `M_GtaCarVertex` односторонним: у шины оставались видны только внутренние грани
  дальней стороны — «наизнанку». Сильнее заметно у заднего колеса при виде сзади.
- Исправление: `tools/ue_car_vertex_material.py` ставит `two_sided` обоим материалам машин
  (`M_GtaCarVertex`, `M_GtaCarVertex_Alpha`). Освещение считается в вершинном шейдере
  (интерполяторы), поэтому задние грани не пересвечиваются с перевёрнутой нормалью, как и в RW.
- Не изменено: запасные пути без этих ассетов (`M_GtaPedVertex`/`M_GtaPed`/`M_GtaWorld_Alpha`
  и `-SaCarProceduralMeshes`) остаются односторонними.
- Координатору: перезапустить `ue_car_vertex_material.py` (как в разделе выше), затем
  `package.ps1 -Full`. Проверено: только компиляция; скрипт не запускался, в игре не смотрел.
