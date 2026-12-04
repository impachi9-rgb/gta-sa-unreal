# Базовые операции CObject

Issue #172, quick path. Перенос 12 функций GTA SA 1.0 US в
`ObjectBaseOperations.h/.cpp`. Это перенос ядра: новые API пока не вызываются host,
готовая игровая механика и проверка Unreal не заявляются.

## Источники

Первым прочитан Almamu/gtasa-pc-matching, GPL-3.0, revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Objects/Object.cpp`,
`src/Game/Core/Renderer.cpp`. Затем gta-reversed, revision
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Entity/Object/Object.cpp`, с сохранением блока Plugin-SDK.
Ветвления, ширины и порядок сверены с инструкциями собственного hash-pinned
`gta_sa.exe` 1.0 US; oracle выполняет оригинальный код.

| Адрес | Функция | Сохранённое поведение |
| --- | --- | --- |
| 0x553E10 | RemoveLighting | reset проверяется как байт; physicalFlags 0x20000000 пропускает только удаление point lights; ambient и directional выполняются в исходном порядке |
| 0x59F110 | CreateRwObject | безусловный переход к CEntity::CreateRwObject |
| 0x59F120 | CanBeDeleted | false для createdBy 2, 4, 5, 6, true для остальных байтов |
| 0x59F160 | SetRelatedDummy | сначала запись, затем регистрация адреса живого слота; прежняя ссылка не освобождается |
| 0x59F180 | Render | флаг 0x02000000 полностью пропускает рендер; TEMP_OBJECT=3, parentModel!=-1 и флаг 0x80 задают remap и четыре цвета перед CEntity::Render |
| 0x59F200 | SetMatrixForTrainCrossing | forward из cross(vertical,right), cos/sin; up=cross(right,forward); right, position и metadata сохранены |
| 0x59F320 | CanBeTargetted | бит 9 object flags |
| 0x59F330 | RefModelInfo | parentModel получает младшее знаковое слово; AddRef использует полный int32 аргумент |
| 0x59F350 | SetRemapTexture | texture и младшее слово txd пишутся до AddRef; пропуск только для полного int32 -1 |
| 0x59F380 | GetRopeHeight | resolve по handle объекта, чтение высоты |
| 0x59F3A0 | SetRopeHeight | resolve по handle объекта, запись float без ограничения диапазона |
| 0x59F3C0 | GetObjectCarriedWithRope | resolve по handle объекта, возврат handle переносимого объекта |

## Граница host

Порт использует существующие MatrixPayload и явные сервисы/handles (ADR 0220,
0202), новый ADR не требуется. `ObjectBaseState` хранится по стабильному адресу
до снятия зарегистрированных host ссылок; копировать/перемещать его в это время
нельзя. `registerDummy` получает сам живой слот после записи. Dummy должен быть
живым; null в оригинале приводит к недопустимому чтению, этот случай не проверялся.

Сервисы синхронные, не бросают исключения. Renderer, учёт ссылок моделей/TXD и
разрешение rope являются обязанностями host. Объект обязан иметь живой rope:
оригинальные wrappers не проверяют FindRope==-1. Нет автоматического освобождения
прежнего ресурса и нет изменения правила при повторном назначении. Сервисы рендера
подхватывают текущий объект через контекст host; общая remap-текстура явно вынесена
в ObjectRenderState. Установка цветов получает знаковый parentModel и четыре байта.

ObjectDamage уже вызывается из SaBootstrapObjects.cpp, SaBootstrapExplosions.cpp,
SaBootstrapSniper.cpp и SaBootstrapWeapons.cpp. Предлагаемые потребители новых API:
адаптер жизненного цикла/отрисовки объектов в SaBootstrapObjects.cpp и будущий
адаптер кранов/переездов. Подключение этих операций к Unreal в этот PR не входит.

## Oracle

`tools/prepare_object_base_operations_oracle.py`,
`tests/object_base_operations_comparison.cpp`,
`cmake/ObjectBaseOperations.cmake`. Генератор создан tools/new_oracle.py,
использует общие ExeOracle/OracleFixture и маркер sa-feature, CMakeLists не изменён.

1536 случаев: 1024 общих последовательности для одиннадцати функций и 512 матриц.
Проверяются все 256 значений createdBy, независимые условия Render, старшие биты
flags, reset 0/1/2/255, знаковые parentModel, индексы на границах 16/32 бит,
raw float32 высоты, цвета и точный порядок сервисов с промежуточным состоянием.
Для матриц сравниваются все 16 слов, включая сохранение metadata, позиции и right;
компоненты right в [-4,4] (включая оба нуля), не обязательно единичный вектор;
угол конечный в [-pi, pi], включая
оба нуля и float32-округлённые границы. Огромные/нечисловые углы и нечисловой right
не заявлены как проверенные.

FCOS остаётся в x87-регистре до умножения каждой компоненты, затем результат
округляется до float32. Поэтому C++ сохраняет cos в double до этих трёх cast<float>;
раннее приведение cos к float дало 439 расхождений. Остальные векторные произведения,
суммы и сохранённый sin имеют float32-округление, как инструкции оригинала.

Подменяются только endpoints рендера 0x6FFFE0, 0x735D30, 0x735C70, 0x533D30,
0x534310 и удержание ресурсов 0x4C4BA0, 0x731A00. Их внутренности, создание RW,
реальные refcounts и время жизни ресурсов не сравниваются. Сравнивается контракт
вызова и состояние до него. RegisterReference 0x571B70 выполняется целиком на
живом dummy и свободном reference node; oracle дополнительно проверяет реальную
регистрацию адреса слота. SetVehicleColour 0x4C84B0, FindRope 0x556000 с trampoline
0x40602F и оба CrossProduct 0x59C730 выполняются без подмены; hooks только наблюдают
входы. Пропуска инструкций защиты нет. EXE и fixture не коммитятся.

## Результаты и ограничения

Oracle: 1536 случаев, 0 расхождений. Четыре намеренные ошибки компилировались и
были пойманы:

- Раннее округление cos к float: 439 расхождений.
- Проверка remapTxd как int16 вместо полного txd==-1: 930 расхождений.
- Запись общей remap-текстуры после установки цветов: 64 расхождения.
- Ограничение высоты троса диапазоном [0,1]: 972 расхождения.

Исходник восстановлен, повторное сравнение: 1536 случаев, 0 расхождений.
Полная headless Release-сборка, включая sa_core_dll_interface_check, прошла за
249,90 с. Полный ctest: 380 всего, 372 прошли, 0 ошибок, 8 пропущены, 106,80 с.
Пропуски из-за отсутствующего converted content: timecycle, plane, stencil_shadows,
stats, fx, occlusion, vehicle_fx, weapon_fx.
Unreal, host wiring, визуальный результат, звук и производительность не проверяются
quick path.
