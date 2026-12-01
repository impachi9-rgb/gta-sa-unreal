# Физика пешеходов трафика (ветка agent/ambient-ped-physics)

База — `main` `99a94d2`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), дизассемблер
(`tools/exe_disasm.py`); gta-reversed `afbc26d7` — только карта имён. Установка `gta sa glb` только
читалась. Продолжение `car-hits-ped.ru.md` (пункт «Амбиентные педы») и `ped-vehicles.ru.md`.

Новые файлы: `Source/SaGameCore/Private/PedPhysicsPeds.cpp`,
`Source/SaUnreal/Private/SaBootstrapAmbientPeds.cpp`. Изменены: `PedPhysics.h`, `VehiclePhysics.h`,
`PedFall.h`, `PedPhysics*.cpp`, `PedPhysicsInternal.h`, `ObjectPhysics*.cpp/.h`,
`VehiclePhysics{Collision,Peds,Objects}.cpp`, `VehiclePhysicsInternal.h`, `PedFallDamage.cpp`,
`PedFallEvents.cpp`, `tests/ped_vehicles_behavior.cpp`, `tools/prepare_car_ped_pass_oracle.py`,
хост (`SaBootstrapGameMode.*`, `SaBootstrapGameModeStreaming.cpp`, `SaBootstrapCarHitsPed.cpp`,
`SaBootstrapTrafficOccupants.cpp`), `CMakeLists.txt`.

## Несколько педов в мире

В exe каждый пед лежит в списках педов `CRepeatSector` (+4) и имеет свой `m_nScanCode`. В порту
`PedPhysicsWorld` и `VehiclePhysicsWorld` держали ровно одного педа. Теперь:

- `PedPhysicsWorld::PlacePed` — собственный пед мира (id `kPedPhysicsPed` = −2, он же в списке
  движения), `AddPed` — остальные (id `PedPhysicsPedId(слот)`: −17, −18, …; записывается в
  `PedPhysicsState::worldId`), `RemovePed` — `CWorld::Remove`: пед уходит из списков, а записи
  столкновения, `m_pEntityIgnoredCollision`, `m_pContactEntity`, `m_standingOnEntity` остальных
  педов, объектов и машин этого мира перестают его называть (как `CEntity::CleanUpOldReference`).
  Мир хранит адрес состояния педа — оно не должно переезжать, пока пед в мире.
- Списки педов по секторам 16 × 16 (`RepeatSectorPeds`), голова — последний добавленный;
  `PedRemoveAndAdd` — `CPhysical::RemoveAndAdd` (0x542560): пед уходит из всех списков и встаёт в
  голову списков своего `GetBoundRect`, y снаружи, x внутри. Сканкод — у каждого педа свой
  (`PedScanCode`), у мира машин — свой набор.
- Идентификаторы педов отрицательные; −3 занят идентификатором «сама машина» порта машин.
- `PedFallDamage::ped` — кто приземлился; `PedIntelligence::ReceiveLandingDamage` берёт только
  события своего педа. Признак «на клампе играет FALL_FALL» теперь в `PedPhysicsState`
  (был один на мир).

Проходы, которые идут по списку педов сектора:

| Проход | Адрес | Что изменено |
| --- | --- | --- |
| CPhysical::ProcessCollisionSectorList, this — пед | 0x54BA60 | четвёртый список (таблица 0x54CFE0: здания, машины, объекты, педы); пропуск самого себя (0x54BBA7); вне досягаемости пед-сущность перестаёт игнорировать педа (0x54CF6A) |
| CPhysical::ProcessShiftSectorList, this — пед | 0x546670 | список педов между объектами и машинами (0x546CF0); после удара о стену педы пропускаются (0x5467B4: остаются только здания, закреплённые и статичные невзорванные объекты) |
| то же, this — объект | 0x54BA60, 0x546670 | раньше «один пед», теперь каждый пед списка |
| то же, this — машина | 0x54BA60, 0x546670 | каждый пед списка; хвост 0x54C586 вызывает `VehiclePhysicsWorld::pedHit(машина, пед, интенсивность)` для каждого задетого педа (у не-игрока всегда) |

Найдено при сверке: интенсивности столкновения `this` и сущности — локальные переменные
`ProcessCollisionSectorList` (`[esp+0x14]`, `[esp+0x1c]`, −1 на входе, 0x54BACA) и живут весь
обход сектора. Ответ, который одну из них не пишет, оставляет значение прошлой сущности, и оно
попадает в `SetDamagedPieceRecord`. В порту педа и машины они сбрасывались на каждую сущность —
исправлено (`Context::thisIntensity` / `entityIntensity`); без этого три сцены оракула расходились
в `m_fDamageIntensity` педа.

## Пед против педа (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CPed::SpecialEntityPreCollisionStuff, сущность — пед | 0x5E3C30 | общие ветки (игнорируемая сущность 0x5E3C65, флаги bDisableMoveForce / bInfiniteMass / bDisableZ); пед идёт веткой «не объект» 0x5E3DE1: модель не RC, застрявший пед — «неспособен сдвинуться» (ответ одного тела), `bSkipLineCol` не ставится |
| CPed::ProcessEntityCollision, сущность — пед | 0x5E2530 | 0x5E26D3: против педа линии педа выключены (`numLines = 0`, сфера 1, бокс −1..0.95) — пед не «встаёт» на другого педа, сталкиваются только сферы; у обоих одна модель `CTempColModels::ms_colModelPed1`; пед-сущность не опора (0x5E2A6B: опора — только машина или объект), потолок с него не берётся (0x5E2B7C); запись столкновения обоим (0x5E35E3) |
| CPhysical::ApplyCollision, оба с bDisableTurnForce | 0x548AB5 | скорости вдоль нормали и простые массы (множители 10 из начала функции здесь не участвуют). Общая скорость: у `this` с bDisableCollisionForce или bDontApplySpeed — своя (сущность получает силу, 0x5490FE); у такой сущности — её (0x5490F4); у `this` с `bPushOtherPeds` (m_nThirdPedFlags бит 31) — `(4·m₁·v₁ + m₂·v₂) / (4·m₁ + m₂)`, сущность получает силу (0x548B30); иначе — `min(v₂, 0)`: обычный пед другого не двигает, он останавливается об него или идёт за уходящим (0x5490CF). Упругость — среднее, после удара о стену без неё; сущность в безопасной позиции выводится из неё (`UnsetIsInSafePosition`, 0x549246) |
| CPhysical::ApplyFriction, оба с bDisableTurnForce | 0x5459AA | касательные скорости, общая — по массам; лимит трения держит только `this` (exe сравнивает его дважды), сущность получает полное изменение; `ApplyFrictionMoveForce` обоим |
| CPhysical::ApplySoftCollision, оба с bDisableTurnForce | 0x54A8A8 | как ApplyCollision, но «толкает» пед с `m_nPedState == 11` (двойная масса, 0x54A901), сущность получает силу, только если она медленнее общей скорости (0x54ABCF); без `UnsetIsInSafePosition` и без проверки bDontApplySpeed |
| CPhysical::ApplyCollision, статичная сущность не-объект | 0x54895B | пед, как машина: с bDisableCollisionForce — ответ одного тела, иначе снимается bIsStatic |
| CPed::ProcessEntityCollision, урон приземления | 0x5E2DEC | приземление на `m_pEntityIgnoredCollision` (машину, которая сбила педа) не даёт события урона — раньше в порту проверялась только своя машина |

`bPushOtherPeds`: `CPed::ProcessControl` снимает флаг каждый кадр (`m_nThirdPedFlags &= 0x7FFFFFFE`),
ставят его задачи: в exe найдены 0x64ABCA (задача посадки/высадки) и 0x4BDCC1
(`CEventHandler::ComputeVehicleCollisionResponse`). Ни та, ни другая не перенесены, поэтому в игре
никто никого не толкает: CJ упирается в пешехода, пешеход — в CJ. Ядро ветку поддерживает (оракул
ставит флаг там, где работают задачи, — в `CPedIntelligence::Process`).

## Хост

- У каждого `FAmbientPed` (не пассажира машины) — `FAmbientPedPhysics`: `sa::PedPhysicsState`,
  `sa::PedIntelligence`, `sa::PedDamageWorld`, `sa::PedJumpContext` (кламп педа, без пада и данных
  игрока). Создаётся в `SpawnAmbientPed` (`PedPhysicsWorld::AddPed`), удаляется перед удалением
  педа популяцией (`RemovePed`). Здоровье 100, `bDrownsInWater`, `m_nRandomSeed`, первый скан
  событий — до 3 с после создания (0x605300).
- Шаг (`StepAmbientPedPhysics`, из `UpdatePopulation`): пока у `PedIntelligence` нет задачи —
  `PedWander` выбирает точку, курс ставится сразу, анимация ходьбы/стойки как раньше, а сдвиг
  1,25 м/с отдаётся `CPed::UpdatePosition` как корневой сдвиг кадра; дальше
  `PedPhysicsWorld::ProcessFrame` (`CPed::ProcessControl` с `ProcessFirst` и
  `CPedIntelligence::Process`, проходы столкновений и сдвига). Пока задача есть (падение и подъём
  `CTaskComplexFallAndGetUp`, смерть `CTaskComplexDie`, приземление) — блуждание и смена анимаций
  ходьбы не идут, педа двигает сдвиг анимации задачи. Когда задача кончилась, анимация ходьбы
  ставится заново и `PedWander` продолжает от места, где пед встал. Убитый остаётся лежать, пока
  `CPopulation::ManagePed` не уберёт его по расстоянию.
- Машины: `SyncVehiclePed` даёт миру каждой машины `pedWorld`; `pedHit` → `PedHitByVehiclePass`
  → `KillPedWithCar` на нужном педе; сканер `PedProcessFirst` — по владельцу педа (CJ или
  `FindAmbientPedPhysics`). Перед шагом пешеходов машины ещё раз синхронизируются в мир педов
  (`SyncPedVehicles`), после — `ApplyPedVehicles`.
- `PedPassesAfterVehicles`: все педы (CJ и пешеходы), которых машина или другой пед вывели из
  безопасной позиции, проходят проходы ещё раз, проход за проходом по всем
  (`ProcessCollisionPasses(список)`), затем их события приземления.
- Лог: `Ambient ped N (model M): knocked down by traffic|the player's vehicle E (scan|pass; …):
  weapon …, clip …, health a -> b`, `active task 0x…`, `on its feet again … wandering on`,
  `dead at …`; для CJ — `Ped: touched ambient ped N …` и раз в секунду `still against … d m apart`.
- Опции проверки: `-SaTestPedAt=x,y,heading` — один стоящий пешеход первой загруженной модели
  (обычный пед популяции, только не блуждает); `-SaNoAmbientPeds` — популяция не создаёт
  пешеходов (модели всё равно подгружаются).

## Расхождения с exe (осознанные)

- **Порядок шага.** В exe `CWorld::Process` ведёт все движущиеся сущности вместе: `ProcessControl`
  каждой, затем каждый проход по всему списку. В хосте CJ (с объектами), машина игрока, пешеходы
  по одному (у каждого свой `ProcessFrame` целиком) и трафик шагают по очереди, а выведенные из
  безопасной позиции педы добирают проходы после машин. Ядро точный порядок умеет
  (`ProcessControl` + `ProcessCollisionPasses(список)`, так идёт оракул); хост так не делает,
  потому что входы и задачи педов собираются по одному. Пешеходы, добавленные `AddPed`, в
  список движения мира не входят.
- **Ходьба.** Скорость 1,25 м/с от `PedWander`, а не корневое движение клипа (как и раньше);
  теперь её применяет `CPed::UpdatePosition`, поэтому разгон и остановка занимают пару кадров
  (ограничение 0.01·ts), а высота берётся линией педа, не `FindGroundZ + 1`.
- **Препятствия.** Реакции ИИ не перенесены (и по задаче не делались): `CEventVehicleCollision`,
  `CEventPedCollisionWithPed` / `…WithPlayer`, `CEventBuildingCollision`, `CEventObjectCollision`,
  уклонение от машины. Пешеход, которому путь перегородили машина, объект, CJ или другой
  пешеход, идёт в препятствие на месте (раньше проходил насквозь), лёгкие объекты сдвигает.
  `CEventGotKnockedOverByCar`, `CEventDeath` — считаются, ответа нет.
- Без `-SaPed` мира педов нет — пешеходы скользят по пути без физики, как раньше.
- Голова пешехода для воды/дыхания берётся как z + 0.7 (кость не читается). Мёртвое тело
  остаётся обычным педом со столкновением; удаление — только общим правилом популяции.
- Машина, чей слот сущности после удаления заняла другая, остаётся «игнорируемой» у сбитого
  ею педа (так было и у CJ).
- Бой, полиция, мотоцикл и лодка против педа (`unportedPaths`) — не делались.

## Проверено

- Оракул `tools/prepare_car_ped_pass_oracle.py` (`car_ped_pass_executable_comparison`): к 64
  прежним сценам (не изменились: свой поток случайных чисел у новых) добавлены 48 сцен
  `carpass-multi-*` с двумя-тремя педами в списках `CRepeatSector`: `crowd` (идут друг в друга у
  стоящей машины), `ahead` (машина въезжает в группу), `push` (пед с `bPushOtherPeds`), `stack`
  (пед падает на педа), `frozen` (`bDontApplySpeed`), `soft` (застрявший пед бесконечной массы —
  мягкий ответ, в половине сцен `m_nPedState` 11). `CPhysical::RemoveAndAdd` педа в этих сценах
  настоящий по смыслу (перевязка списков), кадр идёт порядком `CWorld::Process`. После кадра
  сверяются побитово все педы, машина после своих проходов, её оси, педы после проходов машины,
  вызовы `KillPedWithCar` с педом и интенсивностью. Последний прогон: **112 сцен, 13 440 кадров
  — 0 расхождений**; 5 760 кадров с несколькими педами, 8 504 записи столкновения пед–пед,
  1 739 вызовов `KillPedWithCar`, ни одной остановки на непортированной ветке.
- Прежние оракулы на изменённом общем коде (те же фикстуры): `ped_physics`, `ped_objects`,
  `objects_move`, `ped_vehicles`, `car_hits_ped`, `ped_fall`, `ped_jump`, `ped_climb`,
  `ped_damage`, `vehicle_physics` — без расхождений.
- `ped_vehicles_behavior` без данных: идущий пед останавливается о стоящего и не двигает его,
  оба записывают друг друга; `RemovePed` — записи забывают педа, путь свободен; пед с
  `bPushOtherPeds` даёт стоящему скорость и выводит его из безопасной позиции; порядок списка
  сектора после `Add` и `RemoveAndAdd`.
- Мутации нового кода против оракула прохода (10 правок, исходники восстановлены): поймано 9 —
  линии педа против педа не выключены, «пед идёт за любым педом» (нет `min(v₂, 0)`), масса
  толкающего ×2 вместо ×4, лимит трения и на втором педе, мягкий ответ без `m_nPedState` 11,
  интенсивности сбрасываются на каждую сущность, обход списка педов с хвоста у машины и у педа,
  `RemoveAndAdd` без перестановки в голову. Не поймано: «после удара о стену педы участвуют в
  сдвиге» (0x5467B4) — в сценах нет педа, который упёрся в стену рядом с другим педом. Ещё две
  правки (без `UnsetIsInSafePosition`, без трения второму педу) не собрались из-за `/WX` и не
  проверялись.
- Ядро собирается (`/W4 /WX`), цель `SaUnreal Win64 Development` собирается.

**Не запускалось** (по правилу пакетной проверки это делает координатор): полный ctest со всеми
оракулами в `build/headless` (его конфигурация перегенерирует все фикстуры), сборка пакета, запуск
игры без окна — то есть лог «машина сбила пешехода трафика, он упал и встал / умер» и «CJ
упирается в пешехода» в игре не получен. Команды для него:

```powershell
build/package-check/Windows/SaUnreal.exe /Game/Maps/WorldStream -RenderOffscreen -d3d11 -ResX=1280 -ResY=720 -windowed -nosound -SaBootstrapSmokeSeconds=20 -SaNoScripts -SaNoAmbientPeds -SaPed "-SaPedAt=2480,-1675,0" -SaVehicle=greenwoo "-SaVehicleAt=2490,-1662,180,14.6" -SaVehiclePushAt=8,0.25 "-SaTestPedAt=2490,-1672,0" "-SaContentRoot=<content>"
# CJ идёт в стоящего пешехода:
... -SaNoScripts -SaNoAmbientPeds -SaPed "-SaPedAt=2490,-1675,0" -SaPedAutoWalk "-SaTestPedAt=2490,-1670,180" ...
```

Скорость толчка 0.25 подбирается: интенсивность выше 12 убивает пешехода (тяжёлая ветка
`KillPedWithCar`), 6..12 — сбивает на 30 HP с подъёмом.

Повтор оракула:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_CAR_HITS_PED_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_CAR_HITS_PED_CONTENT=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release -R "car_hits_ped|car_ped_pass|ped_vehicles" --output-on-failure
```

Отладка сцены с несколькими педами: `--trace S:F` у оракула и `SA_CAR_PASS_TRACE=S:F` у теста
печатают стадии кадра F сцены S.
