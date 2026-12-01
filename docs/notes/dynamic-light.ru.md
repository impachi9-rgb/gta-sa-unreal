# Освещённость поверхности под педом и машиной (m_fContactSurfaceBrightness)

Ветка `agent/dynamic-light`. Жалоба: у CJ и машины «статическое освещение». Причина — множитель
света сущности (`CRenderer::SetupLightingForEntity` 0x553E40) считался с
`m_fContactSurfaceBrightness = 1` всегда, а в игре это освещённость поверхности под сущностью
из lighting-байта колмодели, смешанная по дню/ночи. В ванильном `timecyc.dat` столбец `Amb_Obj`
почти не меняется за сутки (210 194 182 почти во всех часах), а направленный свет 0 (см. ниже),
поэтому именно эта освещённость даёт педам и машинам смену «день/ночь» и тень под мостами.

## Как в exe (gta_sa.exe 1.0 US)

Поле `CPhysical::m_fContactSurfaceBrightness` — `+0x12C` (проверено: `GetLightingFromCol`
0x5447B3 читает `[ecx+0x12C]`), `CPhysical::CPhysical` ставит 1.
`CCustomBuildingDNPipeline::m_fDNBalanceParam` — 0x8D12C0 (статическое значение 1), в порте
`sa::DayNightBalance` (`CCustomBuildingRenderer::UpdateDayNightBalanceParam` 0x5D7F80).
Байт освещения `CColPoint::m_nLightingB` (+0x25): младший ниббл — день, старший — ночь, 0..15.

- `tColLighting::GetCurrentLighting` (0x59F0C0, cdecl `(uint8, float scale)`, результат в ST0):
  `day*scale*(1/15)*(1-B) + night*scale*(1/15)*B`; вызывающие передают 0.5.
- Пед, `CPed::ProcessEntityCollision` (0x5E2530), блок 0x5E299A..0x5E2A5B: сразу после подсчёта
  «потолочных» точек (normal.z < −0.867) в ветке, где линия к земле нашла пол (тот же блок, что
  выставляет contactEntity / groundNormal / contactSurface). Форма инлайнена с 1/30
  (0x858F10): `L = (1-B)*day/30 + night/30*B` (`day/30` = `day*0.5/15` побитово).
  Для игрока (`m_nPedType` +0x598 равен 0 или 1): `T = ms_fTimeStep*0.1` (0x8D21E4),
  `brightness = L*T + (1-T)*brightness` — плавное приближение за каждую проверку коллизии; для
  остальных педов `brightness = L`.
- Пед в машине: хвост `CPed::PreRender` (0x5E764E): при `bInVehicle` (+0x46C & 0x100) и
  `m_pVehicle` (+0x58C) — копия яркости машины.
- Машина: `CVehicle::CalculateLightingFromCollision` (0x6D0CF0) из `CVehicle::PreRender`
  (0x6D6480, кроме поездов — `m_nVehicleSubType` +0x590 == 6): среднее
  `Σ L(m_anCollisionLighting[i]) * 0.25` по четырём байтам +0x574..0x577 (та же форма с 1/30).
  Байты пишет `CAutomobile::ProcessEntityCollision` (0x6AD12F) из `lightingB` колёсной линии —
  в порте это уже было (`VehiclePhysicsCollision.cpp`). Конструктор `CVehicle` (0x6D624B) ставит
  `0x48484848`; в порте было 0 — исправлено (`VehiclePhysicsState::collisionLighting` и
  `create_car` оракула машины, сравнение машины остаётся побитовым).
- Остальные записи +0x12C (для справки): CObject 0x59FDCA, катсценные объекты 0x5B1A67/0x5B206F,
  лодка 0.5 (0x6F11A5), поезд 0x6F6F38/0x6F9556, `CCarGenerator` → `SetCollisionLighting`
  (0x6F3986). Не портировались.

Расхождений с gta-reversed (afbc26d7) в этих формулах нет; `CPed::ProcessEntityCollision` там не
реверснут — блок восстановлен по exe.

## Порт (ядро, только добавления)

`EntityLighting.h`:
- `ColLightingCurrent(lighting, dnBalance, scale = 0.5)` — 0x59F0C0;
- `PedContactSurfaceBrightness(previous, groundLighting, dnBalance, timeStep, player)` — блок
  0x5E299A;
- `VehicleContactSurfaceBrightness(wheelLighting[4], dnBalance)` — 0x6D0CF0.

`PedPhysicsState::contactSurfaceBrightness` (1), `PedPhysicsWorld::dnBalance` (1, хост ставит
каждый кадр), вызов в `PedPhysicsCollision.cpp::ProcessEntityCollision` в том же месте, что в exe.
`VehiclePhysicsState::contactSurfaceBrightness` (1), `collisionLighting` по умолчанию 0x48.

## Проверка

`tools/prepare_contact_lighting_oracle.py` (CMake: `SA_CONTACT_LIGHTING_EXE` /
`SA_CONTACT_LIGHTING_CONTENT`), тест `contact_lighting_comparison`:
- 6144 вызова оригинального `GetCurrentLighting` (все 256 байтов × 8 балансов, включая 0, 0.5,
  1 и случайные × масштабы 0.5 и случайный) — побитово;
- 2000 вызовов оригинального `CalculateLightingFromCollision` (случайные байты колёс, баланс 0, 1,
  случайный) — побитово;
- 60 сцен × 80 кадров педа на реальных `.col` из content (первая модель — с ≥4 разными
  lighting-байтами), баланс на сцену, начальная яркость 1 или случайная, тип педа 0/1/7, шаги
  времени 0.33..2.5: яркость, позиция и флаг стояния после каждого кадра — побитово (2603 кадра
  с изменённой яркостью). Пед проходит через полный `CPed::ProcessControl` + проходы коллизий и
  сдвига exe (`PedOracle` из `prepare_ped_physics_oracle.py`).
- `contact_lighting_behavior` — поведенческие проверки без exe. Все 50 тестов ctest зелёные
  (включая `ped_physics_executable_comparison` и `vehicle_physics_executable_comparison` с
  перегенерированными фикстурами).
- UE: `Build.bat SaUnreal Win64 Development` собирается. В игре не запускалось (кук и прогон —
  у координатора).

## Хост

- `UpdateWorldParameters`: `DNBalance` (с учётом `-SaDNBalance=`) запоминается и уходит в
  `PedPhysicsWorld->dnBalance` (физика следующего кадра видит баланс прошлого — в игре баланс
  тоже обновляется в рендере после `CWorld::Process`).
- Свет CJ: `EntityLightingMultiplier(TimeCycle, PedPhysics.contactSurfaceBrightness, 1)`; в машине
  (`PlayerInVehicle`) CJ берёт яркость машины, как `CPed::PreRender`. Повершинный свет
  (`LightPedVertex`) и параметры `PedAmbient/PedDirectional` MPC идут от этого множителя.
- Машина: после `Step` — `ASaVehicle::CalculateLightingFromCollision(DNBalance)`
  (`CVehicle::PreRender`), затем `SetLights(SetLightColoursForPedsCarsAndObjects(...,
  EntityLightingMultiplier(car brightness)))` — свой свет, а не педа.
- Раньше машина рисовалась `M_GtaPed` (попиксельно, с глобальными параметрами света **педа** из
  MPC). Теперь непрозрачные материалы машины рисуются `M_GtaPedVertex` (если он скукан), цвет
  вершины считает CPU каждый кадр в `UpdateVisual`: `LightPedVertex(свет машины, нормаль в мировых
  осях, цвет материала)` — как фиксированный конвейер D3D9 RenderWare (ambient + один
  directional, × цвет материала, clamp, интерполяция по треугольнику). Цвет материала — краска
  (carcols) или `baseColorFactor` в байтах игры (sRGB от линейного, как `M_GtaPed` читает
  `BaseColorFactor`). Без `M_GtaPedVertex` остаётся прежний путь `M_GtaPed`. Стекло
  (`M_GtaWorld_Alpha`) без изменений.
- В smoke-логе строка `Ped lights:` теперь пишет `dn_balance`, `contact_brightness`,
  `vehicle_brightness`.

## Чего нет (описание)

- **CPointLights** (`GenerateLightsAffectingObject` 0x6FFBB0): для каждого активного точечного
  света в радиусе — `m_fDynamicLighting += (1-d/r)*(r+g+b)/3`, дополнительный directional
  (`AddAnExtraDirectionalLight`) с интенсивностью `1` до половины радиуса и линейным спадом к
  краю (для `PLTYPE_DIRECTIONAL` — ещё `max(2*(−dir·lightDir − 0.5), 0)`), анти-свет умножает
  возвращаемый множитель на `d/r`. Источники — `CPointLights::AddLight` из 2dfx-огней
  (фонари, `CEntity::ProcessLightsForEntity`), фар машин, вспышек и т.п.; в порте их нет, поэтому
  функция не портировалась (вернула бы 1 и не добавила бы светов). Ночные фонари на педе/машине
  требуют сначала 2dfx-огней и списка `aLights`; повершинный путь `LightPedVertex` для этого
  придётся расширить до нескольких направленных светов (RW D3D9 их поддерживает до 8).
- **Машина: env map и specular** (`CCustomCarEnvMapPipeline`): отражение окружения
  (`CCarFXRenderer::SetFxEnvMapLightMult(multiplier)` масштабирует его тем же множителем),
  блик от направленного света (specular материала) — не реализованы. Prelight (цвета вершин DFF)
  машины и `surfaceProps` материала (ambient/diffuse RW) не учитываются: принято 1/1 (по exe
  не проверено).
- `GetLightingFromCol(true)` в `SetupLightingForEntity` всегда «интерьерный» (без постэффектов)
  — так в exe; `m_fDynamicLighting` в него не входит (входит в `GetLightingTotal`).

## Прочие причины «статичности» (п. 3)

- Направленный свет: в ванильном `timecyc.dat` 51 поле из 52, `DirMult` не читается и остаётся 0
  (комментарий в TimeCycle.cpp), значит `directional = 0` весь день — как в
  оригинале. Педы и машины в SA освещены только ambient'ом.
- `Amb_Obj` почти постоянен во времени в ванильных данных (меняется только в полночь и 22:00),
  интерполяция timecycle идёт каждый кадр (`UpdateWorldParameters`). Смену дня/ночи на педе даёт
  `GetLightingFromCol`: среднее `Amb` (до яркости) + `m_fContactSurfaceBrightness` — теперь
  второе слагаемое реальное (ночной ниббл при `B → 1`).
- Свет пересчитывается каждый кадр (`UpdateWorldParameters` → `PedLights`, `SetLights` машины);
  кожа CJ и вершины машины перекрашиваются при каждом скининге / `UpdateVisual`.

## Освещение машин на GPU (2026-11-10)

Цвет вершин машин теперь считает вершинный шейдер `M_GtaCarVertex`
(`tools/ue_car_vertex_material.py`): та же формула `sa::LightPedVertex` (цвет материала
x (ambient + directional x max(N . -at, 0)), насыщение на вершине, интерполяция по
треугольнику через `VertexInterpolator`), свет машины — параметры `LightAmbient`,
`LightDirectional`, `LightAt` её материалов, которые `ASaVehicle::SetLights` ставит, когда
свет меняется (раз в шаг). Раньше хост считал цвета на CPU и перезаливал процедурный меш
каждой машины на каждом кадре: 1,3 мс на машину игрока и 3,6 мс на три машины трафика на
игровом потоке плюс загрузка буферов; кадр с трафиком был 16,6 мс (p50), стал 1,9 мс.
`M_GtaPedVertex` с CPU-цветами остаётся запасным для контента без `M_GtaCarVertex`.

## Направленный свет на PC равен нулю (2026-11-13)

`CTimeCycle::Initialise` (0x5BBAC0) читает 52-е поле `dirMult`, которого в PC-файле
`timecyc.dat` нет; переменная на стеке не инициализирована (`[esp + 0xCC]`, на 0x24 ниже адреса
возврата). В `CGame::InitialiseCoreDataAfterRW` (0x5BFA90) перед этим вызовом выполняется
`CPedStats::LoadPedStats`, который хвостовым переходом уходит в
`LoadDefaultDecisionMaker` (0x5BF400): его локальный массив из 41 `CDecision` (по 0x3C байт,
с `[esp + 0xC]`) накрывает этот адрес полем `m_anTaskTypes[5]` последнего решения. Идентификатор
задачи как float — денормализованное число, `(uint8)dirMult` = 0, значит `m_nDirectionalMult` = 0
и `m_fIllumination` = 0 при любом времени и погоде. То есть в PC-версии у педов, машин и объектов
направленного света нет вовсе — только ambient; порт с нулём совпадает с exe. «Плоский» вид машин
относительно оригинала даёт не это, а неперенесённый `CCustomCarEnvMapPipeline` (отражения и
блики).
