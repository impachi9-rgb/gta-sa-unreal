# CPlaceable: положение и жизненный цикл матриц (#223)

## Источник

Сначала прочитаны `src/Game/Core/Placeable.cpp` и `Placeable.h` из
`Almamu/gtasa-pc-matching`, revision `b9840f3f9d4783aeb12f178732f70dabe4159495` (GPL-3.0).
Дополнительно использован `gta-reversed`, revision `7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Entity/Placeable.cpp`; его атрибуция Plugin-SDK сохранена.
Функции проверены по инструкциям собственного `gta_sa.exe` 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

## Перенесено

| Адрес | Функция | Поведение |
| --- | --- | --- |
| `0x411990` | GetMatrix | Выделяет dynamic-матрицу только при отсутствии и заполняет её простым transform |
| `0x420B30` | GetRoll | `atan2(right.z, sqrt(right.x² + right.y²))`, знак горизонтальной длины меняется при up.z < 0 |
| `0x420B80` | SetPosn(x,y,z) | Перенесённое тело `0x1566E30`: сохраняет все биты аргументов обычными MOV |
| `0x4241C0` | SetPosn(vector) | Загружает все три компонента до записи, допускает self-aliasing |
| `0x54EFD0` | ShutdownMatrixArray | Обратный порядок деструкторов, освобождение, затем null ресурса |
| `0x54F010` | FreeStaticMatrix | Переносит существующую матрицу в начало dynamic-list, не очищая владельца |
| `0x54F200` | IsWithinArea(xy) | Переставляет обратные границы по каждой оси, включает границу |
| `0x54F2B0` | IsWithinArea(xyz) | То же для трёх координат |
| `0x54F3A0` | InitMatrixArray | Ровно 900 элементов, как в PC EXE |
| `0x54F3B0` | RemoveMatrix | Сворачивает матрицу в позицию/heading, обнуляет обе стороны owner-связи, возвращает в free |
| `0x54F4C0` | AllocateStaticMatrix | Переносит существующую матрицу в начало static-list либо выделяет новую |
| `0x54F560` | AllocateMatrix | Не меняет уже выделенную матрицу, при исчерпании вытесняет хвост dynamic-list |
| `0x54F610` | SetMatrix | Без выделенной матрицы при up.z == 1 сворачивает в простой transform, иначе копирует payload |

Исходник gta-reversed для GetRoll заменяет длину её квадратом, считая это эквивалентным.
EXE выполняет FSQRT перед FPATAN, поэтому такая замена меняет результат для неединичного
right-вектора. Порт следует EXE и matching, а не этому изменению upstream.

После FSQRT до FPATAN нет float-store: FSTP ST(2) копирует регистр, поэтому x87 сохраняет
extended exponent при precision control 24. Промежуточные квадраты, сумма и корень используют
существующий `pedphys::Round24` с double-носителем, а не float; результат atan2 сохраняется
в float только на выходе. Пробы `1e-30/1e-38`, `1e30/3e38`, mixed scale и signed zero с обоими
знаками up.z отвергли первоначальную float-реализацию (history 1, step 0, operation 7).
Это измеренное отличие от EXE исправлено, extreme-пробы остаются в постоянном oracle.

AllocateMatrix на PC **не** устанавливает identity: содержимое полученного слота сохраняется.
GetMatrix устанавливает ориентацию/позицию только после первого AllocateMatrix. Static-матрицы
не становятся жертвами вытеснения: берётся последний dynamic-узел. Если нет free и dynamic,
EXE разыменовывает недействительный sentinel owner; portable API требует свободный или
вытесняемый dynamic-слот и не вводит альтернативного поведения.

## Portable-состояние и потребитель

`PlaceableContext` явно получает существующий `MatrixLinkLists`, `span` матриц и `span` сущностей.
Matrix handle — `6 + index`, owner сущности — отдельный fixed-width index с optional-отсутствием.
Это продолжение [контракта списков](matrix-link-lists.ru.md), а не layout x86 или глобальный pool.
Память и lifetime предоставляет тот же `MatrixListServices`. Указатель RenderWare заменён
opaque resource handle; копирование в уже прикреплённую матрицу вызывает обязательный callback
после копирования payload. Explicit services следуют установленному [ADR 0202](../adr/0202-ik-look-at-services.ru.md).
Нового registry или зависимости от RenderWare/Unreal нет; API MatrixPrimitives не требуется.

Сейчас production host держит полноценные матрицы напрямую. Новый allocator seam ещё не
подключён к игре. Возможные места подключения — `ASaBootstrapGameMode::ScriptObjectCreate`
и установка позиции в `SaBootstrapScriptObjects.cpp`, transform-доступы транспорта и педов.
Это проверенный фундамент CPlaceable, а не заявление о готовой видимой игровой механике.

## Oracle и границы

`prepare_placeable_oracle.py` исполняет все 13 функций и их настоящие matrix/list/CRT callees:
49 историй, 6260 операций. Ёмкости 1–4 проверяют исчерпание и вытеснение, отдельная история
проверяет Init на 900 слотов и shutdown. В каждой точке сравниваются простые transform,
matrix/owner handles, оба направления всех списков, 16 слов payload, attachment/owner flags,
внешние прикреплённые матрицы, результаты функций и порядок lifecycle/update-событий.
Есть повторные allocate, promotion/demotion, self-copy, копирование другого занятого слота,
сворачивание при up.z == 1 (в отличие от up.z > 1), обратные/совпадающие/NaN границы,
tiny/huge/mixed-scale/signed-zero right-векторы для GetRoll и оба варианта SetPosn.

x87 control word `0x7F` устанавливается перед каждым вызовом. Оригинальные ctor/dtor,
CRT array-итераторы, CSimpleTransform::UpdateMatrix, CMatrix::operator=, RW update и
trampoline SetPosn исполняются без подмены. Подменены только allocator/free и RW destroy;
последовательность вызовов наблюдается hooks, а не заменяется ими. У SetPosn в `.HOODLUM`
нет helper с push ss/pop ss, поэтому ничего в защищённом теле не пропускается.

`placeable_behavior` независимо проверяет сохранение static-матрицы при eviction, ownership,
FSQRT в roll, включение границ, signed zero, self-aliasing vector stores и collapse SetMatrix.
Проверяемая область trig-функций — конечные heading в [-pi, pi] и конечные компоненты basis;
для позиции проверяются также quiet NaN и signed zero. Совпадение CRT atan2/sin/cos
с x87 вне этой области не заявляется.

Focused headless-проверка точных portable-исходников `Placeable.cpp`, `MatrixLinkLists.cpp`
и `Placement.cpp` (MSVC 19.44, x64, `/fp:precise`, parallel 1) дала 0 расхождений на всех
6260 операциях; поведенческий тест тоже прошёл. Это отдельная лёгкая проверка, а не
полная сборка проекта, DLL-интерфейса или Unreal.
Проверка чувствительности поймала 5 из 5 компилируемых поломок:

- Квадрат right.x преждевременно сохранён в float вместо сохранения stack exponent.
- Вытесняется первый dynamic-узел вместо последнего.
- Collapse SetMatrix при up.z >= 1 вместо точного == 1.
- Обновление attached RW-матрицы вызвано до копирования нового payload.
- Нижняя граница area стала строгой.

После восстановления обе focused-проверки снова прошли.

## Полная headless-проверка

После обновления ветки из main `4210ffcb` полная сборка всех headless-целей Release
(MSVC 19.44, x64, Normal priority, parallel 2), включая `sa_core_dll_interface_check`,
прошла за 978,46 с. Это первая полная сборка с холодными fixtures и обновлённым main;
Unreal в это время не собирался. Все EXE-only опции заполнены через configure_oracles,
converted content не настраивался и не создавался. Использованы Python 3.13.15,
Unicorn 2.1.4, Capstone 5.0.7; CMake 4.4.5.

Полный `ctest -C Release -j 2`: **377 passed, 4 skipped, 0 failed**, 381 тест, 61,17 с.
Оба placeable-теста и проверки feature order / quick-path tools прошли. Пропущены
`timecycle_executable_comparison`, `plane_executable_comparison`,
`stencil_shadows_executable_comparison` и `occlusion_executable_comparison`.
Дополнительные content-dependent сравнения без настроенных data/content-опций в quick
path не создаются; их результаты не заявляются. Отдельная сборка Linux и CMake 3.x
не выполнялась.

Предел инструмента: Unicorn 2.1.4 в отдельном опыте сохранил signaling NaN `0x7F812345`
через FLD/FSTP. Поэтому из этого oracle не делается вывод о реальном x87 для signaling NaN;
такие входы исключены из gate. Для их доказательства нужен native x86 harness с реальным
masked x87, а не правка результата под предположение о железе.

Unreal не собирался, runtime/performance не проверялись. Остальные методы CPlaceable,
host-интеграция и система RenderWare allocation не входят в задачу.
