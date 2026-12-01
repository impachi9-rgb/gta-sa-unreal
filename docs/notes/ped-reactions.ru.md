# Реакции пешеходов на угрозы (ветка agent/ped-reactions)

База — `main` `eca2ae3`, в ветку подтянут `main` `3f174cc` (ближний бой Codex). Источник истины —
gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), дизассемблер (`tools/exe_disasm.py`); gta-reversed
`afbc26d7` — карта имён. Установка `gta sa glb` только читалась (exe и `content/data/decision`).

Новые файлы: `Source/SaGameCore/Public/PedDecision.h`, `PedReactions.h`,
`Private/PedDecision.cpp`, `PedReactions.cpp`, `PedReactionTasks.cpp`, `PedReactionInternal.h`,
`Source/SaUnreal/Private/SaBootstrapPedReactions.cpp`, `tests/ped_reactions_behavior.cpp`,
`tools/prepare_ped_events_oracle.py`. Изменены: `PedFall.h`, `PedJump.h`, `PedFallEvents.cpp`,
`PedJumpInternal.h`, `PedJumpTasks.cpp`, хост (`SaBootstrapGameMode.h`, `SaBootstrapAmbientPeds.cpp`,
`SaBootstrapGameModeStreaming.cpp`, `SaBootstrapWeapons.cpp`, `SaBootstrapVehicle.cpp`), `CMakeLists.txt`.

## Цепочка в exe

1. **Кто создаёт события.**
   - Выстрел: `CWeapon::FireInstantHit` (0x73FB10) кладёт `CEventGunShot` (конструктор 0x4AC610) и
     `CEventGunShotWhizzedBy` (0x4B1FD0) в глобальную группу; `CWorld::Process` (0x5684A0) в начале
     кадра раздаёт её каждому педу списка движения (`CEventGlobalGroup::AddEventsToPed` 0x4AB9C0) и
     очищает.
   - Прицел: при мышином прицеливании — `CPlayerPed::Compute3rdPersonMouseTarget` (0x60B650, вызов
     из `ProcessPlayerWeapon` 0x686D11, пока игрок целится): линия камеры на дальность прицела оружия
     только против педов; пед под прицелом, который видит игрока
     (`CPedIntelligence::IsInSeeingRange` 0x600C60) и не выполняет `CTaskComplexReactToGunAimedAt`,
     получает `CEventGunAimedAt` (0x4B0700) прямо в свою группу. Второй источник — захват цели
     (`CTaskSimplePlayerOnFoot`, 0x686B9C / `FindNextWeaponLockOnTarget` 0x60E9BA) — не перенесён:
     захвата цели в порту нет.
   - Угроза наезда: `CEventPotentialGetRunOver` (0x4AE1A0) создаёт **машина**, а не сканер педа:
     `CCarCtrl::ScanForPedDanger` (0x42CE40, из `ProcessControl` автомобиля 0x6B2F97, мотоцикла,
     поезда) обходит сектора вокруг машины (44 м у машины игрока, 11 м у остальных) и для каждого
     педа вызывает `CCarCtrl::SlowCarDownForPedsSectorList` (0x425440). Там два места: гудок машины
     игрока в 7 м (0x42594B) и «машина не остановится, а пед на её пути» (0x4259D1).
     `CVehiclePotentialCollisionScanner` (0x603720), на который похоже по имени, создаёт другое
     событие — `CEventPotentialWalkIntoVehicle` (пед сам идёт в машину).
   - `CEventVehicleThreat` (vtable 0x85B298) в exe только клонируется — его никто не создаёт.
2. **`CEventGroup::Add` (0x4AB420)** для события с редактируемым ответом: три
   `ComputeResponseTaskOfType` (0x4B5730: стал бы пед извещать группу / друзей / смотреть на
   источник), затем `ComputeResponseTaskType` (0x4B56C0) — решение decision maker с тремя
   «избегаемыми» задачами; `AffectsPed`; событие без ответа (задача 200) в группу не попадает.
3. **Decision maker.** `CDecisionMakerTypes::MakeDecision` (0x606E70) выбирает таблицу по
   `m_nDecisionMakerType` педа (−2 игрок `m_plyr.ped`, −1 — `m_norm.ped` у педа миссии и `RANDOM.ped`
   у остальных, иначе слот 0..19), индекс события — из `data/decision/PedEvent.txt`
   (`LoadEventIndices` 0x600840). `CDecision::MakeDecision` (0x6040D0) оставляет варианты с
   ненулевой вероятностью для отношения к источнику (`CEventSource::ComputeEventSourceType`
   0x4ABAC0: угроза / друг / игрок / нейтрал по знакомствам `ped.dat`), с разрешённым флагом
   «пешком / в машине» и не из избегаемых; `CDecisionSimple::MakeDecision` (0x6007A0) берёт
   искомую задачу или бросает `rand() / 32767` по накопленным долям. Слоты: 0 GangMbr, 1 Cop,
   2 R_Norm, 3 R_Tough, 4 R_Weak, 5 Fireman, 6 m_empty, 7 Indoors; тип педа — из `pedstats.dat`
   (`CPed::SetPedDefaultDecisionMaker` 0x5E06E0).
4. **`CEventHandler::HandleEvents` (0x4C3F10)**: событие высшего приоритета (выстрел 35, свист 36,
   прицел 50, наезд 51, в воздухе 61, в воде 62, урон 65), `TakesPriorityOver` против текущего
   события истории, `MakeAbortable` активной задачи, `ComputeEventResponseTask` (0x4C3870),
   `RecordCurrentEvent` (0x4BC4B0) и `SetEventResponseTask` (0x4BC600): временное событие (наезд) —
   в слот `TASK_PRIMARY_EVENT_RESPONSE_TEMP`, остальные — в `…_NONTEMP`.
5. **Ответы.** `ComputeShotFiredResponse` 0x4BC710, `ComputeGunAimedAtResponse` 0x4C2840,
   `ComputeVehiclePotentialCollisionResponse` 0x4C0BD0 (не смотрит на задачу decision maker).
6. **Задачи.** `CTaskComplexSmartFleeEntity` (0x65C430) → `CTaskComplexSmartFleePoint` (0x65BD20) →
   `CTaskComplexWander` с vtable 0x86F690 (спринт по пешеходным путям в сторону от угрозы);
   `CTaskComplexReactToGunAimedAt` (0x6971B0); `CTaskComplexEvasiveStep` (0x6532D0),
   `CTaskComplexEvasiveDiveAndGetUp` (0x6536B0).

Что получает обычный прохожий (R_Norm / R_Weak / R_Tough, файлы установки): на выстрел игрока —
только бегство (911; «посмотреть» 300 избегается, присесть 415 для игрока имеет вероятность 0);
на выстрел постороннего — бегство или присесть поровну; на прицел — 601
(`CTaskComplexReactToGunAimedAt`); на наезд — 603 (ответ считает обработчик), у R_Norm с шансом
10/110 — ничего. На свист пули (49) строки нет ни в одном файле случайных педов — событие в группу
не попадает.

## Что перенесено (ядро)

| Часть | Адрес | Как сверено |
| --- | --- | --- |
| `CDecision::MakeDecision`, `CDecisionSimple::MakeDecision` | 0x6040D0, 0x6007A0 | дизассемблер; оракул, 20 000 случаев |
| `CDecisionMakerTypes::MakeDecision` (пед): выбор таблицы и индекса события | 0x606E70 | дизассемблер; оракул, 400 |
| `CDecision::Set` (младший байт вероятности: 1000 → 232), загрузка `.ped`, `PedEvent.txt` | 0x600570, 0x6076B0, 0x600840 | дизассемблер; файлы установки разобраны и сопоставлены вручную |
| `CEventSource::ComputeEventSourceType`, `IsThreatenedBy`, `IsFriendlyWith` | 0x4ABAC0, 0x601C30, 0x601BC0 | дизассемблер |
| `CPedIntelligence::IsInSeeingRange` | 0x600C60 | оракул, 3 000 |
| `CEventGunShot::AffectsPed` (без ветки полицейского) | 0x4B2CD0 | по gta-reversed, по exe не сверено |
| `CEventGunAimedAt::AffectsPed`, `CEventPotentialGetRunOver::AffectsPed` | 0x4B4EE0, 0x4AE2D0 | 0x4AE2D0 — начало в дизассемблере, остальное по gta-reversed |
| приоритеты, время жизни, `GetSourceEntity`, `TakesPriorityOver` выстрела и прицела | 0x4AC710, 0x4B07A0, 0x4AE260, 0x4AC780, 0x4B0810 | приоритеты — дизассемблер; `TakesPriorityOver` — gta-reversed |
| `CEventGroup::Add` для редактируемого ответа | 0x4AB420 | gta-reversed |
| `CCarCtrl::SlowCarDownForPedsSectorList`, часть с событиями (`ScanPedDanger`) | 0x425440 | дизассемблер; оракул, 20 000 (605 гудков, 1 012 «на пути») |
| `CGeneral::GetNodeHeadingFromVector` | 0x53CDC0 | оракул, 2 000 |
| `ComputeVehiclePotentialCollisionResponse` с `CPedGeometryAnalyser::ComputeEntityBoundingBoxCorners / Planes`, `ComputeMoveDirToAvoidEntity` | 0x4C0BD0, 0x5F1FA0, 0x5F1670, 0x5F3730 | дизассемблер; оракул, 12 000 (4 523 с задачей), побитово направление, курс, число `rand()` |
| `ComputeShotFiredResponse`, `ComputeGunAimedAtResponse` | 0x4BC710, 0x4C2840 | дизассемблер (ветки обычного педа) |
| `CEventHandlerHistory`: временное / постоянное / отложенное событие | 0x4BC4B0, 0x4BC580, 0x4B8C20 | gta-reversed |
| `CTaskComplexSmartFleePoint`, `CTaskComplexSmartFleeEntity` | 0x65BD20..0x65C3C0, 0x65C430..0x65C780 | SmartFleePoint — дизассемблер целиком (в gta-reversed не разобрана); SmartFleeEntity — конструктор по exe, остальное gta-reversed |
| `CTaskComplexReactToGunAimedAt` | 0x6971B0.. | gta-reversed |
| `CTaskComplexEvasiveStep`, `CTaskSimpleEvasiveStep`, `CTaskComplexEvasiveDiveAndGetUp`, `CTaskSimpleEvasiveDive` | 0x6532D0.., 0x653160.., 0x6536B0.., 0x653560.. | gta-reversed |
| `CTaskSimpleGoToPoint` (пед-не-игрок), `StandStill`, `Pause`, `AchieveHeading`, `RunAnim` / `RunTimedAnim` (`Cower`, `HandsUp`), `ShakeFist`, `CTaskComplexSequence` | 0x66D710, 0x62F370, 0x48E830, 0x668060, 0x61BAC0 / 0x61BBE0, 0x693BA0 | gta-reversed |

Оракул `tools/prepare_ped_events_oracle.py` (только exe, CMake `-DSA_PED_EVENTS_EXE=<gta_sa.exe>`,
тест `ped_events_executable_comparison`; с пустым путём — SKIP): настоящие функции exe в Unicorn
на разложенных в памяти объектах, `rand()` — генератор CRT с затравкой случая. Последний прогон:
**57 400 случаев — 0 расхождений**. `ped_reactions_behavior` без данных: разбор файлов,
событие → ответ → дерево задач для выстрела, прицела и наезда, отбрасывание повторного события,
конец бегства, возврат к бегству после уклонения.

Найдено при сверке (расхождения gta-reversed с exe):

- `ComputeVehiclePotentialCollisionResponse`: «машина впереди» (0x4C0C44) считается по
  направлению взгляда **педа**, а не машины; порог «за две секунды» — `|2 · скорость · 50|`
  с константой 50, не с шагом таймера.
- `ComputeMoveDirToAvoidEntity` (0x5F3833): перед бампером пед уходит к стороне с **большим**
  расстоянием до плоскости (`a > b ? n1 : n3`), в gta-reversed наоборот.
- `ComputeShotFiredResponse`, задача 415: приседание создаётся, когда у педа **нет** задачи
  приседания (в gta-reversed условие перевёрнуто).
- `ComputeGunAimedAtResponse` смотрит тип только активной задачи; для FleeEntity/FleePoint
  отвечает `CTaskComplexFleeEntity`, для SmartFlee* — `CTaskComplexSmartFleeEntity`.
- `SlowCarDownForPedsSectorList`: полуширина мотоцикла в ветке торможения умножается на 1.6 в
  самой переменной и копится от педа к педу того же вызова (порт умножает один раз на педа).

## Хост

- `LoadPedReactions`: `data/decision/PedEvent.txt`, `data/decision/allowed/*.ped`, `data/ped.dat` из
  контента игрока. Каждому пешеходу трафика — тип decision maker и флаги из его `pedstats`,
  знакомства его типа, дальность зрения 15 м (банды 40 м).
- Выстрел игрока (`FirePedWeapon`) → `CEventGunShot` каждому пешеходу с физикой; прицел
  (`PlayerGunOutputs::computeMouseTarget`) → линия камеры → `CEventGunAimedAt`; перед шагом
  пешеходов — `ScanForPedDanger` для машины `-SaVehicle` и машин трафика.
- Шаг пешехода: после `CPedIntelligence::Process` — анимация движения по `m_nMoveState`, который
  ставит `CTaskSimpleGoToPoint` (стойка / шаг / бег / спринт группы педа), педа двигает корневое
  движение клипа; курс доворачивается к `m_fAimingRotation` со скоростью из `pedstats`
  (умноженной задачей поворота). По окончании бегства блуждание продолжается от узлов и
  направления бегства (`SetDefaultTaskWanderDir` 0x65BE00).
- Лог `LogSaPedReactions`: `gets CEventGunShot`, `answers … with … (task N of decision maker M)`,
  `starts task`, раз в секунду расстояние до игрока, `is done with task`.
- Опция проверки `-SaVehiclePushDriven`: катящаяся от `-SaVehiclePushAt` машина считается машиной
  игрока. Без неё по exe никто не уклоняется: пустая машина — `STATUS_ABANDONED`, стиль вождения 0,
  событие ей не положено.

## Отклонения от exe (осознанные)

- **Блуждание в бегстве** — `PedWander` порта (сокращение `CTaskComplexWander`): узел за узлом
  `CTaskSimpleGoToPoint`; у тупика пед стоит 2.5 с вместо последовательности «стоять, оглянуться,
  почесать голову»; без узлов рядом — стоит 2 с и пробует снова (в exe `CTaskSimpleScratchHead`);
  `ScanForBlockedNodes` и счётчик «застрял» не перенесены.
- **Линия прицела** проверяется против столба радиусом 0.35 м (±1 м по высоте) вокруг педа, а не
  против сфер его колмодели.
- **Движение и поворот** убегающего — упрощение `CPed::SetMoveAnim` и хвоста
  `CalculateNewOrientation` (см. «Хост»).
- **Гудок**: `m_nHornCounter` машины игрока — 1, пока нажат гудок.
- `GetSourceEntity` события наезда (водитель) в истории событий не хранится; источник `CEventDamage`
  в сравнении «тот же, кто целится» не участвует.
- Глобальная группа событий не хранится: хост раздаёт событие педам сразу в момент выстрела
  (в exe — в начале следующего `CWorld::Process`).

## Не перенесено

- Бой ИИ: `CTaskComplexKillPedOnFoot` (вооружённый случайный пед при прицеле игрока, ответы 1000 у
  R_Tough и `RANDOM.ped`), `KillCriminal`, стелс-убийство, `IsKillTaskAppropriate` (0x4BC3E0).
- Банды и группы: `CPedGroups`, `InformGroup`, `InformRespectedFriends` (решения по ним
  принимаются ради `rand()`, действия нет), `CEventGroupEvent`, групповые decision maker (`.grp`).
- Полиция: ветка полицейского в `CEventGunShot::AffectsPed`, `CCrime::ReportCrime`, розыск.
- Речь: `CPed::Say` (крик паники 0x15B только отдаётся в `PedJumpContext::said`), «gun cool»,
  «dodge».
- `CEventGunShotWhizzedBy` (0x4B5120) и приседание `CTaskSimpleDuck` (ответы 415 / 427 / 311):
  ответ считается, задача не создаётся.
- `CEventDamage` как повод бежать или драться (строка 9 decision maker): урон обрабатывается
  прежним кодом (падение, смерть).
- `CEventDeadPed`, `CEventSoundQuiet / Loud`, `CEventSeenPanickedPed` (считается в
  `PedReactionWorld::seenPanickedPedEvents`, ответа нет), `CEventDanger`, `CEventVehicleDamage`,
  `CEventPotentialWalkIntoVehicle` (сканер 0x603720 разобран, не перенесён), злость на игрока
  (0x421050).
- `CTaskComplexFleeEntity` / `FleePoint` / `FleeAnyMeans` (ответ на гудок в 2.5 % случаев и прицел
  по уже бегущему FleeEntity): ответ считается (`NotPorted`), задачи нет.
  `CTaskComplexCarDriveMissionFleeScene`, педы в машинах, выход из машины перед бегством.
- Взгляд на источник (IK `LookAt`), выражения лица, `CInterestingEvents`.
- Усталость после бега (`CTaskSimpleTired`, `FLEE_LKAROUND_01`) — ветка для бега (состояние 6), у
  бегства всегда спринт (7).
- Захват цели игроком и его `CEventGunAimedAt`; реакция самого игрока на наезд (кулак, взгляд).

## Проверено

- Оракул и поведенческий тест — см. выше.
- Ядро собирается (`/W4 /WX`), цель `SaUnreal Win64 Development` собирается.

- Соседние тесты без фикстур после правок общего `HandleEvents` и истории событий:
  `ped_fall_behavior`, `ped_jump_behavior`, `ped_climb_behavior`, `ped_damage_behavior`,
  `ped_water_behavior`, `ped_vehicles_behavior`, `car_hits_ped_behavior` — проходят.
- Без окна (2026-11-15, exe ветки в копии пакета `main` жёсткими ссылками —
  `build/package-check`, `/Game/Maps/WorldStream -RenderOffscreen -d3d11 -nosound -SaNoScripts
  -SaNoAmbientPeds -SaPed -SaClock=12:00 -SaWeather=0`, 22–25 с; пешеход — модель 7, decision maker
  4 (R_Weak)):

| Прогон | Опции | Лог |
| --- | --- | --- |
| Выстрелы в сторону | `-SaPedAt=2490,-1675,0 -SaTestPedAt=2494,-1671,135 -SaWeapons=31:150 -SaWeaponSlot=5 -SaPedAim -SaPedFire` | первый выстрел: `gets CEventGunShot` → `answers CEventGunShot with CTaskComplexSmartFleeEntity (task 911 of decision maker 4)` → `starts task 911 … 5.66 m`; дальше спринт (move state 7, ≈0.12 за шаг) по узлам путей: 4.4 → 7.5 → 12.7 → … → 37.0 м от игрока к концу прогона; следующие 107 событий выстрела обработчик отбрасывает (текущее событие того же типа) |
| Прицел в пешехода | `-SaPedAt=2490,-1675,0 -SaTestPedAt=2483,-1675,-90 -SaWeapons=31:150 -SaWeaponSlot=5 -SaPedAim` | `gets CEventGunAimedAt` → `CTaskComplexReactToGunAimedAt (task 601)`; руки вверх (простейшая задача 413) около 4 с, затем уходит шагом (900, move state 4) от 7.0 до 21.5 м; задача кончается сама |
| Машина «игрока» | `-SaPedAt=2480,-1675,0 -SaVehicle=greenwoo -SaVehicleAt=2490,-1662,180,14.6 -SaVehiclePushAt=8,0.25 -SaVehiclePushDriven -SaTestPedAt=2490,-1672,0` | в кадр толчка: `gets CEventPotentialGetRunOver` → `CTaskComplexEvasiveDiveAndGetUp (task 504)`; нырок (503) уносит педа с 2490.00 на 2483.36 по x, подъём (0xCD), `is done with task 504`, `on its feet again … health 100.0`: машина его не задела; ещё 11 событий наезда за время ответа отброшены |
| Пустая машина | то же без `-SaVehiclePushDriven` | событий нет, пешеход стоит (как в exe: брошенная машина никого не предупреждает) |

**Не проверено:** шаг в сторону (`CTaskComplexEvasiveStep`) и руки вверх / кулак перед машиной в
игре (только тест ядра и оракул выбора); окончание бегства по «60 м от угрозы и от старта» в игре
(прогон короче; в тесте ядра — да); события наезда от машин трафика и гудок; реакции обычных
(не тестового) пешеходов популяции на глаз; картинка (анимации рук вверх, нырка, спринта) не
смотрелась — только лог. Полный ctest, остальные оракулы на exe (`ped_fall`, `car_hits_ped`,
`ped_damage` с фикстурами — общий `HandleEvents` изменён!) и упаковка не запускались — по правилу
пакетной проверки это делает координатор.

Повтор оракула:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_PED_EVENTS_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target ped_reactions_behavior --parallel 4
ctest --test-dir build/headless -C Release -R "ped_reactions|ped_events" --output-on-failure
```
