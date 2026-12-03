# Пострадавшие, ResetPanel и PC bridge (#56)

## Источники и перенос

Первым прочитан `Almamu/gtasa-pc-matching`, ревизия
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`:
`src/Game/Core/accident.cpp`, `src/Game/Core/accident.h`,
`src/Game/Vehicles/door.cpp`, `src/Game/Control/bridge.cpp`.
Затем проверены инструкции своего EXE 1.0 US. Дополнительно прочитаны
`gta-reversed/gta-reversed` @ `7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/AccidentManager.cpp` и `Bridge.cpp`. Из gta-reversed не перенесён
DistanceBetweenPoints с квадратным корнем: EXE сравнивает квадраты расстояний.

| EXE | Ядро |
| --- | --- |
| `0x56CE80 ReportAccident` | Реестр из 16 записей, отказ mission/не-revivable, защита от дубля, первый пустой слот |
| `0x56CEE0 GetNumberOfFreeAccidents` | Непустой ped, не beingDealtWith, не healed, не в воде |
| `0x56CF20 GetInstance` | GetAccidentManager: lazy cache в контексте вызывающего, инициализация нового экземпляра, повтор после null allocation |
| `0x56CF90 GetNearestFreeAccidentExceptThisOne` | Поиск слота, исключение по slot identity, optional head filter, строгий минимум |
| `0x56D050 GetNearestFreeAccident` | Настоящий wrapper поиска без исключения |
| `0x6F4910 ResetPanel` | ResetBouncingPanel меняет только frameId; вызван из существующего FixCar |
| `0x41BC70 CBridge::Init` | Настоящий PC no-op |
| `0x41BC80 CBridge::Update` | Настоящий PC no-op |
| `0x41BC90 ShouldLightsBeFlashing` | Всегда false, как EXE |
| `0x41BCA0 FindBridgeEntities` | Настоящий PC no-op |
| `0x41BCB0 ThisIsABridgeObjectMovingUp` | Всегда false для любого model ID |

Report проверяет весь массив на дубликат до вставки, даже если свободный слот
уже встретился. Вставка очищает оба treatment flags перед RegisterReference.
Таблица не выбирает занятый, но «не free» слот для перезаписи. Два разных слота
могут ссылаться на одного педа; исключение одного не исключает другой.

## Точность выбора ближайшего

`0x56CFFD..0x56D02E` считает `(dz² + dx²) + dy²` в x87 PC=24 с широким
диапазоном экспоненты. Сумма сравнивается с сохранённым float minimum до
float-store; только выбранное значение сохраняется. Повторно использован
`pedphys::Round24`, без выдуманного epsilon или изменения порядка суммы.
Начальный минимум — FLT_MAX, сравнение строгое `<`: равные кандидаты не
заменяют первый; NaN не выбирается. Квадраты расстояний от FLT_MAX не проходят
даже при отсутствии другого кандидата.

Отдельный oracle-case отличает сумму квадратов от переставленного выражения.
Другой случай отличает compare-before-store: первый кандидат даёт один
float-subnormal unit, второй — 0,625 unit. Второй меньше до сохранения,
но округляется до того же float. Преждевременный float-store выбрал бы первого.
При принятом значении, округлившемся в ноль, положительный следующий кандидат
уже не меньше сохранённого нуля; это поведение тоже не исправляется.

## Владение и границы хоста

У AccidentManager явные ped handles (`-1` вместо null), у nearest — индекс
слота (`-1` если нет). Native layout/padding и глобальный singleton в core
не переносятся. GetAccidentManager принимает ссылку на current и обязательный
allocator, возвращающий живой writable объект или nullptr. Владение и срок
жизни остаются у хоста. Новый объект инициализируется; cache hit не очищает
таблицу и не вызывает allocator; null может быть повторно запрошен.

Read-only queries передают position/inWater/headRemoved. RegisterReference
обязателен при успешном Report и видит уже вставленную запись. Реальный граф
ссылок и очистка handles при удалении педа принадлежат хосту. Пустых сервисов
по умолчанию нет. Вызовы пока не подключены к Unreal/задачам медиков.
ResetBouncingPanel подключён к уже существующему ремонту без расширения его
области: прежняя заметка о четвёртом native panel за массивом остаётся в FixCar.

## Oracle

`tools/prepare_accidents_oracle.py` исполняет все 11 функций задачи, реальные
конструкторы CAccidentManager (`0x56CE30`) и CAccident (`0x56CDE0`), а также
вложенный вызов nearest из wrapper. Переход GetInstance через `0x40762D`
исполняется без подмены. FS:[0] отображён для SEH frames; исключения не вызываются.
Подменены только allocation (`0x82119A`, проверяется размер 128) и регистрация
ссылки (`0x571B70`). Ветка null allocation — синтетический ответ сервиса, не
утверждение о поведении настоящего operator new при нехватке памяти.

Сравниваются все 16 записей, count, оба nearest, порядок и наблюдаемая запись
RegisterReference. Позиции EXE читаются как из matrix, так и из simple transform,
с различающейся неиспользуемой позицией. Есть все 256 createdBy, оба revive,
маски условий free/head по всем слотам, full/duplicate/hole, исключения,
ties, очень большие и малые float, NaN/infinity и контроль порядка округления.

Lazy cache проверяется при пустом/готовом current и успешном/null allocation,
двумя последовательными вызовами. ResetPanel сравнивается по всем 32 байтам
случайного состояния, включая неизменяемые поля. Настоящие bridge тела
вызываются с рандомизированными globals; проверены отсутствие изменений и оба
false результата. Высокие неопределённые биты EAX не выдаются за результат bool.

EXE SHA-256 проверяется общим runner, x87 CW = 0x7F. Fixture и manifest
с SHA-256 EXE/fixture и ревизией источника остаются в ignored build.

```powershell
tools/configure_oracles.ps1
cmake --build build/headless --config Release --target accidents_comparison
ctest --test-dir build/headless -C Release -R accidents --output-on-failure
```

## Результат проверки

3 157 accident states/queries, 128 lazy-instance cases и 512 panel/bridge
cases — 0 расхождений. Пойманы 22 из 22 намеренных ошибок: mission/revive
guards, duplicate/first-free, reset flags и порядок регистрации, treated/healed/
water/head, исключение слота и ошибочное исключение педа, начальный предел,
float-store до сравнения, порядок суммы, строгие ties, sqrt вместо квадрата,
cache hit и полная инициализация, ResetPanel и оба bridge false результата.
После мутаций исходники восстановлены; baseline снова прошёл сравнение.
Полная headless-сборка Release, включая DLL interface check публичных
заголовков, прошла за 25,01 с. Весь CTest — 324 passed, 0 failed,
8 skipped из 332, 24,33 с. Из-за отсутствия converted content пропущены
timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx.

## Не проверено

Unreal и игра, реальные reference graph/allocator, исключения new/SEH,
срок жизни экземпляра, удаление педа, задачи медиков и интеграция реестра с ними.
Неверные handles/null injured ped вне определённого домена Report не тестируются.
Нет проверки производительности или реализации разводного моста: в PC EXE
эта логика отсутствует. Решение о математике и границах — ADR 0192.

## Подключение к хосту

`ReportAccident` вызывается для мёртвых пешеходов толпы (`CTaskSimpleDead`, 0x63079F) в
`Source/SaUnreal/Private/SaBootstrapAccidents.cpp`; скорая и медики, которые читают таблицу, не
перенесены (`core-host-usage.ru.md`). `CBridge` хосту не нужен: на PC все его функции пустые.
