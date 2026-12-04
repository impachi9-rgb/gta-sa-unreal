# Завершение Core helpers (issue #86)

Источник: Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`, `src/Game/Core/KeyGen.cpp`,
`Core/EntryInfoList.cpp`, `Core/Placeable.cpp`, `Clothes/OctTree.cpp`,
`Maths/Quaternion.cpp` (GPL-3.0). Эталон — GTA SA 1.0 US (`237dcd1b…e0e059`).

## Что добавлено

- `0x53CED0 GetKey(bytes, length)`: CRC с начальным 0xFFFFFFFF, без финального
  XOR, включая NUL внутри заданной длины. При length <= 0 ничего не читается;
  INT_MIN обрабатывается без signed overflow. `0x53CF70 AppendStringToKey`
  начинает с переданного ключа и останавливается на NUL. Таблица из EXE не
  копируется: общий KeyByte вычисляет тот же полином побитово. Fx::UppercaseKey
  теперь использует KeyByte, сохраняя прежний ASCII folding.
- `0x536E10 CEntryInfoList::Flush`: сохраняет next до unlink/release, обновляет
  head и обе связи соседей, освобождает узлы в порядке обхода. -1 — null handle;
  освобождённые связи самого узла сохраняются. Allocator остаётся владельцу.
- `0x54E8F0 CMatrixLink::Insert`, `0x54E910 Remove`: публичные handle-based
  примитивы InsertMatrixLink/RemoveMatrixLink. Существующие Prepend/Move списков
  используют их. Remove не очищает собственные previous/next. Для Insert
  требуется отдельный target и заранее отсоединённый element.
- `0x59C080 CQuaternion::Get`: записывает только девять элементов rotation,
  сохраняя matrix position. Порядок float-операций и знаки cross terms как в EXE.
- `0x5A7260 COctTreeBase::Init`: level=0, заданный coloursLeft, includeAlpha=false,
  затем Empty существующего дерева. `0x5A7710 InsertTree` сбрасывает level и
  уменьшает бюджет только при новом цвете. `0x5A7750 Insert` повторяет попытку
  при нехватке pool, выбирает reducer, пополняет бюджет на children-1 и Chop.
  `0x5A7840 ReduceBranches` учитывает прозрачный slot. `0x5A7280 FillPalette`
  резервирует прозрачный RGBA (0,0,0,0), начиная обычные цвета с индекса 1.

Нижний уровень ColourOctree не переписан. Новые методы используют существующие
InsertTree/ReduceTree/RemoveChildren/FillPalette и тот же pool/context. Как в
оригинале, на каждом требующем сокращения шаге должен существовать reducible
branch; null-reducer/недостаточный palette buffer — недопустимые входы. Палитра
должна вмещать листья и возможный прозрачный цвет. FillPalette меняет leaf counts
на индексы, поэтому дальнейшая вставка без новой инициализации не обещается.

## Доказательство

`tools/prepare_core_utilities_oracle.py`, `tests/core_utilities_comparison.cpp`:
1110 сравнений, 0 расхождений: 384 CRC pairs, 256 quaternion matrices,
128 Insert/Remove sequences, 64 EntryInfo flush и 278 octree actions;
ещё 14 записей настраивают pool/alpha context. Все целевые функции и их
алгоритмические callees выполняются в EXE, без gameplay-заглушек. Native pool
deallocation EntryInfo тоже выполняется; проверены flags/cursor и порядок release.
Octree проверяется целиком: root/nodes, суммы/counts, flags, cursor, globals и
полная палитра, включая нетронутые bytes. Есть reset непустого дерева.

Пойманы 5/5 ошибок в `tools/core_utilities_mutations.json`,
`tools/octree_base_mutations.json`, `tools/matrix_link_primitives_mutations.json`:
неверный CRC seed, dangling head после Flush, неверный quaternion cross term,
перезапись прозрачного slot и неверный predecessor после Insert. Последняя
мутация сначала обнаружила ошибку генератора (случайный self-insert); теперь
тестируются отдельные targets и случайные круговые связи.

## Потребители и границы

Общий CRC byte-step подключён к Fx::UppercaseKey, используемому загрузчиком FX;
матричные примитивы вызываются существующими MatrixLinkLists. Новые complete
octree/EntryInfo/quaternion API пока не подключены к production host. Для octree
следующий потребитель — quantization одежды/texture conversion; для EntryInfo —
world-sector membership; для quaternion — соответствующий matrix/animation caller.
Это завершение portable core, не новая проверенная игровая механика.

Проверены конечные quaternion inputs без overflow, valid lists и reducible trees;
NaN/payload и extreme quaternion exponent range этим набором не доказываются.
Raw RenderWare flags/padding не представлены portable Matrix. Unreal не собирался,
игра/сценарии/производительность не проверялись. Полная сборка/CTest/audit — в PR.
Отклонений от измеренного поведения нет. Явные handles/allocator services следуют
существующему подходу ADR 0202; нового решения/ADR нет.
