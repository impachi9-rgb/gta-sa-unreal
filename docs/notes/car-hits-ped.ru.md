# Машина сбивает педа (ветка agent/car-hits-ped)

База — `main` `58ea4b1`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), дизассемблер
(`tools/exe_disasm.py`); gta-reversed `afbc26d7` — только карта имён (`CPed::KillPedWithCar` и
`CCollisionEventScanner::ScanForCollisionEvents` в нём не реверснуты). Установка `gta sa glb` только
читалась. Продолжение `ped-vehicles.ru.md` («Сторона машины»).

Новые файлы: `Source/SaGameCore/Public/CarHitsPed.h`, `Private/CarHitsPed.cpp`,
`Private/VehiclePhysicsPeds.cpp`, `Source/SaUnreal/Private/SaBootstrapCarHitsPed.cpp`,
`tests/car_hits_ped_behavior.cpp`, `tools/prepare_car_hits_ped_oracle.py`,
`tools/prepare_car_ped_pass_oracle.py`. Изменены: `PedDamage.*` (источник урона — машина, поля
анимации события), `PedFall.h` / `PedFallEvents.cpp` (слот физического ответа, ответ на удар
машиной), `PedFallTasks.cpp`, `PedJump*.h/.cpp`, `PedDeath.cpp` (`CTaskComplexFallAndGetUp`,
«застрял под машиной»), `PedPhysics*.cpp/.h` (`m_pEntityIgnoredCollision` педа, вызов
`ProcessFirst`, `ProcessCollisionPasses`), `VehiclePhysics*.cpp/.h` (пед в проходах машины,
`ProcessCollisionPasses`, условие усиления в `ApplyCollisionAlt`), `tests/ped_fall_comparison.cpp`
(строки машины), `tests/ped_vehicles_behavior.cpp` (сцены `carpass`), хост
(`SaBootstrapGameMode.*`, `SaBootstrapVehicle.cpp`, `SaVehicleSession.h`), `CMakeLists.txt` (цели и
опции `SA_CAR_HITS_PED_EXE` / `SA_CAR_HITS_PED_CONTENT`).

## Как это устроено в exe

Педа сбивают из трёх мест, везде через `CPed::KillPedWithCar(машина, интенсивность, false)`:

1. **Сканер событий столкновений** — основной путь, и единственный для свободно стоящего игрока.
   `CPed::ProcessControl` (0x5E91A4) → `CPedIntelligence::ProcessFirst` (0x6073A0) →
   `CCollisionEventScanner::ScanForCollisionEvents` (0x604500) читает запись столкновения
   прошлого кадра (`m_pDamageEntity`, `m_fDamageIntensity`, нормаль удара) — раньше, чем
   `CPhysical::ProcessControl` (0x5E92BA) её сбросит. Ветка машины — 0x60459D.
2. **Собственный проход машины** — хвост `CPhysical::ProcessCollisionSectorList` (0x54C586, this —
   машина, entity — пед) с наибольшей интенсивностью педа за проход. Игрока — только прижатого к
   стене (`bHasHitWall`) машиной быстрее 0.05 за шаг (|v|² > 0.0025). `KillPedWithCar` ставит
   `CCollisionEventScanner::m_bAlreadyHitByCar` (`CPedIntelligence` +0x260), сканер следующего кадра
   такую машину пропускает и флаг снимает (снимает на выходе всегда, 0x6052C4).
3. Проход педа против поезда (0x54C5EA, удвоенная интенсивность) — поездов нет.

`KillPedWithCar` кладёт в группу событий педа `CEventDamage` с уже посчитанным уроном и клипом
падения; на следующем `CPedIntelligence::Process` того же `ProcessControl`
`CEventHandler::ComputeDamageResponse` (0x4C0170) отвечает задачей.

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CCollisionEventScanner::ScanForCollisionEvents, ветка машины | 0x604500, 0x60459D | вход (нет сущности или интенсивность 0 — только сброс флага), `m_bAlreadyHitByCar`; поезд над застрявшим педом (0x6045D8, 15); порог скорости машины \|v\|² > 0.0025 (0x86C920 и 0x86C924 равны); стоящий пед, идущий в машину, бьётся слабее на `нормаль · m_vecAnimMovingShift · масса` (0x60464A); не-игрок — `KillPedWithCar` с исходной интенсивностью (0x6049FB); игрок — интенсивность не больше 20, затем геометрия (0x6046C2): курс машины, центр её габарита, угол на педа против угла `atan2(ширина, длина)`; у торцов считается скорость машины на педа, у бортов — боковая; удар при > 0.1 (0x604900) |
| CPed::KillPedWithCar | 0x5F0360 | целиком: лежащий (`CTaskSimpleFall` 0xCF, `CTaskSimpleDie` 0xD4) только начинает игнорировать машину; задача 0xDA, пед на лодке, свой самолёт/лодка, уклоняющийся — выход; **тяжёлая ветка** (не игрок, интенсивность > 12, 0x5F04E7): 1000 урона, `rand & 3`, тряска пада для машины игрока, сторона удара `CPed::GetLocalDirection`, поезд, задний ход, борт (\|x\| > 0.99 ширины; переезд при \|y\| < 0.85 длины), переезд (`WEAPON_RUNOVERBYCAR`, 0.9 скорости машины) или бросок через капот (выбор по `rand`, высоте педа над машиной и флагу handling IS_BIG; три случая наклона машины, подброс `(rand & 0xFF) · 0.002 + 1.5`), слетающий капот, преступление водителя, клип по таблице 0x5F130C (22..27), blend / speed от скорости машины, `bKnockedUpIntoAir`; **лёгкая ветка** (0x5F0E0D): пороги 3 (придавлен сверху) / 6 / 10 (игрок), 30 урона (150 игроку под поездом), клип 24 + сторона, 0.75 скорости машины, игнорирование машины (игрок — только у стены, под поездом или придавленный); **хвост** (0x5F1132): тормозящий импульс машине `CPhysical::ApplyForce` — половина (мотоцикл — три четверти) скорости сближения, масса не больше 1600 |
| CPhysical::ProcessCollisionSectorList, this — машина, список педов | 0x54BA60 | педы идут последними (таблица 0x54CFE0: здания, машины, объекты, педы); `GetIsTouching`, снятие игнорирования вне досягаемости (0x54CF6A); выключенное / игнорируемое столкновение (только `ProcessEntityCollision`, 0x54CEFC); застрявший пед — ответ одного тела (0x54C94B, пед как стена); иначе ответ двух тел (0x54BD19..0x54C944) с записями урона обеим сторонам; хвост 0x54C586 — `KillPedWithCar` (`VehiclePhysicsWorld::pedHit`) с условием для игрока |
| CPhysical::ProcessShiftSectorList, this — машина, список педов | 0x546670 | порядок 0x546CF0 (объекты, педы, машины, здания); после удара о стену пед пропускается (0x5467A2); нормаль вниз от педа под машиной берётся с z · 0 (0x546978) |
| CVehicle::SpecialEntityPreCollisionStuff для педа | 0x6D6640 | пед, выходящий из этой машины (`bKnockedOffBike`, `m_pVehicle`) — выключено; пед игнорирует машину — игнор и `bSkipLineCol` (0x6D66C9); оба с `bDisableCollisionForce` — выключено; RC-машина проезжает сквозь педов (0x6D697C); застрявший пед — «неспособен сдвинуться» (0x6D69AC) |
| CAutomobile::ProcessEntityCollision против педа | 0x6ACE70 | линии подвески против педа выключены (0x6ACFA2), `bVehicleColProcessed`, `ProcessColModels` кузова с колмоделью педа, записи столкновения обеим сторонам; `bHasHitWall` не ставится |
| CPhysical::ApplyCollision / ApplyFriction, this — машина, entity — пед | 0x548680 (0x5496F6), 0x545980 | ответ — уже перенесённая ветка «вращающееся тело против педа» (множитель 10, `UnsetIsInSafePosition` педа); трения между машиной и педом нет (0x545EE9 возвращает false) |
| CPhysical::ApplyCollisionAlt | 0x545312 | исправлено по exe: после удара о стену усиление ×1.2 снимается не только на скорости (\|v\|² > 0.1), но и против сущности, которая не здание и не закреплена (`bDisableCollisionForce`) — раньше условие было только по скорости (касается и объектов) |
| CEventDamage / CPedDamageResponseCalculator с источником-машиной | 0x4AD830, 0x4B35A0, 0x4B5AC0 | `DamageSource::Vehicle`: ветки «источник — пед» не срабатывают; хаос +1 за удар машины игрока больше 3; поля `m_nAnimGroup`, `m_nAnimID`, `m_fAnimBlend`, `m_fAnimSpeed` события |
| CEventHandler::ComputeDamageResponse | 0x4C0170 | несмертельный удар оружием 0x31 / 0x32 с выбранным клипом (0x4C06D7): `CTaskComplexFallAndGetUp(клип, группа, 500 игроку / 1000 остальным)` как физический ответ; смертельный — `CTaskComplexDie` с клипом события (0x4C07FF), физический ответ снимается (0x4C0B4B) |
| CEventHandler::SetEventResponseTask, CPedIntelligence::GetActivePrimaryTask, CTaskManager | 0x4BC600, 0x4B85B0 | слот `TASK_PRIMARY_PHYSICAL_RESPONSE` (0): в нём живёт падение, текущее событие при этом не записывается |
| CTaskComplexFallAndGetUp | 0x6786C0, 0x678870, 0x67CB70, 0x6787F0 | конструктор, `CTaskSimpleFall` → `CTaskSimpleGetUp`, `MakeAbortable` (арестованный не прерывается; неспешное прерывание ждёт конца падения и обнуляет время лежания); тип 0xD0 |
| CTaskSimpleGetUp::StartAnim | 0x67C770 | 0x67C7CA: машина, которую пед игнорирует (живая — `IsVehiclePointerValid` 0x6E38F0, не мотоцикл, не подтип 2), держит его лежащим, пока их колмодели касаются (`ProcessColModels` раз в 8 кадров по `m_nRandomSeed + кадр`), `bStuckUnderCar`; игрок теряет `ms_fTimeStep` урона `WEAPON_RUNOVERBYCAR` за кадр (× 0.33), остальных убивает 1000 при выключенном управлении игрока; встающий перестаёт игнорировать машину (0x67C995) |
| m_pEntityIgnoredCollision педа | 0x5E3C65, 0x54CF54, 0x54CF36 | пед пропускает сущность, которую игнорирует; вне досягаемости игнорирование снимается; игрок снимает его, когда колмодели больше не касаются |
| CPed::ProcessControl | 0x5E91A4 | место вызова `ProcessFirst` (`PedPhysicsWorld::processFirst`) |

Найдено дизассемблером: `CWorld::bSecondShift` (0xB7CD6C) `CWorld::Process` ставит в 0 перед
первым проходом сдвига (0x56887B) и в 1 перед вторым (0x5688E5) и больше не трогает — со второго
кадра проходы столкновений идут с флагом 1, поэтому ответ одного тела не обрывает обход сектора.
В порту у миров педа и машин свои копии флага (у каждого после первого кадра он тоже 1).

Расхождения с gta-reversed (следую exe): `CEventHandler::ComputeVehicleCollisionResponse` там
читает `m_vecAnimMovingShiftLocal`; сканер exe берёт `m_vecAnimMovingShift` (+0x550). Ветка
сканера для педа, стоящего вдоль борта (0x6048D7), пишет указатель в неиспользуемую ячейку — на
результат не влияет, решает боковая скорость.

## Что не перенесено и почему

- **Ответ не-игрока на `CEventVehicleCollision`** (0x4AC840; сканер поднимает его при медленной
  машине, 0x604ACA): `CEventHandler::ComputeVehicleCollisionResponse` (0x4BD6A0) — шаг в сторону,
  обход машины, `CTaskComplexHitPedWithCar` → `CTaskSimpleKillPedWithCar::ProcessPed` (0x6564A0,
  вариант той же логики, что `KillPedWithCar`; других вызовов у него нет). Это ИИ пешеходов;
  считается в `CarHitEffects::vehicleCollisionEvents`.
- `CEventGotKnockedOverByCar` (0x4B1B60; добавляется сбитому не-игроку, 0x4C0754) — ответ через
  decision maker; считается в `PedIntelligence::knockedOverByCarEvents`. `CEventDeath` — как раньше
  (`ped-damage.ru.md`).
- Остальные ветки сканера: пед (0x604B56), объект (0x604F70, урон от летящего объекта), здание
  (0x605102), прикреплённый к машине пед (0x604925).
- Проход по педу мотоцикла (`CBike::ProcessEntityCollision` 0x6BDEA0) и лодки
  (`CPhysical::ProcessEntityCollision`): считаются в `VehiclePhysicsWorld::unportedPaths`, такие
  машины педа в своём проходе не видят (сканер и проход педа работают). Прицеп
  (множитель масс 0x5487A6), `CVehicle::AddMovingCollisionSpeed`.
- `CPedPlacement::IsPositionClearOfCars` (0x616A40) в `CTaskSimpleGetUp`: `CWorld::TestSphereAgainstWorld`
  по машинам не перенесён, поэтому «чужая» машина, наехавшая на лежащего, не находится — только
  та, что его сбила.
- `CAutomobile::RemoveBonnetInPedCollision` (0x6AA200) и `CAutomobile::VehicleDamage` от педа:
  ядро отдаёт скорость и момент слетевшего капота (`CarHitEffects::bonnet*`), если хост скажет, что
  капот открыт; хост двери не ведёт (`bonnetWouldFly = false`).
- Звуки машины (0x77 переезд, 0x79 лёгкий удар, 0x7A капот), `CPad::StartShake`,
  `CCrime::ReportCrime`, `CInterestingEvents`, `CEventHandler::RegisterKill`,
  `CEventDamage::ProcessDamage` (отрыв частей тела) — в `CarHitEffects` или не вызываются; хост
  проигрывает только реплику боли.
- `bPlayDeadAnimation` (третий аргумент, 0x5F0D62) — всегда false во всех местах вызова.
- **Амбиентные педы.** У них нет физики (позиции из `PedWander`), поэтому машина их не сбивает и не
  объезжает. Что нужно: `PedPhysicsState` + `PedIntelligence` на каждого педа рядом с игроком (ядро
  от педа не зависит), несколько педов в `PedPhysicsWorld` и в `VehiclePhysicsWorld::ped` (сейчас
  один: списки педов сектора, `kPedPhysicsPed`, сканкод), задачи блуждания поверх физики вместо
  `PedWander`, ответ на `CEventVehicleCollision` / `CEventGotKnockedOverByCar` и `CEventDeath`
  (тело, удаление). Подделывать (лежачая поза без физики) не стал.

## Хост

- `PedPhysicsWorld::processFirst` → `ASaBootstrapGameMode::PedProcessFirst`: если запись столкновения
  CJ называет машину (`PedVehicleEntities`), собирается `CarHitVehicle` (скорости из зеркала
  `PedPhysicsVehicle`, матрица сущности, габарит колмодели, флаги handling); после
  `ScanVehicleCollisionEvent` скорости возвращаются в зеркало (`ApplyPedVehicles` отдаёт их машине).
- `SyncVehiclePed` (из `SyncPedVehicles`, перед кадром педа): мир физики каждой машины получает
  `ped` / `pedWorld` (пока CJ пешком), `worldEntity` и `pedHit` → `PedHitByVehiclePass` →
  `KillPedWithCar`.
- `PedPassesAfterVehicles` после шага машины игрока и после трафика: если машина вывела CJ из
  безопасной позиции, его проходы столкновений и сдвига идут ещё раз.
- `SyncPedIgnoredVehicle` даёт `CTaskSimpleGetUp` машину, которую пед игнорирует.
- В лог: `Ped: knocked down by vehicle N (scan|pass; …): weapon …, clip …, health a -> b`.
- `-SaVehiclePushAt=s,v` — проверочная опция: через `s` секунд пустая машина получает скорость
  `v` за шаг вперёд.

Явные отклонения хоста: `rand` — `FMath::Rand`; водитель считается есть у трафика и у машины с
игроком; статус машины — как в `ped-vehicles.ru.md`; порядок «пед раньше машин» тот же (в exe все
проходы идут вперемежку по списку движения), поэтому повторные проходы педа — после машин.

## Проверено

- `car_hits_ped_behavior` без данных: игрок, сбитый сзади машиной 0.3 за шаг (−9.9 HP, клип 26,
  `CTaskComplexFallAndGetUp` 500 мс, 0.75 скорости, машина теряет половину скорости сближения,
  встаёт); пороги (интенсивность 9, ползущая и уезжающая машина — нет удара; слабый игрок умирает);
  не-игрок: переезд (смерть, игнорирование машины, преступление), капот, лёгкий удар (−30 HP,
  1000 мс, `CEventGotKnockedOverByCar`), лежащего не бьёт повторно; удар из прохода машины и флаг
  сканера.
- Оракул `tools/prepare_car_hits_ped_oracle.py` (`car_hits_ped_executable_comparison`; на базе
  оракула падений: настоящие `CPedIntelligence`, `HandleEvents`, менеджер задач, анимации, физика
  педа; машина — блок `CVehicle` с полями, которые читает код, вне списков секторов). Удар задаётся
  записью столкновения перед кадром (настоящий `ScanForCollisionEvents` из `ProcessFirst`) или
  прямым вызовом настоящего `KillPedWithCar` между кадрами. Игрок и не-игрок, стоят / идут / бегут,
  здоровье и броня; машина спереди, сзади, сбоку, у угла; вперёд, назад, боком; 0–1 за шаг; наклон;
  автомобиль, мотоцикл, лодка, поезд; второй удар по лежащему и вставшему. После каждого кадра
  сверяются побитово: пед, группа событий и история, четыре слота задач со всеми полями,
  ассоциации клампа, скорости машины, звуки, реплики, тряска, преступление, скорость капота,
  игнорируемая сущность, флаг сканера, здоровье, броня, событие урона (оружие, сторона, клип,
  blend, speed, ответ). Последний прогон: **400 сцен, 57 135 кадров, 543 736 сравнений — 0
  расхождений**; 369 вызовов `KillPedWithCar`, 218 событий урона (86 лёгких ударов, 114 переездов /
  ударов бортом, 18 бросков через капот, 2 слетевших капота), 9 692 кадра в
  `CTaskComplexFallAndGetUp`, 37 090 — в `CTaskComplexDie`, 134 кадра «под машиной».
- Оракул `tools/prepare_car_ped_pass_oracle.py` (`car_ped_pass_executable_comparison`; на базе
  оракула ped-vehicles: здания карты, настоящий `CAutomobile` из `content/vehicles`, пед с
  настоящими `ProcessControl` / `ProcessCollision` / `ProcessShift`). После кадра педа пед
  ставится в списки педов `CRepeatSector`, и машина делает проходы `CWorld::Process` настоящими
  `CPhysical::ProcessCollision` / `ProcessShift`; `CAutomobile::ProcessControl` не идёт (харнесс
  перед проходами снимает `bHasContacted`, `bIsInSafePosition`, `bHasHitWall` и обнуляет скорости
  трения — так же в тесте); пед, выведенный из безопасной позиции, проходит ещё раз;
  `KillPedWithCar` заменён записью интенсивности. Сцены: машина едет на стоящего / идущего педа,
  мимо него, задним ходом; пед идёт в стоящую машину; игрок и не-игрок; статусы 0 / 3 / 4.
  Последний прогон: **64 сцены, 7 680 кадров — 0 расхождений** (пед после своего кадра, машина
  после проходов, её оси, пед после проходов машины, интенсивности `KillPedWithCar`); 4 679 кадров
  касания машиной, 474 кадра с педом, выведенным из безопасной позиции, 880 вызовов
  `KillPedWithCar`, ни одной остановки на непортированной ветке.
- Мутации первого оракула (16 правок, исходники восстановлены): поймано 15 — доля скорости 0.75,
  порог 12, ширина 0.99, доля торможения, порог сближения 0.1, клип борта, время лежания, период
  проверки «под машиной», наклон силы, доли броска через капот, длина переезда бортом, урон 30,
  игнор у стены, порог скорости сканера. Не поймано: ограничение интенсивности игрока 20
  (0x6046BA) — на исход не влияет, дальше она сравнивается только с порогами ≤ 10.
- Мутации второго оракула (10 правок, исходники восстановлены): поймано 9 — нормаль вниз при
  сдвиге, оба условия хвоста для игрока (стена, скорость машины), застрявший пед как стена,
  условие усиления в `ApplyCollisionAlt`, пропуск педа при сдвиге после стены, отсутствие трения,
  запись столкновения педа, запись урона машины. Не поймано: выключение линий подвески против
  педа — с линиями результат тот же (линии до сфер педа в этих сценах не достают).
- CTest со всеми опциями `SA_*` из `build/headless` main плюс `SA_PED_VEHICLES_*` и
  `SA_CAR_HITS_PED_*`: 112/112, включая оба новых оракула; старые оракулы на изменённом общем
  коде не сдвинулись (`ped_fall`, `ped_jump`, `ped_damage`, `ped_physics`, `ped_objects`,
  `objects_move`, `ped_vehicles`, `vehicle_physics`).
- UE: игровая цель `SaUnreal Win64 Development` собирается. Offscreen (`-RenderOffscreen`,
  `build/package-check` — упаковка main от 14.11 с exe этой ветки; `-SaNoScripts -SaNoPopulation
  -SaPed "-SaPedAt=2490,-1675,0,13" -SaVehicle=greenwoo "-SaVehicleAt=2490,-1662,180,14.6"
  -SaVehiclePushAt=6.5,0.6`): Greenwood катится на CJ, через 0.4 с лог `Ped: knocked down by
  vehicle 4606 (scan; speed 0.011 -0.207, intensity 28.4): weapon 49, clip 24, health 100.1 -> 90.2`,
  активная задача 0xD0, CJ отброшен на 4.4 м и через 3.1 с снова на ногах (задача 0x0); машина
  потеряла половину скорости. Снимок `references/car-hits-cj-packaged.png` (CJ лежит перед
  капотом, полоса здоровья убыла).

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_CAR_HITS_PED_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_CAR_HITS_PED_CONTENT=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release -R "car_hits_ped|car_ped_pass" --output-on-failure
```

Отладка: `python tools/prepare_car_ped_pass_oracle.py <exe> <content> out.txt --trace S:F` печатает
стадии проходов машины кадра F сцены S (и сущности, на которые она отвечает); тест с
`SA_CAR_PASS_TRACE=S:F` печатает те же стадии порта.
