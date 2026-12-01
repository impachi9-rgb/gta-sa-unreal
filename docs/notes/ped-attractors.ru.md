# Педы у аттракторов (баг 290)

Источник истины — gta_sa.exe 1.0 US. Баг 290: педы появляются кучками и только с одной стороны
дороги (CJ 2079.8, 1447.7, Лас-Вентурас). Выбор точки на узлах путей уже совпадал с exe
(e008907a, `docs/notes/population-spawn.ru.md`); не хватало педов у аттракторов: после каждого
удачного `AddToPopulation` exe ставит ещё одного педа у 2dfx-аттрактора здания или объекта в тех же
кольцах (скамьи, банкоматы, остановки, бары), по обе стороны улицы.

Ядро: `PedAttractors.h/.cpp` (функции exe), `PedAttractorsWorld.h/.cpp` (обход секторов и замер
разброса), вызов — `Population::Update` / `Population::GeneratePedsAtAttractors`. Хост:
`SaBootstrapPedAttractors.cpp`, подключение в `SaBootstrapGameModeStreaming.cpp`.

## Адреса

- `CPopulation::Update` 0x616650: после `AddToPopulation`, вернувшего true (0x6167A3),
  `GeneratePedsAtAttractors(FindPlayerCentreOfWorld, те же четыре расстояния, decisionMaker =
  currArea ? 7 : -1, 1 пед)`. `GeneratePedsAtStartOfGame` 0x615C90 после 100 `AddToPopulation` —
  то же на 10..50.5·m с decisionMaker -1.
- `GeneratePedsAtAttractors` 0x615970: `CWorld::FindObjectsInRange(центр, maxDist (на экране),
  3D, 512, здания, объекты)`; до 12 проходов по списку; у каждой сущности: есть RwObject,
  `m_nAreaCode == CGame::currArea`, `GetRandom2dEffect(3, true)`; типы 0/1/2/8 (банкомат, сиденье,
  остановка, парк) только при 8 < час < 20; флаг 1 (+0x37) — только у CObject с флагом +0x143
  бит 1; позиция эффекта через матрицу сущности (0x59C890); расстояние
  `sqrt((dz² + dy²) + dx²)` от центра; видна ли сфера 2 м (0x420D40) — кольцо на экране или вне
  экрана, обе границы строгие; в полицейском участке (0xC0FCB6) 70 % коп, если
  `PedMICanBeCreatedAtThisAttractor`, иначе `ChooseCivilianOccupation(…, at attractor, скрипт)`;
  модель > 0 и не 7; `AddPedAtAttractor`. Удача сбрасывает счётчик проходов; при decisionMaker -1
  первый же пед завершает вызов. Коп оставляет decisionMaker = 1 до конца вызова (EBX).
- `CEntity::GetRandom2dEffect` 0x533410: эффекты типа 3 с `HasEmptySlot` (до 32), выбор
  `(rand() & 0xFFFF) · 1/32768 · count` с отбрасыванием дробной части; без кандидатов rand() не тратится.
- `CPopulation::AddPedAtAttractor` 0x614210: ближайший пед пула (все педы, в т. ч. игрок) в 2D;
  отказ при квадрате расстояния ≤ 0x86D26C. **Константа — 0x3DFAE147 (0.35f·0.35f), на ulp ниже
  0.1225f**; оракул это поймал. Затем `HasQueueTailArrivedAtSlot`, `AddPed(тип модели, модель,
  позиция эффекта)`, `SetCharCreatedBy(1)`, решатель (2 вместо -1), задача блуждания,
  `PlacePedAtEffect(…, 0.02)`, `bUseAttractorInstantly`, `CEventAttractor` → педа регистрирует
  аттрактор сразу.
- `CPedAttractorPedPlacer::PlacePedAtEffect` 0x5EA390: позиция эффекта + 0.02·forwardDir (через
  матрицу), `CPedPlacement::FindZCoorForPed` 0x616920, курс —
  `LimitRadianAngle(GetRadianAngleBetweenPoints(use.x, use.y, 0, 0))`.
- `PedMICanBeCreatedAtThisAttractor` 0x6110E0: COPSIT/COPLOOK/BROWSE только копам, копам больше
  никуда; DANCER, BARGUY/PEDROUL/PEDCARD/PEDSLOT, STRIPW — списки моделей; STRIPM — не женщины.
  Вызывается из `ChooseCivilianOccupation` 0x612F90 (раньше порт брал готовый флаг хоста).
- `CPedAttractorManager`: `HasEmptySlot` 0x5EBB00, `HasQueueTailArrivedAtSlot` 0x5EBBA0,
  `RegisterPedWithAttractor` 0x5EFCA0. Вместимость из конструкторов подклассов
  (0x5EE470…0x5EEBD0): банкомат, остановка, пицца и навес — 5, остальные — 1. **gta-reversed
  пишет для пиццы 1; exe — 5.**
- Поля 2dfx (чтение `Rwt2dEffectPluginDataChunkReadCallBack` 0x6F9FD0, тип 3): тип (+0x34),
  вероятность (+0x35), +0x36, флаги (+0x37), имя скрипта (+0x38, 8 байт). Конвертер пишет их в
  glb как `extras.gtasa.effect` (`attractor`, `queueDir`/`useDir`/`forwardDir` в осях GTA,
  `probability`, `unknown1` = +0x36, `flags` = +0x37, `script`).
- `CWorld::FindObjectsInRange` 0x564A20: секторы `floor((c ∓ r)·0.02 + 60)`, y снаружи, x
  внутри, индексы зажаты в 0..119; в каждом секторе список зданий, затем объектов (повторяющийся
  сектор 16×16); `FUN_00563500`: каждая сущность раз за вызов (scan code), позиция матрицы,
  `(dy² + dz²) + dx² < r²`.

## Что перенесено

Всё перечисленное выше в ядре; хост даёт список сущностей, видимость, землю и педов пула.
Аттракторы моделей читаются из glb на рабочем потоке при старте (`Ped attractors: N 2dfx
attractors in M of K models, read in T s.`); пока индекс не готов, `GeneratePedsAtAttractors`
не находит эффектов (как сущности без 2dfx).

## Не перенесено / отличия

- `CTaskComplexUseAttractor` и всё использование: сидение, очередь, скрипты аттракторов
  (`CScriptedBrainTaskStore`). Пед появляется на месте эффекта с курсом эффекта и уходит своей
  задачей блуждания. В журнал один раз: `CTaskComplexUseAttractor (a ped made at an attractor
  stands there and walks on) is not ported`.
- Учёт мест (`PedAttractorRegistry`): пед занимает место аттрактора, пока он жив (в exe — пока
  длится задача использования); «хвост очереди дошёл» всегда истина (задач нет). ADR 0128.
- CObject: exe ищет объекты в повторяющихся секторах, а объектами пустышки становятся в
  `ManageDummy` ближе 80 м; порт берёт пустышки сектора (в радиусах населения это те же объекты), но
  в порядке списка пустышек, а не в порядке превращения в объект. Порядок влияет на то, какой
  аттрактор получит педа первым. ADR 0128.
- Флаг объекта +0x143 бит 1 (`ENABLE_DISABLED_ATTRACTORS_ON_OBJECT`) порт не ставит: аттракторы с
  флагом 1 не используются.
- `bInPoliceStation` и модель копа по умолчанию (`GetDefaultCopModel` 0x407C00) хост не задаёт:
  интерьеры участков не перенесены.
- 2dfx из секции `2dfx` IDE и `CScripted2dEffects` не читаются (только из моделей).
- Решатель (`SetPedDecisionMakerType`) ядро вычисляет, хост не применяет.

## Опции

- `-SaNoPedAttractors` — без аттракторов (поведение порта до бага 290).
- `-SaPopulationSpread[=x,y]` — раз в секунду игрового времени меряет педов населения в радиусе
  60 м от игрока (`sa::MeasurePopulationSpread`): сколько их, слева/справа от оси (по умолчанию
  север), сколько клеток 5×5 м занято, у аттракторов, среднее расстояние до ближайшего педа; в
  конце — средние (`Population spread: …`) и `Ped attractors: N peds made at attractors`.
- Сценарии `peds-attractors-290` и `peds-attractors-290-off` (то же место, полдень, 90 с).

## Проверки

- Оракул `ped_attractors` (`tools/prepare_ped_attractors_oracle.py` →
  `tests/ped_attractors_comparison.cpp`, тест `ped_attractors_executable_comparison`, нужен
  `SA_POPULATION_EXE`): 4000 случаев `GeneratePedsAtAttractors` (с `GetRandom2dEffect`, rand(),
  матрицей и `PedMICanBeCreatedAtThisAttractor` из exe; 918 педов), 4000 случаев
  `AddPedAtAttractor` с `PlacePedAtEffect` (2038 поставлено, включая педов ровно на границе
  0x3DFAE147 и 0x3DFAE148), 1152 случая `PedMICanBeCreatedAtThisAttractor`. Сравниваются все
  вызовы с аргументами (биты float), результат и состояние rand(). 0 расхождений.
  `__stricmp` CRT (0x8229B6) в оракуле отвечает как в локали «C» (exe зовёт через него Windows).
- Мутации (`tools/ped_attractors_mutations.json`, `tools/mutation_check.py`): поймано 19 из 21;
  не пойманы порядок слагаемых в расстоянии и масштаб 1/32767 вместо 1/32768 при выборе эффекта —
  на случайных данных они почти не меняют результат.
- `ped_attractors_behavior`: вместимость, регистрация/снятие педов, замер разброса.
- Существующие оракулы `add_to_population`, `population`, `popcycle`, `ped_creation_coors` проходят.

## Замер в точке бага

Сценарии `peds-attractors-290` (с аттракторами) и `peds-attractors-290-off` (`-SaNoPedAttractors`,
как до правки) на пакете ветки (`build\package-branch3`, d090bf37): CJ 2079.8, 1447.7 лицом на
север, 12:00, 90 с, `-SaPopulationSpread=0,1` (ось — север, «слева» — запад, через дорогу от
восточного тротуара). Средние по 90 замерам раз в секунду, педы населения в 60 м:

| | педов | слева (запад) | справа (восток) | клеток 5×5 м | у аттракторов | до ближайшего педа |
|---|---|---|---|---|---|---|
| без аттракторов | 3.96 | 0.00 | 3.96 | 2.44 | 0 | 2.93 м |
| с аттракторами | 4.62 | 0.59 | 4.03 | 3.63 | 1.46 | 6.21 м |

За прогон с аттракторами у аттракторов появилось 6 педов, при этом занято 2 аттрактора (`Ped
attractors: 916 2dfx attractors in 266 of 14081 models, read in 2.4 s.`). Без аттракторов все
педы стоят на одной стороне и в среднем в 2.9 м друг от друга (кучка на одном звене тротуара); с
ними появляется западная сторона и расстояние между педами вырастает вдвое. Каждый вариант
прогнан один раз: разброс между прогонами не измерен. Кадр оригинала в этой точке не снимался;
полное совпадение с exe здесь не ожидается, пока нет задачи использования аттрактора (педы
сразу уходят от скамей).
