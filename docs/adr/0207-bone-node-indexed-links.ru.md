# ADR 0207: BoneNode — индексы списков в существующем IK-состоянии

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** архитектура

## Контекст

Задача #150 перечисляет 11 функций BoneNode (`0x616B30`–`0x6177B0`). Существующий
IkBoneNode уже представляет quaternion, translation, parent, matrix и limits;
в native к ним добавлены intrusive links и список детей. Конструктор не заполняет
payload, деструктор пуст, а два clamp по умолчанию пропущены debug-флагами.

## Решение

Дополнить IkBoneNode explicit Construct/Destroy/Init/accessors/clamps и индексами
previous/next/head/tail/count. AddChild принимает span узлов и два индекса, не хранит
32-битные указатели. Параметры таблицы и skip-флаги явные; initial skip=true совпадает
с EXE. Использовать существующие IkBoneInfo и IkQuatToEuler, не копировать таблицы
оригинального EXE. Новые функции экспортированы SA_CORE_API.

Native lookup ограничен 32 строками со знаковым int16 тегом. Нарушенный индекс,
недостаточная таблица и отсутствие tag для Init/default clamp защищены исключениями;
native-доступ перед таблицей не моделируется как gameplay. В поддерживаемом домене
нет переключателя изменения алгоритма. Существующий SetupBones/host не переписан.

## Отвергнутые варианты

- Отдельный дублирующий BoneNode со своей математикой — уже есть IK-состояние и
  проверенный QuatToEuler, это создало бы две реализации.
- Вектор children вместо intrusive links — не сохраняет наблюдаемое изменение
  previous у прежней головы и отсутствие unlink при RemoveAll.
- Обнулить payload в Construct, очистить детей в Destroy — не делает EXE.
- Включить clamps по умолчанию — меняет debug-состояние оригинала.
- Hardcode BoneInfo — данные читаются из пользовательского EXE или передаются явно.

## Измеренный результат

Oracle сравнивает восемь полных состояний узлов, результаты и GetLimits output bits;
исполняет list helpers, InitLimits и QuatToEuler оригинала без алгоритмических hooks.
1874 случая, 0 расхождений; 24/24 намеренных поломки пойманы исходными 1810 случаями,
затем 64 проверки каждой строки таблицы прошли на исправной версии.
Случаи и итог проверок — в [заметке](../notes/ik-bone-lifecycle.ru.md).
Unreal, внешний вид и производительность не измерены.

## Как вернуть поведение exe / выключить

Skip-параметры true оставляют clamps выключенными, как в EXE. Пустая
`SA_IK_BONE_LIFECYCLE_EXE` пропускает только сравнение. Для удаления нового API убрать
include `cmake/IkBoneLifecycle.cmake` и добавленные объявления/поля IkBoneNode;
нового host-вызова пока нет.

## Где код

- `Source/SaGameCore/Public/IkChain.h`, `Private/IkBoneLifecycle.cpp`
- `tools/prepare_ik_bone_lifecycle_oracle.py`, `tests/ik_bone_lifecycle_comparison.cpp`
- `cmake/IkBoneLifecycle.cmake`, `docs/notes/ik-bone-lifecycle.ru.md`
