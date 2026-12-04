# Проверка застрявших машин (CStuckCarCheck, #379)

Источник: `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Control/script.cpp`, GPL-3.0. Дополнительная сверка структуры:
`gta-reversed@7beed6d04dc4a113dcce06e096c1d432882896de`, `source/game_sa/StuckCarCheck.*`.
Эталон поведения — поддерживаемый gta_sa.exe 1.0 US (SHA-256 `237dcd1b…e0e059`).

## Перенесено

| Адрес | Функция |
| --- | --- |
| 0x4639E0 | Init: 16 пустых записей, позиция −5000, время uint32 −1 |
| 0x463A60 | AttemptToWarpVehicle: камера/зеркало, куб ±4, перемещение и направление |
| 0x463B80 → 0x156DC70 | RemoveCarFromCheck: сброс всех совпадений |
| 0x463C00 → 0x15619B0 | HasCarBeenStuckForAWhile: флаг первого совпадения |
| 0x463C40 → 0x1565300 | ClearStuckFlagForCar: снятие флага всех совпадений |
| 0x463C70 → 0x156A310 | IsCarInStuckCarArray |
| 0x465680 | Process: таймер, расстояние, причины переноса, подбор узлов |
| 0x465970 → 0x15627A0 | AddCarToCheck: первый свободный слот, без удаления дубликатов |

Сброс элемента 0x463970 представлен значениями `Entry{}`. Сохранены строгое `now >
lastChecked + checkTime` с переполнением uint32, строгое расстояние `< radius`, порядок
PC24 `(dz² + dy²) + dx²` и sqrt. Без водителя обновляются позиция/время, старый stuck-флаг
остаётся. Невалидная машина удаляется. Причины переноса: stuck, переворот, вода; проверка
переворота вызывается и при уже сработавшей другой причине. Видимая машина не переносится.
Отрицательное int8 число узлов выбирает OldNode/NewNode; неотрицательное — последовательный
поиск ближайших узлов до первого удачного переноса. Удачный перенос сам stuck-флаг не снимает.

Важное отличие от gta-reversed: `HasCarBeenStuckForAWhile` возвращает флаг **первого**
совпавшего хендла, даже false, а не ищет любое совпадение с true. Порт следует EXE.

## Границы хоста

Обязательные `StuckCarServices` предоставляют пул машин, переворот, видимость, миссионные
сущности в кубе, узлы дороги и перенос машины. Контракты — ADR 0217. Время передаётся явно,
одним снимком на Process. Хендлы int32 и узлы uint32 не содержат адресов исходного процесса.
SetCoordinates обязан обновить и host-машину, и её открытую позицию до возврата.

Производственных вызовов нового модуля нет. Скриптовая команда 0x03CC уже вызывает
`ScriptGame::AddStuckCarCheck`, но тот остаётся Unimplemented; её подключение к данным
машин и дорожной сети Unreal — следующий полный путь. Имеющееся удаление застрявшего
трафика в `CarCtrl::StuckCarIsRemoved` — другая система и не менялось.

## Доказательство

`tools/prepare_stuck_car_oracle.py` повторно использует существующий runner Oracle,
выполняет все восемь оригинальных функций с x87 CW=0x7F и искусственным пулом машин.
Новые fixtures строятся через `sa_add_oracle`, `SA_STUCK_CAR_EXE`; без EXE тест пропускается.
Оригинальные игровые файлы/таблицы в Git не добавляются.

`tests/stuck_car_comparison.cpp`: 2691 сравнение без расхождений — все поля 16 записей,
позиции/направления машин, результаты запросов и порядок/аргументы camera/path/world-вызовов.
Проверены полный массив и дубликаты, устаревшие хендлы, удаление и повторная инициализация,
граница таймера и его переполнение, отсутствие водителя, границы радиуса (32 вектора ×
три соседних float-порога), все причины переноса, основная камера/зеркало, занятый куб,
ошибки узлов и удачные переносы по обеим веткам поиска.

`tools/stuck_car_mutations.json`, существующий `tools/mutation_check.py`: 5/5 ошибок пойманы
(любое совпадение вместо первого; >= deadline; <= radius; основная frustum вместо зеркала;
продолжение перебора после успешного переноса). Первоначально две мутации выявили
недостижимые ветки в тестовых данных; добавлены целевые случаи, затем все пять пойманы.
Исходный код восстановлен и проходит сравнение.

Не проверены Unreal, реальные camera/collision/pathfinding вычисления, физика переноса,
игровые сценарии. Они подменены явными ответами сервисов; решения и аргументы core проверены.
Защищённые переходы исполняются по реальным телам; обход push ss/pop ss здесь не потребовался.

Финальный прогон 2026-12-04: Release headless вместе с DLL interface check собран за
27,39 с; общий CTest — 344 passed, 0 failed, 8 skipped из 352 за 25,04 с.
Без данных пропущены timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx,
weapon_fx executable comparisons. `public_audit.py --tree`: 0 находок.

## Подключение к игре (хост)

Ядро скриптов держит `ScriptVm::stuckCars` (как `CTheScripts::StuckCars`):

- команды `0x03CC ADD_STUCK_CAR_CHECK`, `0x072F ADD_STUCK_CAR_CHECK_WITH_WARP` (флаги
  «не ноль», число узлов как int8), `0x03CD REMOVE_STUCK_CAR_CHECK`, `0x03CE IS_CAR_STUCK`,
  `0x06FC DOES_CAR_HAVE_STUCK_CAR_CHECK` — `ScriptCommandsMap.cpp`; хендл не проверяется;
- `SET_CAR_COORDINATES` (0x00AB) снимает флаг машины, как `CCarCtrl::SetCoordsOfScriptCar`
  (0x4342A0); `SET_CAR_COORDINATES_NO_OFFSET` (0x088C) в порте ещё нет;
- `CStuckCarCheck::Process` (0x465680) — в `ScriptVm::Process` после `UpdateTimers`, со
  временем `CTimer::m_snTimeInMilliseconds`; `Init` — в `CTheScripts::Init` и
  `CMissionCleanup::Process`. Без мира хоста (`StuckCarWorld()` == nullptr) машины не
  добавляются и Process не идёт (headless).

`ScriptGame::AddStuckCarCheck` (заглушка Unimplemented) удалён. Поведенческий тест
`script_vm_behavior` (StuckCarCommands): добавление, флаги warp, ожидание времени, «застряла»
только с водителем, перенос на первый узел с координатами, снятие флага SET_CAR_COORDINATES,
удаление, исчезнувшая машина, очистка миссии, отсутствие мира. 4/4 намеренные поломки пойманы
(нет Process, потеряны флаги warp, нет снятия флага, нет очистки миссии).

Хост — `Source/SaUnreal/Private/SaScriptStuckCars.cpp` (`FSaScriptWorld::FStuckCars`):
машина — script-машина (позиция физики), водитель — script-пед на месте водителя или игрок
за рулём, вода — `bIsInWater` (бит 8 `m_nPhysicalFlags`), `OldNode/NewNode` — узлы
`CAutoPilot`; переворот — `SaScriptCarUpsideDown`; видимость — фрустум нарисованной камеры
(`SaCameraView`, вынесен из `SaBootstrapPickups.cpp`); узлы — `ThePaths` стримингового мира;
перенос — `SET_CAR_COORDINATES` хоста со снятием флага и `SetHeading`.

Отличия хоста (логируются один раз): зеркала нет (`MirrorActive` — false); без камеры сфера
считается видимой; у script-объектов нет коллизии в хосте — радиус 0 в
`FindMissionEntitiesIntersectingCube` (машины и пешие педы — радиус сферы коллизии; учитываются
все сущности, а не только из секторов куба).

`-SaStuckCarAt=ms:x,y,heading[,warp]` — проверочная машина с водителем
(`CREATE_RANDOM_CHAR_AS_DRIVER`).

Прогон пакета 2026-12-04: в машине не было водителя — хост не реализовал
`Peds::CreateRandomAsDriver` (и `CreateRandomAsPassenger`), а `Process` без `pDriver` машину не
судит. Теперь хост сажает пешехода модели 7 (CIVMALE), как `CREATE_RANDOM_CHAR`; выбор
`CPopulation::AddPedInCar` (0x613A00) не перенесён и логируется один раз. Вторая причина —
`CMissionCleanup::Process` в конце интро (~21–22 с при `-SaBrainsPlaceAt=18000` у дома) делает
`StuckCars.Init()`, как exe, и снимал проверку, добавленную в 18.5 с; сценарий
`stuck-car-check` ставит машину в 26 с, после очистки.
