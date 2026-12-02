# Объекты, созданные скриптом (CREATE_OBJECT)

Баг 326: в примерочной CJ толкал невидимую дверь. Гардероб дома (вход CHANGER, зона 3) ведёт в
общую примерочную (зона 14, gen_int5), где main.scm запускает потоковый скрипт `wardrobe.scm`
(«warrobe», 63). Он делает `CREATE_OBJECT_NO_OFFSET` модели −370 = `CJ_BINCO_DOOR` (2877, props2.ide,
строка `anim`) в (257.40, −39.117, 1002.21), ставит CJ (258.15, −39.96), играет ему `CLO_IN`
(CLOTHES), а двери — `PLAY_OBJECT_ANIM CLO_POSE_OUT_O` / `CLO_POSE_IN_O`. Хост не создавал
объекты скриптов (`Brains: not implemented by the host: Objects::Create`), поэтому двери не было.
Фильтр зон тут ни при чём: в exe такой объект виден в любой зоне (см. ниже). То же в магазинах
одежды (`clothes.scm`: −370…−374 по магазину) и в тату-салоне (`tattoo.scm`, кресло).

## Адреса gta_sa.exe 1.0 US

| Что | Адрес |
|---|---|
| CREATE_OBJECT (0x0107), case | 0x46976F |
| CREATE_OBJECT_NO_OFFSET (0x029B), case | 0x47F4F1 |
| CObject::Init: `m_nAreaCode` = 13 | 0x59FAA0 |
| CRenderer::SetupEntityVisibility: зона = текущая или 13 | 0x554476 |
| Объект из dummy берёт зону dummy | 0x5A1E83 |
| CWorld::FindGroundZForCoord (z ≤ −100) | 0x569660 |
| CEntity::GetDistanceFromCentreOfMassToBaseOfModel (−min.z коллизии) | 0x536BE0 |
| SET_OBJECT_HEADING, case; множитель 0.017453292 | 0x47CCEE; 0x8595EC |
| CPlaceable::SetHeading → CMatrix::SetRotateZOnly | 0x43E0C0 → 0x59B020 |
| PLAY_OBJECT_ANIM, case; флаги | 0x46E9FC; 0x46EA65..0x46EA81 |
| RpAnimBlendClumpIsInitialized / Init | 0x4D6760 / 0x4D6720 |
| CAnimManager::BlendAnimation | 0x4D4410 |
| IS_OBJECT_PLAYING_ANIM / GET_OBJECT_ANIM_CURRENT_TIME | 0x470B91 / 0x470C0C |
| CEntity::UpdateAnim (из CWorld::Process): шаг × 0.02 | 0x535F00 |

## Что перенесено

- Ядро (`Source/SaGameCore/Public/ScriptObjects.h`): зона 13 и проверка видимости по зоне;
  тип объекта (2 миссия / 6 внешний скрипт или мозг); z при создании (земля при z ≤ −100, затем
  +(−min.z) только у CREATE_OBJECT); курс SET_OBJECT_HEADING в радианах; флаги PLAY_OBJECT_ANIM
  (2 при loop, | 8 без playOnce); клип на клампе объекта (инициализация при первом клипе, без
  выделения скорости корня: у CObject `m_PedPosition` пуст); IS_OBJECT_PLAYING_ANIM,
  GET_OBJECT_ANIM_CURRENT_TIME; обновление клипов шагом × 0.02.
- Хост (`SaBootstrapScriptObjects.cpp`): glb модели из таблицы моделей IDE (как у пикапов), кадры
  клампа ниже кадра клампа (как обходит `RwFrameForAllChildren`), отрисовка процедурным мешем в
  матрице объекта с повершинным светом объектов (как у пикапов: `SetLightColoursForPedsCarsAndObjects`
  + prelight), только когда `EntityAreaVisible`. DELETE_OBJECT, SET_OBJECT_COORDINATES,
  SET_OBJECT_HEADING, SET_OBJECT_AREA_VISIBLE, SET_OBJECT_VISIBLE, GET_OBJECT_MODEL,
  координаты/курс/смещение — для этих объектов. Шаг клипов — после скриптов, до пикапов.
- Хэндлы: слоты 350 и выше (`(slot << 8) | 1`), после 350 слотов пула объектов карты
  (ADR 0173).

## Что не перенесено (пишется в лог один раз)

- Коллизия объектов скрипта (`CWorld::Add` кладёт объект в секторы): объект только рисуется.
- `ClearSpaceForMissionEntity` (0x486B00), `SetupBigBuilding`.
- MARK_OBJECT_AS_NO_LONGER_NEEDED: объект остаётся до DELETE_OBJECT или конца игры.
- Проверка «на экране» в `CEntity::UpdateAnim` (`IsVisible`): кадры обновляются как на экране.
- Полупрозрачные части объекта рисуются непрозрачными.
- ATTACH_CHAR_TO_OBJECT (мастер на кресле тату-салона) и остальные команды объектов, которых нет
  в списке выше (ROTATE_OBJECT, SLIDE_OBJECT и т.п.): по-прежнему по умолчанию ядра.
- Тип объекта (2/6) вычисляется ядром, но хосту пока не нужен.

## Отличия от exe

- Свет объекта — повершинный свет педов/объектов с prelight, как у пикапов (ADR 0173); в exe
  объект рисуется конвейером зданий/объектов RW. Множитель контакта поверхности — 1 (как у
  только что созданного объекта).
- Пул: в exe объекты скрипта и карты делят один CObjectPool; у порта — отдельный диапазон слотов.

## Проверки

- `script_anim_behavior` (без exe): зона 13, тип, z (NO_OFFSET, смещение, −100, −99.9, −1000),
  курс (90, −90, 450, 360), дверь-кламп с двухключевым клипом: инициализация, поиск по имени без
  учёта регистра, время 1.0 после 1.2 с, корень берёт перенос клипа.
- `script_anim_executable_comparison` (Unicorn, `SA_SCRIPT_ANIM_EXE`): 16 строк `O` — блок флагов
  PLAY_OBJECT_ANIM (0x46EA65..0x46EA84) против `PlayObjectAnimFlags`, бит в бит. Намеренные поломки:
  4 из 4 пойманы (флаги — оракулом и поведением; смещение z, граница 360 курса, выделение скорости
  — поведенческими проверками).
- Сценарий `shop-binco-changing-room-door` (logic): Binco (CSCHP), ожидает создание
  `CJ_BINCO_DOOR` и `CLO_POSE_OUT_O` на ней. Не запускался в этой сессии.
- Не проверено: вид двери в кадре (свет, положение кадра DOOR), гардероб дома (CHANGER) в игре.
