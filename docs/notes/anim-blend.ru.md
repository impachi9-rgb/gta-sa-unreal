# Анимации педов: CAnimBlend* в ядре (ветка agent/anim-blend)

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`); gta-reversed
`afbc26d7…` — только карта имён и структур. Ядро работает в осях GTA, как exe;
клипы приходят от хоста как `sa::AnimClip` в осях glTF.

## Что перенесено

| Часть | Функции exe | Файл |
| --- | --- | --- |
| Ключи пакета ANP3 (правила загрузчика Resource System, format 12.2–12.4) | — | `AnimBlendHierarchy.cpp` `BuildPackageSequence`, `CompressedSteps` |
| Распаковка и подготовка клипа | `CAnimBlendHierarchy::Uncompress` 0x4CF5F0, `CAnimBlendSequence::Uncompress` 0x4D0D40, `RemoveQuaternionFlips` 0x4D1190, `CalcTotalTime` 0x4CF2F0 | `AnimBlendHierarchy.cpp` |
| Привязка последовательностей | `CAnimBlendAssociation::Init` 0x4CED50, `RpAnimBlendClumpFindBone` 0x4D6400, `…FindFrameFromHashKey` 0x4D6370, `ConvertBoneTag2BoneName` 0x4D56F0, `CKeyGen::GetUppercaseKey` 0x53CF30 | `AnimBlendAssociation.cpp`, `AnimBlendClump.cpp` |
| Узел | `FindKeyFrame` 0x4D0240, `CalcDeltas` 0x4D0190, `CalcTheta` 0x4D00E0 (+ CRT acos 0x822380), `NextKeyFrame` 0x4D04A0, `Update` 0x4D06C0, `GetCurrentTranslation` 0x4CFC50, `GetEndTranslation` 0x4CFD90 (через заглушку Hoodlum 0x406B1D), `CQuaternion::Slerp` 0x59C300 | `AnimBlendNode.cpp` |
| Ассоциация | ctor 0x4CEFC0, `Start` 0x4CEB70, `SetCurrentTime` 0x4CEA80, `SetBlend` 0x4CEBA0, `SetBlendTo` 0x4CEB80, `SyncAnimation` 0x4CEB40, `UpdateBlend` 0x4D1490, `UpdateTime` 0x4D13D0, `RpAnimBlendClumpAddAssociation` 0x4D6790 | `AnimBlendAssociation.cpp`, `AnimBlendClump.cpp` |
| Обновление клампа | `RpAnimBlendClumpUpdateAnimations` 0x4D34F0 (UpdateTimeStep встроен, 0x4D35B0), `RpAnimBlendNodeUpdateKeyFrames` 0x4D1570, `FrameUpdateCallBackSkinned` 0x4D2B90, `…SkinnedWithVelocityExtraction` 0x4D1680, `…SkinnedWith3dVelocityExtraction` 0x4D1A50, `FrameUpdateCallBackOffscreen` 0x4D2E10, нормализация 0x4D1610 | `AnimBlendClump.cpp` |
| Позиции костей | `RpAnimBlendClumpInitSkinned` 0x4D6510, `SkinGetBonePositionsToTable` 0x735360, `RwMatrixInvert` 0x7F2070 (общий случай 0x7F2160) | `AnimBlendClump.cpp` |

Порядок float-операций повторяет x87-код (PC=24, каждое +−×÷√ округляется до
float). acos моделируется как в CRT 0x822380: `(1+x)`, `(1−x)`, произведение и
корень — во float, `fpatan` и `FSIN` — в double; `FSIN` берёт неокруглённый угол.

Не перенесено: сжатые колбэки (клипы, которые катсцены держат сжатыми:
0x4D2E40, 0x4D1DB0, `SetupKeyFrameCompressed` 0x4D0650), несклинённые клампы
(0x4D30A0, 0x4D2450 и др.), `CAnimManager` (группы, `AddAnimation`,
`BlendAnimation`, флаги из `AnimAssocDefinitions`), применение сдвига к CPed,
IK, CUBICSPLINE (ядро отказывает; загрузчик пересэмплирует его в 60 к/с).

## Расхождения с gta-reversed (следую exe)

- 0x4D1902 и 0x4D1C41: конечное смещение зацикленного узла добавляется, когда
  зациклился **этот** узел (`test dl, dl` / `test al, al`), а не когда уже
  зациклился любой предыдущий (`hasLoopedVelocity |= looped`). В 3D-варианте
  exe добавляет конечное смещение (gta-reversed — текущее `t`). Мутация
  «накопленный флаг» ловится фикстурой.
- 0x4D35F3: шаг синхронизированной ассоциации `total / sumTime * sumBlend * step`;
  `UpdateTimeStep` 0x4D13A0 (`total * mult * step`) обновлением не вызывается.
  Другой порядок даёт другие биты (мутация ловится).
- 0x4D00E0: `theta = acos(min(dot,1))` с точностью выше, `1/sin` от
  неокруглённого угла (gta-reversed: `std::acos` и `sin(float theta)`).
- 0x4D2DD5: `t = (1 − blendT)·BonePos + nextT·blendT` в этом порядке; nextT уже
  взвешен весами ассоциаций, т.е. смещение корня без извлечения скорости
  взвешивается дважды (gta-reversed записывает `lerp`).
- 0x4D2B90: частичные веса без исключения `DONT_ADD_TO_PARTIAL_BLEND`; в 2D/3D
  (0x4D1709, 0x4D1AF0) с исключением. Совпадает с gta-reversed.
- `FindKeyFrame` при зацикливании переходит на ключ 1 (prev 0), `NextKeyFrame` на
  конце незацикленного клипа оставляет prev = прежний cur и не пересчитывает угол.

## Ответ на открытый вопрос P4: в какой системе ключи корня

Короче: **ключи корня — полное локальное преобразование кости 0 относительно
кадра клампа (кадра модели), rest-матрица кадра «Root» в анимации не участвует**.
Это ровно семантика glTF: ключ анимации заменяет локальное TRS узла, родитель —
корень модели, кожа — `global × IBM`.

Цепочка в exe:

1. Колбэк (0x4D1680 и др.) пишет `q`, `t` в `RpHAnimBlendInterpFrame` узла
   (`fd->KeyFrame`, +0x10 в `AnimBlendFrameData`). Для корня
   `t = nextT − извлечённое + BonePos[0]`, а `BonePos[0] = (0,0,0)`
   (0x735360 обнуляет первый элемент, 0x7353BE).
2. `RpHAnimHierarchyUpdateMatrices` 0x7C51D0, флаги педа 0x3000 (без
   LOCALSPACE 0x4000): родительская матрица узла 0 — LTM **родителя**
   `hierarchy->parentFrame` (0x7C570A–0x7C5759: `[hier+0x14]` → `[frame+4]` →
   `RwFrameGetLTM` 0x7F0990). Иерархия висит на кадре своего первого узла
   («Root», boneId 0), так что родитель — кадр клампа (позиция/поворот педа).
   `M_i = M(q_i, t_i) × M_parent` (`RwMatrixMultiply` 0x7F18B0 в 0x7C5A63).
   С флагом 0x1000 локальная матрица ключа записывается в modelling-матрицу
   кадра (0x7C5A7F), т.е. rest кадра «Root» затирается при первом обновлении.
3. Кожа, 0x7C78A0 (ветка 0x7C7AB9): `skin_i = IBM_i × M_i × inv(LTM атома)`
   (обратная LTM — 0x7647B0), а D3D world = LTM атома, поэтому
   `v_world = v × IBM_i × M_i`: кадр атома сокращается.
4. Переносы костей без ключей смещения — `BonePos`, а не rest узла:
   `BonePos_i = IBM_parent · pos(inverse(IBM_i))` (0x735360).

Почему казалось, что система «другая»: у сконвертированных педов **rest-поза
узлов ≠ поза привязки (IBM)**. В `fam1.glb` rest «Root» = поворот на 120° вокруг
(−1,−1,1) (кватернион (−0.5,−0.5,0.5,0.5), тот же в `ped.glb`), IBM(Root) имеет
тот же поворот, а не обратный; IBM(Pelvis) = единица, и меш лежит в пространстве
привязки таза (рост вдоль glTF X, узел меша — ребёнок Pelvis). Стоячий ключ
корня (IDLE_stance, glTF (0.0076, 0.708, 0, 0.706) — четверть оборота вокруг
вертикали) вместе с ключом таза даёт `S·P`, переводящий X меша в +Y glTF —
пед стоит прямо без всякой поправки. Ходьба: перемещение корня в осях клампа
(GTA y вперёд), его забирает извлечение скорости (ниже).

Что должен делать хост вместо `rest × standing⁻¹`:

- Не применять ключи к rest-позе и не «ребейзить» корень. Для каждой кости
  `L_i = T(t_i)·R(q_i)` (оси GTA, из `AnimBlendFrame`), глобальная
  `G_i = G_parent·L_i`, у корня родитель — актор педа. Матрица кожи по exe:
  `S_i = G_i · IBM_i` (IBM из скина ped glb, оси переводить так же, как ключи).
- Если UE-скелет импортирован с позой привязки (reference global `Ref_i = IBM_i⁻¹`
  и вершины меша как в glb), то `U_i = G_i`: локальные позы костей UE = ключи
  ядра, и корень тоже. Иначе (импортёр подменил reference корня) ставить
  `U_i = S_i · Ref_i`, локальную `U_parent⁻¹·U_i`. Проверка: сравнить reference
  pose UE с `IBM⁻¹`; комментарий в хосте «IBM корня единичная» данным `fam1.glb`
  не соответствует — единичная у таза.
- Переносы некорневых костей брать из ядра (`BonePos` из IBM), а не из rest узлов.

## Root motion

- Кадр 0 инициализируется с `HasVelocity` (0x4D6720), `m_PedPosition`
  клампа CPed направляет на `m_vecAnimMovingShiftLocal` (CVector2D, CPed+0x4D8;
  `CPed::SetModelIndex`, gta-reversed Ped.cpp:3682).
- 2D-извлечение (0x4D1680), для ассоциаций с `EXTRACT_VELOCITY` (0x40), без
  `IGNORE_ROOT_TRANSLATION` (0x2000): `shift.y = Σt.y(после) − Σt.y(до)`, x —
  только с `EXTRACT_X_VELOCITY` (0x80); на зацикливании узла добавляется его
  конечное смещение. Значение **присваивается** каждый кадр — это сдвиг за
  обновление в осях педа (x вправо, y вперёд). Остаток (x без флага 0x80, z)
  остаётся на кости корня; поправка z (−0.8…−0.4) умножается на `BonePos.z`,
  у корня он 0, поэтому для педов не действует.
- 3D (0x4D1A50, флаг кадра 0x10): то же для x, y, z, без проверки 0x2000; у
  CPed z при этом пишется за пределы CVector2D (в соседнее поле).
- Вне экрана (0x4D2E10) обновляется только корень (2D), кадр корня получает
  0x20, и на следующем видимом кадре остальные узлы находят ключи по времени
  ассоциации (0x4D1570).
- Дальше (не перенесено, только прочитано): `CPed::CalculateNewVelocity`
  0x5E4C50 (0x5E51F9–0x5E52D3) переводит локальный сдвиг в мир
  `shift = y·forward + x·right` (с косинусными множителями наклона) и делит на
  `CTimer::ms_fTimeStep` в `m_vecAnimMovingShift` (CPed+0x550);
  `CPed::UpdatePosition` 0x5E1B10 строит из него `m_vecMoveSpeed`, позицию
  двигает физика.

## Интерфейс для хоста

```cpp
#include "AnimBlendClump.h"

// Один раз на клип: AnimClip (как сейчас из ped.glb, плюс поля extras ниже).
sa::AnimBlendHierarchy walk;
std::string error;
sa::BuildAnimBlendHierarchy(walkClip, walk, &error);

// Один раз на педа: 32 кости в порядке HAnim (sa::PedBones()), IBM из скина его glb.
std::vector<sa::AnimSkinBone> bones;
for (std::size_t i = 0; i < sa::PedBones().size(); ++i) {
    const auto [boneId, parentBoneId] = sa::PedBones()[i];
    sa::AnimSkinBone b;
    b.boneId = boneId;
    b.parent = /* индекс parentBoneId в PedBones, -1 у корня */;
    b.inverseBind = sa::RwMatrixFromGltf(ibmOfJointWithBoneId(boneId), inverseBindWords0(boneId));
    bones.push_back(b);
}
sa::AnimBlendClump ped;
ped.InitSkinned(bones);

auto& a = ped.AddAssociation(walk, sa::kAnimLooped | sa::kAnimSynchronised | sa::kAnimExtractVelocity,
                             /*startTime*/ 0.f, /*blend*/ 1.f);
a.blendDelta = 0.f; // смешивание: blendAmount/blendDelta, SetBlendTo, speed, флаги

// Каждый кадр (шаг в секундах = CTimer::ms_fTimeStep * 0.02, как CEntity::UpdateAnim):
ped.Update(dtSeconds, onScreen);
for (const sa::AnimBlendFrame& f : ped.frames) {
    // f.boneId; f.rotation, f.translation — локальная поза кости в осях GTA,
    // у корня — относительно кадра педа. В glTF: sa::GtaToGltf(...).
}
// ped.movement.x, .y — сдвиг педа за это обновление в его осях (вправо, вперёд);
// перевести поворотом педа в мир и добавить к позиции (у CPed — через скорость).
```

Ассоциации живут в `ped.associations` (новые первыми, как `m_AnimList`);
`BLEND_AUTO_REMOVE` после затухания удаляет ассоциацию в `Update`. Иерархия
должна жить дольше ассоциаций, которые на неё ссылаются.

Поля `AnimClip`, которые хост должен заполнить из glb для точности (их нет в
текущем `SaGltfAnimations.cpp`): `rotationStart/translationStart`
(`extras.gtasa.start` сэмплера), `rotationStoredTimes/…StoredValues`
(`storedTimes`, `storedValues`), `rotationStep/translationStep` (STEP),
`restRotation` (rest узла для дорожки без поворотов), `AnimClip::compressed`
(`extras.gtasa.compressed` анимации). Без `start` 47 сэмплеров ped.glb
сдвигаются по времени. Каналы без `boneId` привязываются по имени кости
(`BoneTagName`: «Root», «Pelvis», …, как `ConvertBoneTag2BoneName`).

## Проверка

Оракул: `tools/prepare_anim_oracle.py` + `tools/anim_oracle.py` (Unicorn 2.1.4,
capstone 5.0.7, x87 PC=24, нулевая страница). Исполняются инструкции exe;
подменены только сервисы: `CMemoryMgr::Malloc/MallocAlign/Free/FreeAlign`
(bump-аллокатор), `GetFirstAtomic`/`RpSkinGeometryGetSkin` (кламп склинённый),
`RwFrameUpdateObjects` и `operator delete` (пусто), CRT `toupper` («C»), маска
оптимизаций матриц движка RW для `RwMatrixInvert`. Проверяется, что таблица
`CKeyGen` 0x8CD068 — CRC-32.

Данные: `content/anims/ped.glb` (WALK_player, run_player, IDLE_stance,
WALK_civi, sprint_civi, CAR_LjackedLHS со `start`, `storedValues` и
именной привязкой, run_left с корнем в другой полусфере) и два синтетических
клипа: ключи `storedValues` в другой полусфере и повтор времени (нулевой
интервал); клип во float, где таз поворачивается на три четверти оборота и
начинается через 0.1 с (переход цикла последний → первый ключ больше четверти
оборота, дальняя ветка `Slerp`). IBM из `content/peds/fam1.glb`.

Сравнивается побитово: распакованные ключи и длина всех 9 клипов; `RwMatrixInvert`
на 129 матрицах (общий, ортонормированный, единичный случаи); имена костей;
16 сценариев, 2660 обновлений: каждая из 32 поз (q, t), сдвиг педа, флаги корня,
время/blend/delta/флаги/шаг и порядок ассоциаций. Сценарии: одиночные клипы,
переход walk→run с автоудалением, частичные (PARTIAL, DONT_ADD), чередование
вне экрана, 3D-извлечение, конец незацикленного клипа с FINISH_AUTO_REMOVE,
флаги кадров ignore rotation/translation, IGNORE_ROOT, без `m_PedPosition`,
старт за пределами длины, синхронный + свободный цикл, противоположные полусферы,
старт ровно на ключе. Итог: **674 774 проверки, 0 расхождений, все повороты
бит-в-бит**.

Мутации (`/fp:precise`, MSVC 19.44): из 26 фикстура ловит 21; 5 эквивалентны
и результат не меняют: порог и рампа z (`BonePos(root) = 0`); prev в
`NextKeyFrame` на конце клипа (при t = 1 вклад prev нулевой); `>` против `>=` в
`FindKeyFrame` (после следующего шага состояние то же); полусфера в правилах
загрузчика (`RemoveQuaternionFlips` при распаковке выравнивает знаки заново;
важно лишь для клипов, которые катсцены держат сжатыми).

CMake: `-DSA_ANIM_EXE=<gta_sa.exe> -DSA_ANIM_DATA=<content>` (+
`SA_GTA_REVERSED_ROOT` для проверки ревизии и хешей исходников). Фикстура и
identity.json — в `build/headless/anim_oracle/`, не коммитятся. Без опций
`anim_blend_behavior` проверяет поведение без exe и данных. CTest 26/26 с
оракулом, 21/21 в чистой конфигурации без опций.

Не проверено: реальный FPU (Unicorn считает `FSIN`/`fpatan` в double — на
железе повороты могут отличаться в последнем бите); `RwV3dTransformPoints`
вызывается через колбэк устройства — в оракуле и порте одна и та же формула
строкового произведения, исполнен только `RwMatrixInvert`; иерархия HAnim и
матрицы кожи (п. 1–3 ответа) прочитаны по дизассемблеру, не исполнены;
слияние каналов с разными временами и STEP/выборка недостающего канала
(в ped.glb не встречаются; оракул такие клипы отклоняет); сборка в UE,
визуальная проверка на педе, Linux, производительность.
