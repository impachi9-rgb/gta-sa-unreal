# Сброс седока с байка (баг 123)

Ветка `agent/wave3-load-climb-bike`. Источник истины — gta_sa.exe 1.0 US (MCP `sa-exe`);
gta-reversed — карта имён (там, где он расходится с exe, — ниже).

Файлы: `Source/SaGameCore/Public/KnockOffBike.h`, `Private/KnockOffBike.cpp`,
`tests/knock_off_bike_comparison.cpp`, `tools/prepare_knock_off_bike_oracle.py`,
`tools/knock_off_bike_mutations.json`; хост — `Source/SaUnreal/Private/SaBootstrapKnockOffBike.cpp`,
`SaVehicleDamage.cpp` (колбэк урона байка), `SaBootstrapBikeRider.cpp`, `SaBootstrapVehicle.cpp`
(`SetPlayerKnockedOffBike`).

## Что перенесено

| Функция | Адрес | Порт |
| --- | --- | --- |
| `CBike::VehicleDamage` | 0x6B8EC0 | `BikeVehicleDamage`: порог `m_fDamageIntensity ≥ 1` и `bCanBeDamaged`, половина у игрока при прогрессе 100 %, снятие с подножки (> 20), запись повредившего (`m_nLastWeaponDamageType = 0x31`), `bCollisionProof`, приземление на здание (нормаль · up > 0.6), урон здоровью `(d − 25) · collisionDamageMultiplier` с множителями игрока/`bTakeLessDamage`/машины игрока, предел 1 здоровья, розыск полицейскому байку, реплика водителя, флаг горения 0x40 и `m_fBurningTimer = 0` ниже 250 |
| вызов из `CBike::ProcessControl` | 0x6B9A95 | `BikePhysicsControl.cpp` через `VehiclePhysicsWorld::vehicleDamage` (тот же колбэк, что у `CAutomobile`) — до проверки «байк опрокинут» и физики, как в exe |
| `CBike::DamageKnockOffRider` | 0x6B5A10 | `DamageKnockOffRider`: сила `I / m · 800`, навык, `CantBeKnockedOffBike` (биты 27–28 `+0x474`), задача `TASK_SIMPLE_BE_HIT` (кроме копов), веса осей (Sanchez, квадроцикл), лестницы игрока, пороги 75 / 20, два события (водитель и пассажир) с направлением `GetLocalDirection(−n.xy)` водителя |
| `CPed::GetLocalDirection` | 0x5DEF60 | `PedLocalDirection` (fpatan без округления до float, см. ниже) |
| события `CBike::ProcessRiderAnims` | 0x6B744F, 0x6B7642 | `RiderAnimsKnockOffEvent`: тип 0x36, направление 2, удар (0, 0, 1), урон 0 |
| `CEventKnockOffBike` (конструктор) | 0x4AFCF0 | `KnockOffBikeEvent`, раскладка полей в комментариях |
| `CEventKnockOffBike::AffectsPed` | 0x4AFEE0 | `KnockOffBikeAffectsPed` |
| `CEventKnockOffBike::SetPedSafePosition` | 0x4B4AC0 | `SetKnockOffPedSafePosition` с проверками мира через `KnockOffBikeWorld` |
| `CEventKnockOffBike::CalcForcesAndAnims` | 0x4B0020 | `KnockOffBikeForcesAndAnims`, все типы |
| `CEventHandler::ComputeKnockOffBikeResponse` | 0x4B9FF0 | `ComputeKnockOffBikeResponseTask` (выбор задачи) + `PedIntelligence::StartKnockOffBikeResponse` (запись события 8, приоритет 70, слот NONTEMP); урон WEAPON_FALL по торсу (`+0x28`) — хост через `DamageAffectsPed`/`ComputeDamageResponse` |
| `CEventKnockOffBike::SetPedOutCar` | 0x4AFF60 | хост `SetPlayerKnockedOffBike`: `CTaskSimpleCarSetPedOut` с `bKnockedOffBike` (байк брошен, подножка при малой скорости — `LeaveBike`), `RemoveCarSitAnim` |
| `CPed::GetBikeRidingSkill` | 0x5DF510 | `PlayerBikeRidingSkill`: `STAT_BIKE_SKILL / 1000`, не больше 1 |
| `CPhysical::TestCollision` | 0x54DEC0 | вынесен в публичный `TestPedCollision` (был внутри `PedJumpSimple.cpp`) |

Ход у игрока (хост, `StepBikeRider`): до шага байка `ASaVehicle::BikeDriver/BikeWorld`
заполняются из педа и статистики, колбэк урона байка зовёт `BikeVehicleDamage` и запоминает
событие; после `ProcessRiderAnims` `ApplyBikeKnockOff` отвечает на событие: `AffectsPed` → урон →
наклон байка 0 и посадка на матрицу байка → `SetPedSafePosition` (столкновение педа —
`TestPedCollision`, луч — `CollisionWorld::GetIsLineOfSightClear` по зданиям и объектам) →
`SetPedOutCar` → `CalcForcesAndAnims` → `CTaskComplexFallAndGetUp(anim, 0, time)` (или
`InAirAndLand`/`Die`) в `PedIntelligence`. Дальше пед лежит и встаёт задачами падения порта.

Навык езды раньше хост брал по умолчанию 1.0 (максимум) и для `ProcessRiderAnims`; теперь оба
читают `STAT_BIKE_SKILL`, как exe. С навыком 0 порог угловой скорости в `ProcessRiderAnims`
вдвое ниже прежнего.

## Расхождения с gta-reversed (следую exe)

- `AffectsPed` (0x4AFEE0): `bHasBeenRendered` не проверяется; `CantBeKnockedOffBike == NEVER`
  без `m_forceKnockOff` — не действует.
- Поля события: `+0x28` — урон WEAPON_FALL ответа (у gta-reversed `field_28`), `+0x2C` — время на
  земле для `CTaskComplexFallAndGetUp`.
- Задача ответа — `m_EventResponseTask` (+0x24), не физический ответ.

## Точность x87

- `fpatan` (курс байка, `GetLocalDirection`) управление точностью PC=24 не округляет: угол точен
  до следующего `fadd/fsub`. Первая версия порта округляла его до float — оракул поймал 266 из
  4000 случаев с перевёрнутым байком (`курс + π`).

## Явные отличия порта от exe

- Событие отвечается сразу после шага байка, а не в следующем `HandleEvents` интеллекта педа (в
  exe — тот же кадр или следующий, в зависимости от порядка списков). Из двух событий шага
  берётся событие `ProcessRiderAnims` (оно добавлено позже, `GetHighestPriorityEvent` при равном
  приоритете 70 берёт последнее).
- `CPed::PositionPedOutOfCollision` (0x5E0820) не перенесён: если все четыре проверки места
  не прошли, хост возвращает «нет места», и седок остаётся на байке (так exe поступает, когда
  функция не находит места). Лог: `no safe position ... PositionPedOutOfCollision is not ported`.
- Не перенесено и пишется в лог один раз: горящий байк (`CBike::BlowUpCar`, таймер горения),
  розыск, реплика водителя (`CPed::Say(0x42)`), `CInterestingEvents::Add`, группы педов
  (`CPedGroups`, ответ ведомых), `CEventDraggedOutCar` (у портированных событий `m_ped` пуст).
- Только игрок: NPC на байках в порте пока не ездят своими седоками.
- `-SaNoKnockOffBike` отключает сброс (для других проверок байка); по умолчанию сброс включён.
- Пассажир не передаётся (у игрока его нет).

## Почему сценарий `bike-knock-off` не сбрасывал седока (исправлено)

Колбэк `vehicleDamage` байка (`BikeVehicleDamage`) ставился внутри `ASaVehicle::InitDamage`, а её
хост зовёт только для `CAutomobile`. У байка колбэк оставался пустым, а `bCanBeDamaged`
(`m_nVehicleFlags`, ставится в конструкторе `CVehicle` 0x6D5FBC для любого транспорта) — снятым:
`CBike::VehicleDamage` не работал вовсе, байк не получал урона, и удар не сбрасывал седока. В
сценарии BMX на 0.5 за шаг ломал деревянный забор `DYN_F_R_WOOD_1b` (объект 3054, урон 46.9) и
вставал у стены дома CJ (2490, −1687) с здоровьем 1000. Теперь у байка своя `InitBikeDamage`
(флаг и колбэк), общий `DamageWorld` вынесен в `InitDamageWorld`.

## Проверка

- Оракул `prepare_knock_off_bike_oracle.py` (Unicorn, настоящие функции exe):
  `CBike::VehicleDamage` с `DamageKnockOffRider` внутри — 6000 случаев (896 событий),
  `CalcForcesAndAnims` — 4000, `SetPedSafePosition` — 4000 (с последовательностями ответов
  проверок мира и позициями, в которых exe их задаёт), `GetLocalDirection` — 4000. Итого
  210913/210913 проверок побитно (`knock_off_bike_executable_comparison`,
  `-DSA_KNOCK_OFF_BIKE_EXE=<gta_sa.exe>`).
- Мутации (`tools/knock_off_bike_mutations.json`): 17 из 17 пойманы.
- Поведенческие проверки (`knock_off_bike_behavior`): событие `ProcessRiderAnims`, выбор задачи
  ответа (живой/мёртвый/тип FALL/NONE), `AffectsPed`.
- За кадром (ветка `agent/knock-hud-flash`, сценарий `bike-knock-off`): BMX на 0.5 за шаг на юг
  от (2490, −1662) бьёт забор `DYN_F_R_WOOD_1b`: `Bike bmx: collision 46.9 takes 32.9, health
  1000.0 -> 967.1`, `Knock off bike (collision): type 0x31, direction 0, damage 8.96`, задача
  падения, байк брошен (`STATUS_ABANDONED`, подножка). Сила `46.9 / 100 · 800 · (1 − 0 · 0.6)` =
  375 > 75.
- Не проверялось: сброс при крене (`ProcessRiderAnims`) за кадром, кадром оригинала тот же удар не
  сверялся, выбор задачи против exe (ветки групп не перенесены), `SetPedOutCar` хоста.
