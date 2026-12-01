# CJ в воде: плавучесть, плавание, дыхание и утопление (PedBuoyancy, PedSwim)

Ветка `agent/p4-leftovers`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`);
gta-reversed `afbc26d7` — карта имён. `CWaterLevel` уже перенесён (Codex, `WaterLevel.*`).

## Что перенесено

| Функция exe | Адрес | Где в порту | Как сверено |
| --- | --- | --- | --- |
| `CPed::ProcessBuoyancy` | 0x5E1FA0 | `pedphys::ProcessBuoyancy` (PedBuoyancy.cpp), вызывается из `CPed::ProcessControl` на месте 0x5E910F | дизассемблер, построчно |
| `cBuoyancy::ProcessBuoyancy` / `PreCalcSetup` / `CalcBuoyancyForce`, ветка педа | 0x6C3EF0 / 0x6C2B90 / 0x6C2750 | там же | дизассемблер: погружение `(уровень − z + 1) × 0.526316`, сила `погружение × масса × 1.1 (1.8 у мёртвого) × 0.008 × ts`, срез при `m·vz > 4·сила` |
| `CEventInWater` (тип 0x42, приоритет 62, непостоянное), `AffectsPed`, `TakesPriorityOver` (ускорение > 1 бьёт урон) | 0x4B1450 | `PedIntelligence` (PedFallEvents.cpp) | gta-reversed |
| `CEventHandler::ComputeInWaterResponse` → `CTaskComplexInWater` в `TASK_PRIMARY_EVENT_RESPONSE_NONTEMP` | 0x4BA1E0 | `PedIntelligence::RespondToWater` | gta-reversed |
| `CTaskComplexInWater::CreateFirstSubTask` / `CreateNextSubTask` (выход: `CTaskSimpleClimb` с `PULLUP`/`GRAB`) | 0x635200 / 0x635110 | PedSwim.cpp | gta-reversed |
| `CTaskSimpleSwim`: `ProcessPed`, `ProcessControlInput` (игрок, мышь как на PC), `ProcessSwimAnims`, `MakeAbortable` | 0x68B1C0, 0x688A90, 0x6899F0, 0x68B100 | PedSwim.cpp | gta-reversed; тип задачи 0x518, `CTaskComplexInWater` 0x10C, `SWIM_STOP_TIME` 15, угол нырка −35° — из exe |
| `CTaskSimpleSwim::ProcessSwimmingResistance` | 0x68A1D0 | `sa::ProcessSwimmingResistance` (PedSwim.cpp, PedJump.h) | оракул `ped_swim`, побитово |
| `CPlayerPed::HandlePlayerBreath` и восполнение в `CPlayerPed::ProcessControl` | 0x60A8D0, 0x60EA90 | `HandlePlayerBreath`, начало `PedPhysicsWorld::ProcessControl` | `HandlePlayerBreath` с `GetFatAndMuscleModifier(8)` — оракул `ped_swim`; восполнение — дизассемблер |
| `CWeapon::GenerateDamageEvent(this, this, WEAPON_DROWNING, …)` | 0x73A530 | `PedIntelligence::ReceiveWaterEvents` | урон — оракул `ped_damage` (источник «сам пед») |
| `CTaskSimpleDrown` | 0x62FEC0 / 0x639900 | PedDeath.cpp | gta-reversed |
| `CStats::GetFatAndMuscleModifier` — лёгкие и здоровье | 0x559DE4, 0x559E05 | `AirInLungModifier`, `MaxHealthModifier` | дизассемблер |
| `CPad::WeaponJustDown` (нырок: огонь = кружок в раскладке PC 0/1) | 0x540250 | `PadInput::WeaponJustDown` | дизассемблер |
| `CPed::UpdatePosition`, не стоящий пед с задачей плавания: матрица берёт курс | 0x5E1B2D | PedPhysicsControl.cpp | дизассемблер |

Связанное, перенесённое в других заметках: камера у плывущего педа (`CCam::Process_FollowPed`
0x522EA9, 0x5239B7, FollowCameraFollowPed.cpp и FollowCameraLook.cpp 0x520C92), погружение камеры
`CWeather::UnderWaterness` (`WaterLevel::CalculateSubmersion`), подводные цвета таймцикла и туман
(TimeCycle.cpp, WaterRender.cpp, water.ru.md), рост `STAT_LUNG_CAPACITY` (`Stats::UpdateStatsWhenSwimming`).

## Как это работает (по exe)

- `ProcessBuoyancy` идёт в каждом кадре `CPed::ProcessControl` после сброса флагов (флаг
  «в воде» сбрасывается и ставится заново). Вода найдена и пед погружён → `bTouchingWater`,
  `bSubmergedInWater`, сила вверх. «Глубоко» — `ts·0.008 < сила/масса` или `z + 0.6 < уровень`:
  пед не стоит, `bIsDrowning`; у игрока без задачи плавания (и не лезущего) —
  `CEventInWater(сила / (ts·масса·0.008))`; с задачей — `m_fSwimStopTime = 0`; иначе скорость
  гасится `pow(0.9, ts)` (double 0.9 из 0x86C308). Мелко: стоящий с задачей плавания копит
  `m_fSwimStopTime += ts` (больше 15 — плавание кончается, CJ идёт); голова (0.1 м вдоль кости
  головы) ниже уровня — дыхание убывает.
- Событие в воде (62) бьёт «в воздухе» (61): `CTaskSimpleInAir` соглашается прерваться, потому что
  `bIsDrowning` уже стоит; `CTaskSimpleFall` соглашается на 0x42.
- Плавание игрока: поворот — к направлению камеры (PC, мышь), шаг стика — `m_fMoveBlendRatio`,
  спринт (Space) — кроль, `SWIM_SPRINTING`; огонь (ЛКМ) — нырок, под водой камера задаёт
  наклон, спринт — гребок; прыжок (Shift) — `SWIM_BACK_TO_SURFACE`: SWIM_JUMPOUT, импульс
  вверх 8/масса и `TestForClimb`; найден край — `CTaskSimpleClimb` (выход на сушу).
- Дыхание: 1000 при статах 0 (`(0 + 0)·0.0005·3000 + 1000`). Под водой убывает на `ts·множитель`
  (при гребке `скорость·вес клипа + 1`), над водой восполняется `2·ts`. На нуле — урон
  `_ftol(ts·множитель·3)` от самого себя: ×0.33 (игрок) и ×0.1 (свой источник в своей группе),
  около 0.1–0.2 HP за кадр; смертельный — `CTaskComplexDie` → `CTaskSimpleDrown` (DROWN).

## Явные отличия порта от exe

- Плавание NPC (`ProcessControlAI`, утопление NPC под водой, `CTaskSimpleRunAnim` для тех, кто не
  плавает) не перенесено: в порту один игрок.
- Эффекты и звуки (`ProcessEffects`: рябь, след, брызги, пузыри; `TriggerWaterSplash`; вздох при
  половине воздуха; всплеск у `AddSplashParticles`), `CStats::UpdateStatsWhenSwimming`,
  `STAT_TIMES_DROWNED` — хост или не перенесено (`PedPhysicsWorld::waterSplash` сообщает о всплеске).
- `ApplyRollAndPitch`: хост поворачивает отрисованную матрицу на `m_fTurningRotationY` и
  `m_fRotationX`; поворот торса (`CPedIK::RotateTorso`) не перенесён.
- Лодки: проверка `m_pContactEntity`-лодки и линии на 3 м вниз по машинам — машин нет (хук для P5).
- Блок «swim» резидентный (`CStreaming` нет): ссылка на блок берётся сразу.
- Восполнение дыхания в `CPlayerPed::ProcessControl` порт делает только при заданной воде
  (без воды дыхание и так полное).
- `CEventDamage::ComputeAnim` для утопления (оружие «ближнего боя»): порт зовёт только
  `MakeAbortable(URGENT)` активной задачи — анимация удара под водой не играется (плавание
  всё равно отказывается прерваться для несмертельного урона).
- Побитово в Unicorn сверены только `ProcessSwimmingResistance` и `HandlePlayerBreath` (оракул
  `ped_swim`). `ProcessControlInput`, `ProcessSwimAnims`, `ProcessPed` и `CPed::ProcessBuoyancy`
  (с `cBuoyancy`, событием и поиском лодки) сверены с gta-reversed и дизассемблером, но не в Unicorn:
  им нужен пед с задачами, анимациями, падом и камерой (основа — оракулы прыжка и падения).

## Сопротивление воды по exe (0x68A1D0) и что исправлено

Сверка с дизассемблером и оракулом нашла в прежнем порте (по gta-reversed) отличия, теперь исправленные:

- нарастание `m_fStateChanger` — `ts · 0.002` (0x8708E0), а не `ts · 0.02 / 10` (другое округление);
- наклон при всплытии — `rx · 1.2732395` (0x870950) `· (0.55 − 0.2) · 0.75 + 0.2`, а не `rx · 4 / π`;
- под водой `fcos`/`fsin` остаются на стеке x87: `cos · forward` округляется один раз, потом `· ly`;
  проверка «голова над водой» при отрицательном наклоне — `pz − sin` с одним округлением;
- `pow(0.9, ts)` остаётся double: `1 − pow` и `pow · скорость` округляются один раз;
- точка запроса уровня воды — впереди по x, y, но на высоте педа (`pz`, не `pz + ts·vz`);
- состояния вне 0..5 (ветка `default` switch) не выходят: сдвига нет, скорость всё равно гасится;
- сравнения с NaN — как у `fcomp` (ветки, куда NaN уходит в exe).

Поправки частоты кадров (`HighFpsFixes swimmingMovement`, `swimPitchRate`) остались как были и
действуют только при `rate.scaled`; без него порт совпадает с exe бит в бит.

## Проверка

- `ped_swim_executable_comparison` (`SA_SWIM_EXE`, `tools/prepare_ped_swim_oracle.py`, 20000 случаев
  сопротивления и 5000 дыхания): все состояния плавания, наклоны у ±45°, `m_fStateChanger` у порогов
  0.001/0.025/0.05 и отрицательный, вода есть/нет, глубина ниже −69, флаги `ApplyMoveForce`,
  случайные матрицы, наличие и времена ассоциаций; сравниваются состояние, наклон, `m_fStateChanger`,
  позиция, скорость и точки запроса `GetWaterLevel`; дыхание — воздух, флаг +0x34 и урон утопления.
  Проверка оракула поломками: 9 намеренных искажений порта (прежние формулы `ts·0.02/10`, `rx·4/π`,
  округлённый `cos`, `pz − sin` во float, `pow` во float, порог 0.785 вместо 0x859AB0, точка запроса
  с `ts·vz`, условие восполнения `>=`, утопление без `bDrownsInWater`) — пойманы все 9; `rx·4/π`
  отличается лишь в одном случае из 20000.
- Сценарий `swim-dive` (logic, nogpu, не запускался): CJ над морем у Санта-Марии, падение в воду,
  нырок (ЛКМ) и гребок (пробел) под водой; хост пишет `Swim: state A -> B at z …, breath …` на каждой
  смене состояния. Точка `-SaPedAt=350,-2300` выбрана по карте, не проверена в игре.

- `ped_water_behavior` (синтетические вода на 10 м и дно): падение в глубокую воду →
  `CEventInWater` → `CTaskComplexInWater > CTaskSimpleSwim`, пед держится у поверхности, воздух
  полный; нырок и спуск (камера вниз, спринт) — воздух кончается, урон утопления, смерть
  `CTaskSimpleDrown`, последний урон — WEAPON_DROWNING; мелководье — плавания нет, пед стоит;
  суша — ни события, ни задачи. Блок «swim» — группа 71.
- Урон утопления (источник — сам пед) — в оракуле `ped_damage` (см. ped-damage.ru.md).
- Оракулы физики, прыжка, падения проходят без изменений (воды в них нет).
