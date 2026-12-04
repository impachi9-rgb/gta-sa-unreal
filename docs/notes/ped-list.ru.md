# Списки пешеходов, scanner и проверка машин (#31)

## Источники и перенос

Первым прочитан `Almamu/gtasa-pc-matching`, ревизия
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`:
`src/Game/Task/TaskAllocator/formation.cpp`, `src/Game/Peds/pedplacement.cpp`,
`src/Game/Peds/PedIntelligence.cpp`. Затем проверены инструкции своего EXE 1.0 US.
Дополнительно прочитан `gta-reversed/gta-reversed`, ревизия
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/PedList.cpp`, `PedList.h`, `PedPlacement.cpp`, `PedScanner.cpp`.
Атрибуция Plugin-SDK из заголовка сохранена.

`sa::PedList` — переносимый список из 30 явных ped handles: `-1` вместо null.
Счётчик и массив сохраняются раздельно, без приведения к native layout.
Группа передаётся восемью handles, пул — span слотов с handle/type, включая
пустые слоты. Игровые адреса используются только приватным oracle.

| EXE | Перенесено |
| --- | --- |
| `0x699DB0 Empty` | Нулевой count, все 30 слотов пусты |
| `0x699DD0 BuildListFromGroup_NoLeader` | Занятые слоты 0..6 по порядку, без лидера |
| `0x69A340 BuildListFromGroup_NotInCar_NoLeader` | Исключение сидящих в машине или входящих в неё |
| `0x69A3B0 BuildListOfPedsOfPedType` | Пул в обратном порядке; максимум 30 совпадений |
| `0x69A420 RemovePedsThatDontListenToPlayer` | Просмотр исходного count, затем уплотнение |
| `0x69A450 RemovePedsAttackingPedType` | Несмотря на имя, оставляет только атакующих указанный тип |
| `0x69A4C0 ExtractPedsWithGuns` | Перенос не-melee участников с уменьшающейся границей цикла |
| `0x6168E0 IsPositionClearOfCars(Vector3)` | Сфера радиуса 0,25 м, только vehicles, возвращается entity handle |
| `0x5FFEF0 ScanForPedsInRange` | Вызов сканера в режиме 1 только для живого педа |

## Сохранённые особенности EXE

- Add при полном назначении ничего не добавляет, но Extract всё равно удаляет
  исходного педа. Это не исправлено на сохранение участника в источнике.
- Extract сравнивает индекс с текущим, уже уменьшенным count источника.
  Извлечение всех вооружённых участников не гарантируется. Destination не
  обнуляется перед операцией. Alias destination == source не запрещён.
- FillUpHoles (`0x699E20`) уплотняет все 30 слотов стабильно, а count не
  пересчитывает. В частности, alias/грязный хвост могут оставить расхождение
  между count и фактическим числом непустых слотов; оно сравнивается с EXE.
- Обычные фильтры, в отличие от Extract, сохраняют исходную границу цикла.
  Attack-фильтр требует task 1000, непустую цель и равенство типа цели.
- Pool идёт с конца. При более 30 совпадениях остаются последние слоты пула,
  а не первые; занятость берётся из явных слотов, не из native flag layout.
- IsPositionClearOfCars возвращает сущность столкновения, не bool «свободно»;
  `-1` означает отсутствие столкновения. Предметные проверки других overload
  (`0x616A40`) этим переносом не заменяются.

## Граница хоста и допустимые входы

`PedListServices` задаёт обязательные read-only запросы: in-car/entering,
doesntListen, task/target/type, melee classification. Предикат melee берётся
у хоста: здесь не добавляется произвольная таблица «оружие/не оружие».
Для scanner обязательны IsAlive и ScanForEntitiesInRange; scanner — явный
handle. Sphere service получает позицию, радиус, ignore и все шесть native
фильтров. Пустые callbacks не имеют нейтрального fallback.

Count должен лежать в 0..30, фильтры и Extract требуют валидные handles в
исходном counted prefix. EXE разыменовывает null там; такие входы не объявлены
поддерживаемыми. В том числе нельзя подавать несогласованный результат alias
дальше в фильтр без восстановления плотного prefix. Методы не изменяют ped
state и не подключены автоматически к вызовам Unreal.

## Доказательство

`tools/prepare_ped_list_oracle.py` исполняет все девять функций на синтетических
списках, CPedGroupMembership и CPedPool. Native GetMember (`0x5F69B0`) и
FillUpHoles выполняются настоящими инструкциями. Empty проходит оригинальный
переход через `0x407E60`, без подмены его тела.

Подменены только `IsInACarOrEnteringOne` (`0x601CC0`), FindTaskByType
(`0x600EE0`, проверяется аргумент 1000), IsTypeMelee (`0x73B1C0`), IsAlive
(`0x5E0170`), ScanForEntitiesInRange (`0x5FFA20`) и TestSphereAgainstWorld
(`0x569E20`). Возвращённые task/target native читаются самим attack-фильтром.
Проверяется полный ненулевой EAX in-car query, а не только младший байт.
EXE SHA-256 проверяется общим runner; x87 CW = 0x7F. Fixture и manifest,
содержащий EXE/fixture SHA-256 и ревизию источника, остаются в ignored build.

Сравниваются оба count, оба массива целиком, результат sphere wrapper и
ordered host calls со всеми аргументами. Есть все 128 occupancy masks группы,
все 256 восьмибитных масок фильтра, pool sizes 0/1/29/30/31/64,
разные биты свободного слота, source lengths 0..30, destination count 0/29/30,
melee patterns, alias, дубликаты и непустой хвост за count. World inputs
содержат raw float bits, ±0, quiet/signaling NaN, infinity и subnormal;
sphere wrapper не должен округлять или смещать их.

```powershell
tools/configure_oracles.ps1
cmake --build build/headless --config Release --target ped_list_comparison
ctest --test-dir build/headless -C Release -R ped_list --output-on-failure
```

## Результат проверки

2 226 случаев, 0 расхождений. В каждом проверены оба счётчика, все 60 слотов
двух списков (133 560 сравнений слотов), результат wrapper и ordered calls.
Пойманы 18 из 18 намеренных ошибок: Empty, вместимость, неочищенный хвост,
пересчёт count, включение лидера, car predicate, порядок пула, уменьшающаяся
граница обычного фильтра, null-цель и инверсия attack-фильтра, фиксированная
граница Extract, переполнение назначения, alias, melee predicate, радиус и
vehicles flag сферы, alive predicate и режим scanner. После мутаций исходник
восстановлен и baseline прошёл сравнение.
Полная headless-сборка Release, включая DLL interface check публичных
заголовков, прошла за 29,43 с. Весь CTest — 324 passed, 0 failed,
8 skipped из 332, 23,40 с. Из-за отсутствия converted content пропущены
timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx.

## Не проверено

Unreal и игра, реальный поиск столкновений и сущностей, реализация IsAlive,
поиск задач в intelligence и классификация оружия, преобразование настоящих
ped/pool в portable views, производительность, некорректные count/handles и
фильтрация null в counted prefix. Доказан алгоритм и его границы вызовов,
а не внутренности подменённых сервисов. Решение — ADR 0191.

## Подключение к игре (хост)

Приказ «атаковать» группе игрока (`SaBootstrapPlayerGroup.cpp`): как
`CTaskAllocatorPlayerCommandAttack::ProcessGroup` (0x69D110) → `CTaskAllocatorAttack::ProcessGroup`
(0x69D0C0) → `CTaskAllocatorKillOnFoot::AllocateTasks` (0x69BCA0): `BuildListFromGroup_NoLeader`,
`RemovePedsThatDontListenToPlayer` (лидер — игрок), при немилишном оружии цели —
`ExtractPedsWithGuns` в список «с укрытием». Цель атаки получают участники обоих списков.

Не подключено и почему:

- поиск укрытий (`CFormation::FindCoverPoints`, `DistributeDestinations_CoverPoints`) не
  перенесён: вооружённые атакуют без укрытия (лог один раз);
- `bDoesntListenToPlayerGroupCommands` у последователей-пешеходов не бывает (его ставит только
  0x07CB, у хоста её нет) — сервис отвечает «слушает»;
- `BuildListFromGroup_NotInCar_NoLeader` вызывает только `CPedGroup::PlayerGaveCommand_Gather`,
  на который в EXE нет ссылок; сбор группы идёт через `ComputeResponseGather` без списка;
- `RemovePedsAttackingPedType`/`BuildListOfPedsOfPedType` — виртуальный
  `CTaskAllocatorPlayerCommandAttack::AllocateTasks` (0x69C4D0), только при пересинхронизации
  членов группы; у хоста нет `CPedGroupIntelligence`;
- `IsPositionClearOfCars`, `ScanForPedsInRange` — их вызывающие (размещение педов, сканер)
  в хосте свои.
