# BoneNode: жизненный цикл, списки и ограничения IK

Задача #150: 11 функций дополнены в существующем `IkBoneNode`, без второго
представления ориентации/матрицы. Новый файл `IkBoneLifecycle.cpp` использует
`IkBoneInfo` и уже доказанный `IkQuatToEuler`. Поведение существующего SetupBones и
Unreal-host не переподключалось.

## Источники и адреса

Основной источник — `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Ragdoll/BoneNode.cpp`, `.h`, и определения ListItem/List в
`src/Game/Effects/fxList.h`. Вторичный —
`gta-reversed/gta-reversed@7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Ragdoll/BoneNode.cpp`. Сначала прочитан matching, затем проверены
инструкции EXE 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

| Адрес | Функция | Core |
|---|---|---|
| `0x616B30` | Constructor | `IkBoneNode::Construct` |
| `0x616B80` | Destructor | `IkBoneNode::Destroy` |
| `0x616BD0` | AddChild | `IkBoneAddChild` |
| `0x616BF0` | GetLimits | `IkBoneNode::GetLimits` |
| `0x616C50` | SetLimits | `IkBoneNode::SetLimits` |
| `0x616CB0` | GetSpeed | `IkBoneNode::GetSpeed` |
| `0x616CC0` | SetSpeed | `IkBoneNode::SetSpeed` |
| `0x617050` | GetIdFromBoneTag | `IkBoneIdFromTag` |
| `0x617530` | ClampLimitsDefault | одноимённый метод |
| `0x6175D0` | ClampLimitsCurrent | одноимённый метод |
| `0x6177B0` | Init | `IkBoneNode::Init` |

Также oracle исполняет native ListItem/List ctor/dtor/AddItem/RemoveAll
`0x4A8DB0`, `0x4A8DC0`, `0x4A8DD0`, `0x4A8DE0`, `0x4A8DF0`, `0x4A8EB0`,
переход `0x401C62`, `InitLimits 0x617490`, `QuatToEuler 0x617080` и его CRT-математику.
Алгоритмических заглушек нет.

## Семантика

Конструктор очищает только собственные previous/next и head/tail/count списка детей.
Tag, frame, parent, ориентация, позиция, матрица, пределы и speed остаются прежними.
Публичный Construct позволяет проверить это отдельно от безопасных начальных
значений полей C++-объекта. Native-деструкторы списков пусты: Destroy не отсоединяет
узел, не очищает данные и не уничтожает детей. Это проверенный no-op, не заглушка.

AddChild сначала задаёт parent ребёнка, затем добавляет его **в голову** списка:
previous=-1, next=прежняя голова, у прежней головы previous=новый ребёнок; tail
меняется только для пустого списка. Count увеличивается с int32 wrapping.
Индексы относятся к переданному caller-owned span, -1 — null. Пул/выделение узлов
BoneNodeManager сюда не входит. Внешний caller отвечает за действительные индексы
и целостность intrusive-списка; автоматического удаления из прежнего списка нет.

GetLimits/SetLimits работают только с axis 0/1/2. Неверный axis ничего не меняет,
включая заранее заполненные выходы GetLimits. Порядок GetLimits — minimum, затем
maximum: при одной общей выходной переменной остаётся maximum. Speed не clamp-ится.
GetIdFromBoneTag просматривает ровно 32 строки, сравнивает int32 tag со знаково
расширенным int16 тегом и возвращает первое совпадение или -1.

ClampDefault/Current в EXE читают отдельные debug bytes `0x8D2BD0/1`; по умолчанию
оба true и функции ничего не делают. Порт принимает `skip=true` явно, не меняет
глобальные переменные. При skip=false первый clamp берёт pose из таблицы, второй
вызывает существующий IkQuatToEuler; выбранные оси получают одинаковые min/max.
Даже с пустой axis mask native читает таблицу/вычисляет Euler; последовательность
сохранена. Таблица поступает как span (например, `IkBoneInfos()` после загрузки из
пользовательского EXE); оригинальные таблицы не копируются в код.

Init сохраняет tag и frame identity, копирует quaternion/translation ключевого
кадра, очищает parent и child list, но не собственные previous/next и не матрицу.
RemoveAll очищает только head/tail/count, старые child links не изменяются.
InitLimits вычисляет pose-minus-min и pose-plus-max, speed становится 1, результат true.

## Проверки и границы

`tools/prepare_ik_bone_lifecycle_oracle.py`, `tests/ik_bone_lifecycle_comparison.cpp`,
`cmake/IkBoneLifecycle.cmake`, опция `SA_IK_BONE_LIFECYCLE_EXE`. Oracle запускает все
оригинальные функции и их list/math helpers без подмены. Нулевая страница отображена
только для native SEH конструктора/деструктора, FPCW=0x7f перед каждым вызовом.
Caller готовит синтетические узлы, 32-строчную таблицу, ключевой кадр и debug bytes.
Фикстура содержит индексы и биты значений, не native pointers; файл и identity
manifest остаются в ignored build-каталоге.

Проверяются все поля восьми узлов: связи, tag/frame/parent, quaternion/translation,
матрица с flags, min/max/speed, результаты и оба выхода GetLimits. Три padding-слова
native RwMatrix не имеют portable-поля и не сравниваются. Есть пустой/непустой
child list, все оси и неверные axis, alias выходов, отрицательные/повторяющиеся
теги, обе позиции skip-флагов со всеми восемью масками, случайные нормированные
quaternion и крайние значения float, включая signed zero, subnormal, infinity и NaN.

Итог: 1874 случая, 0 расхождений. Последние 64 случая отдельно проверяют lookup и
Init для каждой из 32 уникальных строк, включая последнюю; остальной набор также
проверяет first-match на повторяющихся тегах. На исходных 1810 случаях пойманы
24/24 намеренных поломки: constructor links/payload, destructor no-op, parent/next/
old-head previous/tail/count AddChild, alias order и Y GetLimits, ось SetLimits,
Get/SetSpeed, signed tag и first match, оба skip-флага, Y clamp, сохранение own links
при Init, frame/rotation/child-list/limit subtraction/speed Init. Исправная версия
после расширения набора снова совпала с EXE.

Полная headless Release сборка прошла за 27,20 с на прогретом build, включая
DLL-interface check и существующий use_gun_behavior. Весь CTest: 341 тест,
333 passed, 0 failed, 8 skipped, 26,64 с. Пропущены content-зависимые timecycle,
plane, stencil_shadows, stats, fx, occlusion, vehicle_fx и weapon_fx: для них
в этом quick-path окружении нет подготовленного контента.

Не проверены Unreal, визуальная IK, производительность, BoneNodeManager pool и
новое использование этих методов host. Для Init/включённого ClampDefault нужен
существующий tag: native при -1 читает перед таблицей; core бросает исключение.
Таблица короче 32 строк и выход за span также вне поддерживаемого native-домена.
Архитектурное решение — [ADR 0203](../adr/0203-bone-node-indexed-links.ru.md).
