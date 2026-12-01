# Менеджер анимаций: CAnimManager в ядре (ветка agent/anim-manager)

Ветка `agent/anim-manager` (от main `917da67`). Связывает сверенные с exe
`AnimBlendClump`/`AnimBlendHierarchy` (заметка `anim-blend.ru.md`) и
`PlayerControl` (заметка `player-control.ru.md`). Источник истины — gta_sa.exe
1.0 US (sha256 `237dcd1b…e059`); gta-reversed `afbc26d7` — только карта имён и
структур.

## Что перенесено

| Часть | Функции exe | Файл |
| --- | --- | --- |
| Стоковая таблица определений (118 записей по 0x30) и массивы дескрипторов | `ms_aAnimAssocDefinitions` 0x8AA5A8, `aStdAnimDescs` 0x8A7788 и др. | `AnimManagerTables.cpp` (читает из exe игрока при запуске, ADR 0134) |
| Чтение `data/animgrp.dat` | `ReadAnimAssociationDefinitions` 0x5BC910, `AddAnimAssocDefinition` 0x4D3BA0, `AddAnimToAssocDefinition` 0x4D3C80, `CFileMgr::ReadLine` 0x5389B0 (fgets 0x200), `CFileLoader::LoadLine` 0x536F80 | `AnimManager.cpp` |
| Блоки и группы | `Initialise` 0x5BF6B0, `RegisterAnimBlock` 0x4D3E50, `GetAnimationBlock` 0x4D3940, `GetAnimation(name, block)` 0x4D42F0, `CreateAnimAssocGroups` 0x4D3CC0, `CAnimBlendAssocGroup::CreateAssociations` 0x4CE6E0, `GetAnimation(id)` 0x4CE090, `GetAnimAssociation` 0x4D3A60 | `AnimManager.cpp` |
| Группа педа по имени | `CFileLoader::LoadPedObject` 0x5B7507 | `AnimManager::FindPedAnimGroup` |
| Операции над клампом | `CopyAnimation` 0x4CE130 + копирующий ctor 0x4CF080/0x4CEEC0, `AddAnimation` 0x4D3AA0, `AddAnimationAndSync` 0x4D3B30, `BlendAnimation` 0x4D4610, `RpAnimBlendClumpGetAssociation` 0x4D68B0, `delete` 0x4CEFA0→0x4CECF0 | `AnimManagerClump.cpp` |
| Сдвиг педа в мир | `CPed::CalculateNewVelocity` 0x5E4F3D..0x5E4F91 и 0x5E51A5..0x5E526E | `PedAnimShiftToWorld` в `AnimManagerClump.cpp` |
| Адаптер `sa::PlayerMoveAnims` | — | `AnimManagerMoveAnims.h/.cpp` |

### Определения и id групп

- Таблица начинается с 118 стоковых записей (exe: `ms_numAnimAssocDefinitions = 0x76`
  в 0x5BF6C1). Индекс записи = id группы: 0 `default`, 1 `door`, … 54 `player`,
  55 `fat`, 56 `muscular`, 76 (0x4C) `fat_tired`, … 117 `nvadaplaneanims`.
  Таблица в ядре переписана из данных exe; со всеми массивами gta-reversed, у
  которых есть адрес, она совпадает, кроме дескрипторов байков (ниже). Оракул
  сверяет все 139 записей с exe.
- `animgrp.dat` дописывает группы после 118 в порядке файла (у пользователя:
  `man` 118, `shuffle` 119, `oldman` 120, `gang1` 121, `gang2` 122, … `skate` 138;
  всего 139). Модель — 7 (MODEL_MALE01), дескрипторы — `aStdAnimDescs`.
- Разбор как в exe: `fgets` по 0x200 байт; управляющие символы и запятые →
  пробелы; ведущие пробелы пропускаются; пустые строки и `#` пропускаются;
  заголовок `"%s %s %s %d"` (имя, блок, тип — не используется, число), затем
  слова `"%s"` до точного `end`. Имя клипа ставится в первый пустой слот.
  Ядро отказывает (`ReadAnimAssociationDefinitions` → false) там, где exe
  переполнил бы буфер: больше имён, чем число; имя клипа ≥ 24 символов; имя
  группы/блока ≥ 16; число > 191 (длина `aStdAnimDescs`); больше 0x91
  определений (0x4D3C5D). Заголовок без 4 полей — тоже ошибка (exe результат
  `sscanf` не проверяет).
- `CreateAnimAssocGroups`: для каждого определения, чей блок загружен
  (`_strcmpi` по имени блока) и группа ещё не создана: `idOffset =
  descriptors[0].animId`, ассоциация k получает `animId = idOffset + k` (пустое
  имя → −1 и без клипа), `groupId` = индекс; затем для j < числа имён
  `associations[descriptors[j].animId − idOffset].flags |= descriptors[j].flags`
  (младшие 16 бит). Для групп из animgrp.dat флаги берутся **по позиции**:
  WALK/RUN/SPRINT `0x162` (LOOPED|SYNCHRONISED|EXTRACT_VELOCITY|WALK), IDLE `0x2`,
  ROADCROSS `0x1C` (BLEND_AUTO_REMOVE|FINISH_AUTO_REMOVE|PARTIAL), WALK_START
  `0x40`. Клип ищется по `CKeyGen::GetUppercaseKey(имя)` среди клипов блока
  (первое совпадение).
- `CopyAnimation`: blend 1, delta 0, time 0, speed 1, step 0, без колбэка;
  флаги группы `| 0x4000` (ANIMATION_REFERENCE_BLOCK, ставит копирующий ctor),
  `animId`, `groupId`.

### Операции над клампом

- `AddAnimation`: копия; если она SYNCHRONISED и на клампе уже есть
  синхронизированная (первая в списке) — `SyncAnimation` + PLAYING, иначе
  `Start(0)`; новая — первой в списке.
- `BlendAnimation(group, id, delta)`: проход по списку: последняя
  синхронизированная запоминается (если сам клип синхронизирован); ассоциация с
  тем же `(animId, groupId)` — «уже играет»; остальные с тем же PARTIAL и тем же
  FACIAL (0x8000) гасятся: при `blend ≤ 0` (или NaN) delta = −1, иначе
  `d = −(delta·blend)`, и если `d < blendDelta` или клип не частичный —
  `blendDelta = min(−0.05, d)`; всем им ставится BLEND_AUTO_REMOVE. Уже
  играющая получает `blendDelta = (1 − blend)·delta` и перезапускается
  `Start(0)` только при `currentTime == totalTime` ровно. Иначе
  `AddAnimationAndSync(последняя синхронизированная)`, и если кого-то гасили или
  клип частичный — `blend 0, delta = delta`, иначе `blend 1`.
- `RpAnimBlendClumpGetAssociation(id)`: первая в списке с этим `animId` (группа
  не сравнивается).
- `DeleteAnimAssociation`: деструктор exe **не вызывает** колбэк удаления.
  Колбэк типа DELETE вызывает только `UpdateBlend` при авто-удалении (это уже
  есть в `AnimBlendClump::Update`). Комментарий в `PlayerControl.h` у
  `DeleteAssociation` («including its delete callback») и фраза в
  `player-control.ru.md` про вызов RestoreHeadingRate при удалении с колбэком
  этому не соответствуют; для PlayerControl разницы нет: SetRealMoveAnim после
  явного удаления RUN_STOP сам вызывает RestoreHeadingRate (0x60AF45). Файлы
  PlayerControl не менял.

## Расхождения с gta-reversed (следую exe)

- 0x4D470A: частичный клип получает новую задержку только при `d < blendDelta`
  (`fcom; test ah, 5; jnp`); gta-reversed пишет `<=`. Отличие видно, когда
  `d == blendDelta > −0.05` (фиксированный сценарий оракула).
- 0x4D3BA0: `AddAnimAssocDefinition` пропускает занятые слоты и ограничен 0x91;
  gta-reversed просто увеличивает счётчик.
- 0x8A7F70: bmx/mtb/choppa (15 клипов) читают 15 дескрипторов байков; в
  gta-reversed массив из 12 (ещё 3 записи: id 206–208 в exe).
- 0x5B7507: `LoadPedObject` ищет группу педа `strcmp` (с учётом регистра), не
  найдя — число определений; gta-reversed — без учёта регистра и
  `NOTSA_UNREACHABLE`.

## Отличия порта от exe (явные)

- Узлы копии привязываются к кадрам клампа, на который она добавляется
  (`AnimBlendAssociation(boneIds, hierarchy)`), а не копируются из статической
  ассоциации, привязанной к экземпляру MODEL_MALE01. Для стоковых педов кадры
  одинаковые (32 кости `PedBones()`); оракул привязывает статические к своему
  скинированному клампу — совпадает.
- Где exe упал бы (id вне группы, клип не найден в блоке, `hierarchy == nullptr`),
  ядро возвращает `nullptr`; `CreateAnimAssocGroups(&problems)` перечисляет
  ненайденные клипы и дескрипторы вне группы. Адаптер возвращает `nullptr`
  дальше — SetRealMoveAnim его разыменует, поэтому блок `ped` должен содержать
  все клипы групп педа (в контенте пользователя отсутствующих нет, проверено).
- Счётчики ссылок блоков (`AddAnimBlockRef`/`RemoveAnimBlockRef`), кэш
  распаковки `UncompressAnimation` и стриминг/выгрузка блоков не перенесены:
  иерархии ядра всегда распакованы. `LoadAnimBlock` повторно загруженный блок
  не перезаписывает (−1).
- Изменение существующего файла: в `AnimBlendAssociation` (AnimBlendClump.h)
  добавлено поле `groupId` (`m_AnimGroupId`, +0xE). Без него нельзя: BlendAnimation
  0x4D46B6 сравнивает пару (animId, groupId), а связи «ассоциация → группа»
  больше нигде нет. Поле только хранится; тесты AnimBlend и PlayerControl
  зелёные (в т. ч. оба сравнения с exe).

## AnimAssociationState: как держится согласованность

`AnimAssociationState` в PlayerControl — отдельная структура (копия шести полей
ассоциации + `totalTime` иерархии), а не вид на `AnimBlendAssociation`. Сделать её
видом без копий можно было бы только сменой раскладки `AnimBlendAssociation`
(наследование от `AnimAssociationState`) и зависимостью AnimBlend от
PlayerControl — это правка чужих модулей без необходимости. Поэтому
`sa::AnimManagerMoveAnims` синхронизирует явно:

1. Конструктор создаёт по одному виду на каждую ассоциацию клампа (адреса в
   `std::list` стабильны) и заполняет их.
2. Каждый вызов `AddAnimation`/`BlendAnimation`/`SetCurrentTime`/
   `DeleteAssociation` сначала записывает все виды обратно в ассоциации
   (`Commit`), выполняет операцию exe над клампом и перечитывает **все** виды
   (BlendAnimation меняет чужие delta/флаги); новые ассоциации получают новые виды,
   удалённая — теряет свой. `GetAssociation` только ищет вид.
3. `Commit()` (и деструктор) записывает виды обратно после `ProcessFrame`.

Записываются blendAmount, blendDelta, currentTime, speed, timeStep, flags;
`totalTime` только читается. Адаптер живёт от `clump.Update` до конца
`ProcessFrame`; внутри его жизни кламп не обновляется, поэтому ассоциации
пропадают только через `DeleteAssociation`.

`SetRestoreHeadingRateOnDelete` ставит колбэк удаления (`SetDeleteCallback`,
0x4CEBC0), который вызывает `PlayerControl::RestoreHeadingRate(stats)` (0x5DFD70).
Он сработает в `AnimBlendClump::Update`, когда BLEND_AUTO_REMOVE удалит
RUN_STOP; поэтому `PlayerControl` должен жить дольше ассоциаций клампа.

## Сдвиг педа (root motion)

`PedAnimShiftToWorld(localX, localY, right, forward, groundNormal)`:
`localX/Y` — `clump.movement.x/y` после `Update` (это `m_vecAnimMovingShiftLocal`,
x вправо, y вперёд); `right`, `forward` — строки матрицы педа (`right` +0x00,
`up`=вперёд +0x10); `groundNormal` — CPed+0x578. Формула exe:
`cosF = sqrt(max(0, 1 − (n·forward)²))`, `cosR = sqrt(max(0, 1 − (n·right)²))`,
`shift = (cosF·y)·forward.xy + (cosR·x)·right.xy` (скалярные произведения в
порядке `z, y, x`, к нулевому `m_vecAnimMovingShift` прибавляется).
Деление на `CTimer::ms_fTimeStep` (0x5E526E..0x5E52D3) делает ветка
`agent/ped-physics`: результат функции — ровно её вход
`PedPhysicsFrameInput.rootShiftX/rootShiftY`. Имя `PedAnimShiftToWorld` с её
символами не пересекается. Для плоского педа с heading `h`:
`right = (cos h, sin h, 0)`, `forward = (−sin h, cos h, 0)`, нормаль `(0, 0, 1)`.

## Интерфейс для хоста

```cpp
#include "AnimManagerMoveAnims.h"

// Один раз.
sa::AnimManager anims;                                   // 118 стоковых определений, блок "ped" зарегистрирован
anims.ReadAnimAssociationDefinitions(animgrpText, &error); // content/data/animgrp.dat
for (каждый блок, который нужен: "ped" первым, потом anims/<block>.glb) {
    std::vector<sa::AnimBlendHierarchy> clips;           // все анимации glb, BuildAnimBlendHierarchy
    anims.LoadAnimBlock(blockName, std::move(clips));    // имя блока = имя файла (сравнение без регистра)
}
std::vector<std::string> problems;
anims.CreateAnimAssocGroups(&problems);                  // после каждой загрузки блока

// Группа анимаций педа (CPed::m_nAnimGroup → PlayerControlInputs::animGroup):
//  - игрок: CPedClothesDesc::GetDefaultPlayerMotionGroup — 54 "player" (55 fat, 56 muscular);
//    это PlayerControlInputs::defaultPlayerMotionGroup (по умолчанию 0x36), его же ставить в animGroup;
//  - NPC (fam1.glb): узел-корень extras.gtasa.animGroup ("gang2") →
//    anims.FindPedAnimGroup("gang2") == 122; не найдено → Definitions().size().

// На педа: кламп как в anim-blend.ru.md (InitSkinned), PlayerControl, PadInput.
// Кадр:
ped.Update(timeStep * 0.02f, onScreen);                  // blend, время, авто-удаление (+колбэки)
{
    sa::AnimManagerMoveAnims moveAnims(anims, ped, player, stats.headingChangeRate);
    player.ProcessFrame(pad, inputs, moveAnims);
}                                                        // виды записаны обратно
const sa::PedAnimShift shift = sa::PedAnimShiftToWorld(ped.movement.x, ped.movement.y,
    right, forward, groundNormal);                       // → PedPhysicsFrameInput.rootShiftX/Y
```

Прочие задачи (не игрок) зовут `anims.AddAnimation / BlendAnimation(ped, group, id[, delta])`
напрямую; ассоциации живут в `ped.associations`, иерархии — в `anims` (живут
дольше клампов).

## Проверка

- `anim_manager_behavior` (без exe и данных): стоковая таблица (118 записей,
  default/player/fat_tired/door, bmx — 15 дескрипторов), разбор придуманного
  animgrp.dat (CRLF, запятые, табуляция, пустые имена, ошибки переполнения,
  предел 0x91), группы на синтетических клипах (флаги по позиции, TURN_L 137,
  незагруженный блок), Add/Blend (синхронизация, затухание `blend·delta`,
  минимум 0.05, перезапуск законченного, частичные), адаптер с настоящим
  `PlayerControl::ProcessFrame` 60 кадров (walk/run из группы педа, idle,
  согласованность видов), колбэк RUN_STOP → RestoreHeadingRate при авто-удалении,
  `PedAnimShiftToWorld` на плоскости/повороте/склоне/клэмпе.
- `anim_manager_executable_comparison` (`-DSA_ANIM_MANAGER_EXE=<gta_sa.exe>
  -DSA_ANIM_MANAGER_DATA=<content>`, + `SA_GTA_REVERSED_ROOT` для ревизии и хешей):
  `tools/prepare_anim_manager_oracle.py` в Unicorn 2.1.4 (x87 PC=24, нулевая
  страница, Hoodlum-стабы исполняются) выполняет код exe: `ReadAnimAssociationDefinitions`
  на animgrp.dat пользователя, `CreateAnimAssocGroups` (с `CreateAssociations`,
  `GetAnimationBlock`, `GetAnimation`, `CKeyGen`, статическими ctor/Init) над
  65 блоками, которые называют определения (все клипы по именам; 19 клипов
  построены полностью, остальные — пустые иерархии с ключом имени), затем
  63 сценария (3 фиксированных: равенство `d == blendDelta`, время за концом
  клипа, FACIAL; 60 случайных по 120 операций): 2185 BlendAnimation, 833
  AddAnimation, 353 GetAssociation, 360 delete, 847 прямых записей полей,
  2609 обновлений `RpAnimBlendClumpUpdateAnimations`; после каждой операции —
  возвращённая ассоциация, весь список (порядок, id, группа, флаги, blend,
  delta, время, скорость, шаг), после обновлений — 32 позы и сдвиг; плюс 600
  случаев сдвига педа. Итог: **139 определений, 1 012 186 проверок,
  0 расхождений, все повороты бит-в-бит**.
  Заглушки (сервисы, не геймплей): CFileMgr и разбор текста (`LoadLine`,
  `sscanf`) из `surfaces_handling_oracle`, `_strcmpi` («C»), аллокаторы,
  `operator new/delete`, `GetFirstAtomic`/`RpSkinGeometryGetSkin`,
  `RpAnimBlendClumpInit`, `RpClumpForAllAtomics`, `RpClumpDestroy`,
  `CreateInstance` модели 7 (возвращает кламп оракула).
- Мутации (MSVC 19.44 `/fp:precise`): из 14 ловятся 12 (`<`→`<=`, без `!partial`,
  первая синхронизированная вместо последней, без 0x4000, `==`→`>=` при
  перезапуске, без минимума −0.05, без `|| partial`, без FACIAL, косинус вправо,
  без `+0`, без флагов дескрипторов, groupId). 2 эквивалентны: проверка
  SYNCHRONISED в AddAnimationAndSync (BlendAnimation передаёт syncWith только для
  синхронизированного клипа) и `0 > a` против `0 >= a` в клэмпе.
- CTest: 31/31 с оракулами AnimBlend, PlayerControl и AnimManager; 24/24 в
  чистой конфигурации без опций.

## Не проверено

- `CreateAnimAssocGroups` с настоящим экземпляром MODEL_MALE01 (оракул подставляет
  свой скинированный кламп с теми же 32 костями).
- Порядок загрузки блоков стримингом и повторный `CreateAnimAssocGroups` после
  `CStreaming` (в exe вызывается после загрузки IFP — по gta-reversed, не сверено).
- Связка `SetRealMoveAnim` + настоящий CAnimManager против exe целиком: оракул
  PlayerControl по-прежнему моделирует менеджер в Python; здесь сверены сами
  операции менеджера и поведение адаптера в тесте ядра.
- Откуда в exe берётся `m_nAnimGroup` игрока (`CPlayerPed` и
  `GetDefaultPlayerMotionGroup`) — по gta-reversed, не сверено.
- `LoadLine`/`sscanf` в оракуле — Python-сервисы (как в других оракулах), не код exe.
- Сборка в UE, рантайм, Linux, производительность.
