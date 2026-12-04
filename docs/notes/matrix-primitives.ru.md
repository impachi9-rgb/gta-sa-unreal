# Базовые операции CMatrix (issue #137)

Источник адаптации: `Almamu/gtasa-pc-matching`, revision
`b9840f3f9d4783aeb12f178732f70dabe4159495`, `src/Game/Maths/Matrix.cpp` (GPL-3.0).
Дополнительно прочитан `gta-reversed`, revision
`7beed6d04dc4a113dcce06e096c1d432882896de`, `source/game_sa/Core/Matrix.cpp`;
его блок атрибуции Plugin-SDK сохранён в реализации.
Проверяемый EXE: GTA SA 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

## Перенесено

| Адрес | Функция | Существенное поведение |
| --- | --- | --- |
| `0x59ACF0` | Detach | Освобождает только ненулевой owned-ресурс; очищает attachment после callback, owner сохраняет |
| `0x59AD20` | UpdateMatrix | Копирует 12 компонентов, сохраняет metadata получателя |
| `0x59AD70` | UpdateRwMatrix | Копирует компоненты и выполняет маску flags `0xFFFDFFFC` из `RwMatrixUpdate` (`0x7F18A0`) |
| `0x59ADD0` | CopyOnlyMatrix | Копирует компоненты и все четыре служебных слова; attachment и owner не затрагивает |
| `0x59AE70` | SetUnity | Единичная ориентация и нулевая позиция; trampoline `0x401BBB` выполняется oracle |
| `0x59AEA0` | ResetOrientation | Сохраняет позицию и metadata |
| `0x59AED0` | SetScale(float) | Одинаковая диагональ, остальные компоненты и позиция обнуляются |
| `0x59AF00` | SetScale(float,float,float) | Разные диагональные значения, позиция обнуляется |
| `0x59AF80` | SetTranslateOnly | Меняет только позицию |
| `0x59AFE0` | SetRotateYOnly | Сохраняет позицию; знак синуса соответствует FSIN/FCHS |

`MatrixPayload` использует существующий `sa::Matrix`, а не layout x86.
Четыре metadata-слова представлены отдельно; attachment — optional фиксированной ширины.
Destroy RenderWare заменён обязательным сервисом освобождения ресурса; core не зависит от RW.
Решение: [ADR без номера](../adr/0220-matrix-primitives-state.ru.md); номер назначается при merge.

## Потребитель

`python tools/core_host_usage.py MatrixPrimitives`: 0 host, 0 core, 11 tests only.
Модуль пока не вызывается production-кодом. Возможная точка последующего подключения:
`ASaBootstrapGameMode::ScriptObjectCreate` в `SaBootstrapScriptObjects.cpp` (инициализация
матрицы и установка позиции); `SaBootstrapWeaponEffects.cpp` потребляет матрицы объектов
и снарядов. Это проверенный фундамент CMatrix, а не законченная игровая механика.

## Проверки и границы

`tools/prepare_matrix_primitives_oracle.py` исполняет все десять функций EXE на 5120 случаях,
по 512 на функцию, PC x87 `0x7F`. Проверяются каждый компонент побитово, все metadata,
attachment, owner и событие освобождения до очистки attachment. Есть self-copy/self-update,
нулевой и ненулевой attachment, owner `0/1/2/0xFFFFFFFF`, произвольные биты входного состояния,
signed zero, subnormal, infinities и payload NaN для операций копирования/scale/translation.
Для вращения проверяются конечные углы в `[-pi, pi]`, включая оба знака нуля и границы.
Сам `RwMatrixUpdate` не подменяется; подменяется только `RwMatrixDestroy` (`0x7F2A20`).
`matrix_primitives_behavior` независимо проверяет сохранение полей, signed zero, self-update,
порядок освобождения, non-boolean owner и повторный detach без повторного освобождения.

Побитовое сравнение завершилось без расхождений на всех 5120 случаях. Проверка чувствительности
поймала 5 из 5 намеренных поломок: UpdateMatrix копирует лишние metadata; отсутствует сброс
RW-флагов; ResetOrientation сбрасывает позицию; Detach признаёт только owner==1;
SetRotateYOnly использует неверный знак синуса. После восстановления оба теста прошли снова.

До обновления main полная headless-сборка Release (MSVC 19.44, x64, parallel 2) прошла,
включая `sa_core_dll_interface_check`; повторная инкрементальная сборка заняла 58,92 с.
Первый полный build занял 1065,95 с и остановился на существующем weather-upstream oracle:
MSBuild не передал пустое унаследованное `GIT_CONFIG_VALUE_0` вложенному Git. Повтор с
`GIT_CONFIG_COUNT=0` только в процессе сборки прошёл; глобальный git config не менялся.
Весь `ctest -C Release -j 2`: 353 passed, 4 skipped, 0 failed, 122,69 с.
Пропущены `timecycle_executable_comparison`, `plane_executable_comparison`,
`stencil_shadows_executable_comparison`, `occlusion_executable_comparison`.
После первоначальной ошибки импорта numpy в существующем `wire_aa_behavior` в отдельный
venv добавлены numpy 2.5.5 и Pillow 13.0.0; финальный прогон выполнен с ними,
Unicorn 2.1.4 и Capstone 5.0.7. Конвертация контента не выполнялась.

После merge актуального main (`a294a997`) в свою ветку headless-сборка снова прошла;
весь `ctest`: 353 passed, 6 skipped, 0 failed, 76,05 с. Оба matrix-примитива теста прошли.
К четырём пропускам выше добавились новые upstream-сравнения
`audio_smooth_fades_executable_comparison` и `memory_manager_executable_comparison`:
их новые EXE cache-опции оставлены пустыми; эти два чужих oracle в данной проверке не запускались.
По обновлённому onboarding собственный ADR оставлен без номера и строки индекса.

Не перенесены остальные методы CMatrix, создание и уничтожение объектов RenderWare,
автоматическое применение этих функций существующими системами host. Unreal не собирался,
игра не запускалась. Вращение для NaN, бесконечностей и углов вне проверенного диапазона
не сравнивалось: совпадение CRT sin/cos с x87 там не заявляется.
Отклонений в проверенном диапазоне не введено.
