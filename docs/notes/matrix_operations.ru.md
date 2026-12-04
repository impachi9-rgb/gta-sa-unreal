# Оставшиеся операции CMatrix (issue #138)

Перенесены функции GTA SA 1.0 US: `0x59B1E0 RotateX`, `0x59B460 Rotate`,
`0x59B7E0 ForceUpVector`, `0x59BB60 Update`, `0x59BBB0 UpdateRW`,
`0x59BD10 Attach`. Проверяемый EXE имеет SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

Первым прочитан [gtasa-pc-matching](https://github.com/Almamu/gtasa-pc-matching),
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Maths/Matrix.cpp`
(GPL-3.0). Дополнительно прочитан [gta-reversed](https://github.com/gta-reversed/gta-reversed),
`7beed6d04dc4a113dcce06e096c1d432882896de`, `source/game_sa/Core/Matrix.cpp`;
его атрибуция Plugin-SDK сохранена. Сверены инструкции всех шести функций EXE.

Используются существующие MatrixPayload/AttachedMatrix и сервис освобождения
из [ADR 0220](../adr/0220-matrix-primitives-state.ru.md), без нового решения.
Код находится в MatrixOperations.cpp, объявления — в MatrixPrimitives.h.

## Поведение и арифметика

RotateX и Rotate поворачивают также позицию, сохраняя metadata. RotateX
оставляет FCOS в регистре, но сохраняет FSIN во float32. Rotate хранит часть
коэффициентов во float32, часть оставляет в x87; порядок сложения для right
отличается от остальных векторов. Воспроизведены порядок инструкций и
округления PC=24 с широким показателем степени через существующий Round24.
Нельзя заменять эти выражения обычным общим matrix multiply или FMA.

ForceUpVector не нормализует вход. Он строит right и forward через векторные
произведения, сохраняет позицию и metadata. right.z сохраняется во float32,
но только forward.y читает сохранённое значение; остальные выражения
используют промежуточные значения с широким диапазоном x87. На переполнении
или потере точности это отличается от двух обычных cross-product над float.

Update копирует только векторы из присоединённой матрицы; в EXE нет проверки
null, поэтому перенос требует живого attachment. UpdateRW при отсутствии
attachment ничего не делает; иначе копирует векторы наружу и применяет
существующую маску RW flags `0xFFFDFFFC`. Оба варианта допускают self-update.

Attach сначала освобождает прежний ненулевой owned-ресурс, затем присваивает
новые handle и owner и выполняет Update. Callback видит прежние handle,
owner и payload; не должен бросать исключений или менять входное состояние.
Новый resource ненулевой и должен оставаться живым после освобождения старого.
Вызывающий код разрешает handle в переданный payload, который может совпадать
с matrix.payload. Native bool-аргумент сохраняется как zero-extended low byte,
включая неканонические значения; он не заменён преобразованием `!!owner`.

## Oracle и пределы доказательства

Новый набор создан через tools/new_oracle.py. Общие ExeOracle и OracleFixture
используются в tools/prepare_matrix_operations_oracle.py и
tests/matrix_operations_comparison.cpp. 6144 случая, по 1024 на функцию:
полные снимки двух матриц, четыре metadata-слова каждой, attachment, owner,
порядок и наблюдаемое состояние при освобождении. Проверяются self-update,
пустой attachment для UpdateRW, owned/unowned, non-boolean owner, low-byte
аргумент Attach, signed zero, subnormal, большие конечные числа и случайные
битовые состояния. Для операций копирования проверяются также NaN/infinity.

Для вращения проверяются конечные углы в [-pi, pi], включая границы,
округлённые до float32, оба знака нуля и случайные углы. Огромные и нечисловые
углы, а также детали FSIN/FCOS вне этого диапазона не проверены.
Подменён только RwMatrixDestroy (`0x7F2A20`), наблюдающий освобождение.
UpdateRwMatrix (`0x59AD70`) и RwMatrixUpdate (`0x7F18A0`) исполняются в EXE.
Игровые данные и fixtures в Git не входят.

Результат: 6144 случая, 0 расхождений. DLL-интерфейс ядра собран.
Обнаружены все пять компилируемых намеренных ошибок:

- Сохранение cosine RotateX во float32 до умножения: 918 расхождений.
- Сужение каждого произведения до float32 вместо широкого exponent x87: 456.
- Порядок сложения right.x как у остальных столбцов: 3.
- Нормализация low-byte owner Attach через `!!owner`: 438.
- Освобождение старого ресурса после присваивания нового handle/owner: 714.

После восстановления исходного кода повторено сравнение: 0 расхождений.

Общий GitHub CI на CMake 3.x выявил незаданную политику CMP0057 в
script-mode проверке порядка модулей. Функция sa_feature_order теперь
определяется с локальной политикой IN_LIST=NEW без изменения политик
вызывающего скрипта. Негативные тесты проверяют причину ошибки, а не только
ненулевой код возврата. Ошибка воспроизведена на CMake 3.31.6; исправление
проверено на 3.31.6 и 4.5.1. Те же изменения отправлены в предыдущий PR #649.

Финальная полная headless-сборка Release после исправления CI: 168,1 с,
включая DLL-интерфейс. Весь ctest: 374 теста, 366 passed, 0 failed,
8 skipped, 77,32 с. Пропущены timecycle, plane, stencil_shadows, stats,
fx, occlusion, vehicle_fx, weapon_fx: отсутствуют необходимые игровые данные
быстрого пути. Окружение: Python 3.13.14, Unicorn 2.1.4, Capstone 5.0.7,
MSVC 19.44, CMake 4.5.1; совместимость script-mode отдельно проверена на 3.31.6.

## Потребитель

Эти шесть API пока не вызываются production-хостом. Существующий модуль
MatrixPrimitives тоже пока служит проверенным фундаментом. Возможные точки
подключения — ASaBootstrapGameMode::ScriptObjectCreate и FrameToClump в
SaBootstrapScriptObjects.cpp (матрицы объектов и их кадров), а также матрицы
объектов/снарядов в SaBootstrapWeaponEffects.cpp. Перенос не завершает
игровую механику. Unreal не собирался, игра и визуальные сценарии не запускались.
