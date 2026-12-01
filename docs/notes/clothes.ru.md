# Сборка тела CJ из одежды (Clothes, ClothesBuilder)

Ветка `agent/clothes` (от main `f441e6e`). Порт в ядро `SaGameCore` сборки тела игрока
gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`): CPedClothesDesc, CClothes, CClothesBuilder —
геометрия, скин, материалы **и сборка текстур** (смешивание тел, татуировки, одежда поверх).
Имена — gta-reversed `afbc26d7`; там большая часть builder'а не реверснута (plugin::Call),
порт сделан по дизассемблеру.

Файлы: `Source/SaGameCore/Public/{Clothes.h,ClothesBuilder.h}`,
`Private/{Clothes.cpp,ClothesBuilder.cpp,ClothesTextures.cpp}`, `tests/clothes_behavior.cpp`,
`tests/clothes_comparison.cpp`, `tools/prepare_clothes_oracle.py`. Общие файлы: в конец
`CMakeLists.txt` — цели и опции `SA_CLOTHES_EXE` / `SA_CLOTHES_CONTENT`; в конец
`THIRD_PARTY_NOTICES.md` — свой раздел. Существующие файлы ядра и `Source/SaUnreal/**` не менялись.

## Что перенесено (адреса exe)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CPedClothesDesc::Initialise` / ctor | 0x5A78F0 / 0x5A8020 | |
| `SetModel(key)`, `SetModel(name)` | 0x5A7910, 0x5A7920 | |
| `SetTextureAndModel(key)`, `(name)` | 0x5A8050, 0x5A8080 | слот текстуры 18 = слово fatStat |
| `CClothes::GetTextureDependency`, `GetDependentTexture` | 0x5A7EA0, 0x5A7F30 | |
| `CClothes::Init` | 0x5A80D0 | PlayerClothes: ключи текстур и зависимых моделей = 0xFFFFFFFF |
| `CClothes::LoadClothesFile`, `GetClothesModelFromName` | 0x5A7B30, 0x5A7A20 | |
| `CClothes::GetPlayerMotionGroupToLoad`, `GetDefaultPlayerMotionGroup` | 0x5A7FB0, 0x5A81B0 | |
| `CClothes::ConstructPedModel`, `RebuildPlayer`, `RebuildPlayerIfNeeded`, `RebuildCutscenePlayer` | 0x5A81E0, 0x5A82C0, 0x5A8390, 0x5A8270 | часть про одежду, `sa::ClothesState` |
| `CClothesBuilder::CreateSkinnedClump` | 0x5A69D0 | флаги изменений 0x8D0AA4..A6 |
| `PreprocessClothesDesc` | 0x5A44C0 | правила CUTS/SETC/TEX/HIDE/IGNORE/EXCLUSIVE |
| коэффициенты normal/fat/muscle | 0x5A42B0 | fat из дескриптора, muscle из CStats |
| `ConstructGeometryArray`, `BlendGeometry` (3), `StoreBoneArray` | 0x5A55A0, 0x5A4940, 0x5A48B0 | |
| `AddWeightToBoneVertex` | 0x5A4840 | |
| `ConstructGeometryAndSkinArrays`, `BuildBoneIndexConversionTable` | 0x5A6530, 0x5A56E0 | |
| `RwV3dNormalize` (таблицы sqrt / 1/sqrt) | 0x7ED9B0, таблицы 0x7EDE90 | |
| `ConstructTextures`, `GetTextureFromTxdAndLoadNextTxd` | 0x5A6040, 0x5A5F70 | |
| `CopyTexture`, `PlaceTextureOnTopOfTexture` | 0x5A5730, 0x5A57B0 | |
| `BlendTextures` 2/3/3+татуировки | 0x5A5820, 0x5A59C0, 0x5A5BC0 | |
| `RwTexDictionaryFindNamedTexture` | 0x7F39F0 | без учёта регистра ASCII |

`BlendGeometry` 2-way (0x5A4F10) и `CopyGeometry` (0x5A5340) CreateSkinnedClump не вызывает —
не портированы. `CClothes::RequestMotionGroupAnims` (0x5A8120, стриминг fat/muscular IFP),
удаление старого RwObject, `CPed::Dress`, перенос ассоциаций анимации и IK-задача из
RebuildPlayer — дело хоста.

## Как это работает

1. `CreateSkinnedClump(dict, newDesc, oldDesc, cutscene, inputs)`: пустые слоты
   torso/head/hands/legs/feet *самого newDesc* заполняются стоковыми моделями. Сравнение с
   oldDesc: stats (fat или muscle дескриптора) → 0x8D0AA4 и 0x8D0AA5; модели → 0x8D0AA5;
   текстуры → 0x8D0AA6. Ничего не изменилось — `nullopt` (в exe nullptr). Копия
   дескриптора проходит `PreprocessClothesDesc`.
2. Коэффициенты: `fat = clamp((descFat − 200)·0.00125)`, `muscle = clamp(CStats muscle·0.001)`,
   `normal = 1 − fat − muscle`; при сумме > 1 fat и muscle делятся на сумму, normal = 0.
3. Если изменились текстуры или stats и это не катсцена — словарь игрока очищается и
   строится заново: татуировки (слоты 4..12) накладываются друг на друга; torso =
   torso/torso_fat/torso_ripped из `player_torso` смешаны по коэффициентам (с татуировками
   по их альфе), сверху (альфа ≠ 0) первая текстура словаря одежды торса; legs — так же из
   `player_legs` без татуировок; head — `face` словаря головы (ключ текстуры головы или
   `player_face`), смешанный с `face_fat` по доле fat; feet — первая текстура словаря обуви
   (или `player_feet`); necklace/watch/glasses/hat/extra1 — первые текстуры своих словарей.
   Каждая новая текстура ставится в начало словаря, фильтр 0x1102 (linear, wrap).
4. Материал на слот: белый, текстура словаря `torso, head, torso (руки), legs, feet,
   necklace, watch, glasses, hat, extra1`; нет текстуры — материала нет (0xFFFF).
5. Каждая модель слота: `BlendGeometry` по вершинам (позиции, нормали → RwV3dNormalize,
   UV, веса: первые четыре кости по порядку появления, перенормировка только если была
   пятая), строка gBoneIndices = boneId узлов.
6. Склейка: вершины слотов подряд, треугольники со сдвигом базы (uint16), материал
   треугольника = материал слота (список материалов в порядке первого использования).
   Индексы костей переводятся в индексы иерархии игрока (`RpHAnimIDGetIndex`, нет — 0).
   Скин берёт число костей и skin-to-bone матрицы скина игрока.

## Расхождения с gta-reversed afbc26d7 (порт следует exe)

- `CClothes::Init` (0x5A80E1/0x5A80EA) пишет 0xFFFFFFFF, upstream — 0. Поэтому первая
  RebuildPlayer всегда видит изменения текстур.
- Флаги изменений CreateSkinnedClump (0x5A6B84..0x5A6C25) — см. выше; upstream ставит
  textureHasChanged в обеих ветках и присваивает geometry/ratios по моделям/текстурам.
- Коэффициенты: exe умножает на 0.00125 и 0.001 (0x865354, 0x858CDC), upstream делит.
- BlendGeometry upstream (шаблон) индексирует веса `i + wi`, складывает в другом порядке и не
  нормализует нормали; exe: порядок сумм по осям разный (см. код), RwV3dNormalize, сумма для
  перенормировки `((w3+w2)+w1)+w0`.
- BlendTextures (все три) upstream с вложенными циклами по внешнему счётчику и
  `multiply_weighted`; exe: `_ftol` (усечение) от `a·r + b·r…` в одинарной точности, младший
  байт; 2-way копирует альфу **первого пикселя** цели во все пиксели (0x5A5884);
  татуировка: `trunc((tat − base)·alpha·(1/255f) + base)`.
- PlaceTextureOnTopOfTexture: счётчик по источнику (upstream — по цели).
- StoreBoneArray пишет −1 только после последнего узла (при < 64), upstream заполняет строку.
- LoadClothesFile: теги в нижнем регистре через `_stricmp`; неизвестный тег повторяет
  предыдущий; upstream — strcmp с заглавными и unreachable.
- PreprocessClothesDesc, ConstructGeometryArray, ConstructGeometryAndSkinArrays,
  ConstructTextures upstream не реверснуты.

Дефолт новой игры: exe сам не одевает CJ — `CPlayerPedData::AllocateData` даёт нулевой
дескриптор. main.scm (MAIN, смещение 0xE9D3, опкод 087B ×4, затем 070D) ставит
VEST/VEST, JEANSDENIM/JEANS, SNEAKERBINCBLK/SNEAKER, PLAYER_FACE/HEAD; это
`sa::SetNewGameClothes` + `ClothesState::RebuildPlayer`.

Особенности, которые сохранены/обработаны: неопределённые места exe (начальное
содержимое стековой таблицы костей, переполнение 8 условий IGNORE, отсутствующие модели и
словари, которые exe стримил бы мусором или падал) — порт подставляет 0/пропускает и пишет
в `problems`.

## Проверка

- `clothes_behavior` (без exe): дескриптор, правила, PreprocessClothesDesc, коэффициенты,
  группы движения, AddWeight/BlendGeometry, текстурные операции, CreateSkinnedClump и
  ClothesState на синтетике.
- `clothes_executable_comparison` (`-DSA_CLOTHES_EXE=… -DSA_CLOTHES_CONTENT=…/content`):
  Unicorn исполняет **весь CreateSkinnedClump** exe (с ConstructTextures и всеми blend'ами),
  CClothes::Init + LoadClothesFile на content/data/clothes.dat; заглушки только у стриминга,
  каталога player.img, создания RW-объектов (память в раскладке движка), lock растров и
  CTimer. Сравнение побитовое: 11 последовательных сборок (как RebuildPlayer против
  PlayerClothes: новая игра, повтор без изменений → nullptr, fat 800/muscle 100, 1000/1000,
  muscle 700, 5 татуировок, «уличный» комплект с аксессуарами и правилами hoodya, gimp,
  valet+cornrows, balaclava, смена только текстуры), 26 моделей одежды, 20297 вершин
  (позиция, нормаль, UV, индексы, веса), 24724 треугольника с материалами, 68 материалов,
  62 текстуры (имя, размер, filterAddressing, FNV-1a пикселей); плюс 3000 RwV3dNormalize,
  3000 коэффициентов, 3000 групп движения, 1500 PreprocessClothesDesc на случайных
  дескрипторах, 4 одноисточниковых BlendTextures (0x5A5820) на RGBA-татуировке и теле
  (в ванили нет face_fat, поэтому сборки до этой функции не доходят). Итог: 0 расхождений.
  Мутации порта «альфа 2-way не с первого пикселя», «условие перенормировки весов по w3»,
  «1/255 делением» оракул ловит. Не ловятся (не достигаются на ванильных данных):
  переполнение восьми условий IGNORE/EXCLUSIVE; перестановка слагаемых двух произведений
  (сложение двух чисел коммутативно, это не мутация).
- Таблицы RwV3dNormalize строятся при PC=24: конструктор 0x7EDE90 вызывает RwEngineStart
  (0x7F2E70) после CreateDevice без FPU_PRESERVE (ADR 0125, баг 313). Раньше здесь было
  допущение про 53 бита; оно давало 1066 неверных записей обратного корня из 4096. Оракул
  запускает 0x7EDE90 с FPCW 0x7F. Чтением памяти процесса игры не проверено.
- Не проверено: UE-хост, рендер, как glb читает не-конвертерный (Blender) экспорт.

## Интерфейс для хоста

Что читать из `content/clothes` (format.md 8.2) — так же, как Resource System строит DFF
(`src/clothes/clothes_mesh.cpp`, `clothes_skeleton.cpp`; эталон на Python —
`read_item` в `tools/prepare_clothes_oracle.py`):

- `models/<item>.glb` → `sa::ClothesItemModel`, `library.AddModel("<item>", …)`:
  - три узла с `extras.gtasa.bodyShape` normal/fat/ripped → `shapes[0..2]`;
  - скелет: суставы скина normal; порядок узлов HAnim — обход в глубину от единственного
    корня, дети в порядке скина; `nodeBoneIds[n]` = `boneId` узла n;
  - вершины примитивов подряд (примитивы с одинаковыми accessor'ами делят вершины),
    POSITION/NORMAL в осях GTA `(x, −z, y)`, TEXCOORD_0 как есть, WEIGHTS_0 как есть
    (без нормировки), JOINTS_0 → индекс узла (через суставы скина этой формы);
  - `_VERTEX_ID`: вершина i встаёт на место id, из дубликатов берётся первая; индексы
    треугольников заменяются на id; треугольники всех примитивов подряд (тройки glTF).
- `textures/<folder>/*.png` → `sa::ClothesTextureDictionary`, `library.AddDictionary("<folder>", …)`:
  пиксели в порядке B,G,R,A (альфа 255 у PNG без альфы), `textures` в порядке итерации
  словаря RW — по возрастанию имени файла (загрузчик пишет по убыванию, RW вставляет в
  голову); имя — имя файла без `.png` (≤ 31 символа).
- Скелет игрока: boneId иерархии `peds/player.glb` в порядке HAnim (по умолчанию
  `sa::StockPedBoneIds()`, 32 кости format.md 8.1), его inverse bind matrices.
- Состояние: `sa::ClothesState` (`Init(clothes.dat)`), дескриптор игрока
  `sa::PedClothesDesc` (новая игра: `SetNewGameClothes`), словарь игрока
  `sa::ClothesTextureDictionary` (изначально текстуры player.glb), CStats fat/muscle.

Вызов: `auto body = state.RebuildPlayer(desc, playerDict, fat, muscle, false, library);`
(или `RebuildPlayerIfNeeded` каждый кадр/по изменению статов). `nullopt` — ничего не
менять. Иначе:

- `body->mesh` — один скинированный меш: позиции/нормали/UV в осях GTA (перевести как
  остальную геометрию, (x, z, −y) → glTF или сразу в UE), `boneIndices` — индексы костей
  иерархии игрока, `weights` (4 влияния). Для UE: `USkeletalMesh` на скелете player.glb
  (тот же, что сейчас у fam1/player) — секции по `triangleMaterials`/`materials`
  (треугольники с −1 не рисуются), либо динамическая геометрия с GPU-скиннингом от тех же
  bone-трансформов. Порядок вершин треугольника — как в RW (обход как у остальных мешей).
- `body->materials[i].texture` — имя текстуры в `playerDict` после вызова; при
  `texturesRebuilt` перезалить текстуры (`UTexture2D` B8G8R8A8, без мипов; фильтр
  0x1102 — bilinear, wrap).
- Анимации: группа движения `sa::GetDefaultPlayerMotionGroup(fat, muscle, anims)` →
  `PlayerControlInputs::defaultPlayerMotionGroup`; стриминг блоков fat/muscular — по
  `GetPlayerMotionGroupToLoad` (RequestMotionGroupAnims не портирован).
