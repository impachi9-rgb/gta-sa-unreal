# CBoat: компоненты, очистка и debug helpers

Issue #215. Источник: Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Vehicles/boat.cpp` (GPL-3.0). Проверка: GTA SA 1.0 US,
SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
Физика лодок уже описана в `vehicles-other.ru.md`; здесь только девять
оставшихся функций из issue, без изменений физики.

## Контракт и адреса

- `0x6F00D0 GetBoatAtomicObjectCB`: возвращает переданный atomic, записывает
  его в результат только при флаге `4`. Предыдущий результат иначе сохраняется.
- `0x6F00F0 ~CBoat`: `ReleaseResources` убивает ненулевые engine-fire,
  propeller[0], propeller[1] в этом порядке, обнуляет каждое поле после Kill,
  затем завершает аудио. Это только собственное тело CBoat: вызов
  `CVehicle::~CVehicle` и весь его граф намеренно оставлены владельцу базового
  vehicle. Oracle выполняет настоящий пролог и тело до `0x6F0163`, перед
  переходом к базовому деструктору; игровой callee не заменён заглушкой.
- `0x6F0190 ProcessOpenDoor`: пустая операция.
- `0x6F01A0 SetupModelNodes`: сначала очищает все 12 slots, затем передаёт
  clump и массив сервису FillFrameArray.
- `0x6F01D0 GetComponentWorldPosition`: получает LTM указанного frame и
  копирует его позицию. Допустим существующий индекс 0..11 и действительный
  frame; дополнительной проверки на null или диапазон у оригинала нет.
- `0x6F0200 IsComponentPresent`: всегда true, независимо от индекса/узлов.
- `0x6F0D00 DebugCode`: только для машины игрока, при отпущенном Start
  выбранного pad и новом DPadLeft на pad 0. Выбирает handling ID из model info
  и заново настраивает узлы. Проверка — именно фронт нажатия, не удержание.
  EXE читает handling ID как byte, хотя matching использует локальный uint16.
- `0x6F0D90 DisplayHandlingData`: формирует локально `Thrust %3.2f`, затем
  `Rudder Angle  %3.2f`; рисования текста нет. Сервису передаётся тип строки
  и double-аргумент. Произведение acceleration × mass округляется по x87 PC=24
  с расширенным диапазоном экспоненты через существующий `pedphys::Round24`.
- `0x6F0DE0 ModifyHandlingValue`: только поле 4 меняет steering lock на ±1;
  прочие поля и прочие параметры handling остаются неизменными.

Переносимые handles и явные внешние сервисы следуют подходу ADR 0202.
Состояние и вход выбранного pad передаются явно; 32-битных указателей EXE
и RenderWare-layout в ядре нет. Нового архитектурного решения/ADR нет.

## Проверка и границы

`tools/prepare_boat_components_oracle.py`, `tests/boat_components_comparison.cpp`:
1222 случая, 0 расхождений. Проверены все 256 atomic flags, все комбинации
наличия трёх FX (в том числе повторяющиеся handles), очистка узлов до callback,
позиции как три точных набора float-битов, debug-гейты, handling fields,
signed zero, бесконечности и предел точности float.

Debug-путь выполняет оригинальные FindPlayerVehicle и GetPad по синтетическим
объектам. Заменены только RenderWare FillFrameArray/GetLTM, FX Kill, audio
Terminate и sprintf. Сверяются порядок, аргументы, финальное состояние и
double-биты format-аргументов. Само форматирование CRT, реальные frame matrices,
уничтожение FX/audio ресурсов и базовый деструктор этим сравнением не доказаны.

Пять мутаций в `tools/boat_components_mutations.json`: старые model nodes,
повторная audio termination, удержание вместо нового нажатия, неверное поле
handling и потеря округления x87. Результаты полного CTest и аудита — в PR.

Production host физики — `Source/SaUnreal/Private/SaVehicle.cpp` (MakeBoat и
шаг VehiclePhysics).

## Подключение к хосту (`SaVehicleAirSea.cpp`)

- `SetupModelNodes` — при спавне лодки (CBoat::SetModelIndex). FillFrameArray
  ищет имена таблицы boatIds (`boat_moving_hi`, `boat_rudder_hi`, flaps,
  `static_prop`/`moving_prop`(2), `windscreen_hi_ok`) в `FSaVehicleModel::NodeRest`
  — model-space матрицах всех именованных узлов GLB (первый по имени в порядке
  обхода). FrameWorldPosition — позиция узла через матрицу лодки.
- `ReleaseResources` — в `EndPlay` (FX хост не создаёт, handles 0).
- `ProcessOpenDoor` — в `SetDoor` посадки (`SaBootstrapVehicle.cpp`): у лодки
  дверь не открывается и звука двери нет, как у пустого override EXE.
- Не подключены: `GetComponentWorldPosition`/`IsComponentPresent` — их
  потребители (FX `boat_prop` у static_prop, вращения узлов CBoat::PreRender)
  не портированы; `GetAtomicObject` — callback RenderWare; `DebugCode`,
  `DisplayHandlingData`, `ModifyHandlingValue` — отладочный путь handling,
  которого в хосте нет. Лог один раз при первом спавне лодки.

Unreal собран в `tools\build_branch.ps1`; игра не запускалась, сценарий
для лодки не добавлен. Converted content и исходные файлы игры не изменялись.
