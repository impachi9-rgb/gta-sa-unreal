# Смерть прохожих, кровь, лужа и тело (ошибки 27, 36, 50)

Ветка `claude/kill-peds-e984e6`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), Ghidra
(`sa-exe`); gta-reversed — только карта имён.

Файлы: `Source/SaGameCore/Public/Blood.h`, `Private/Blood.cpp`, `FxSystem_c::AddParticle` в `Fx.cpp`;
`Source/SaUnreal/Private/SaBootstrapBlood.cpp`, вставки в `SaBootstrapExplosions.cpp` (система
`prt_blood`, материал пятна), `SaBootstrapWeapons.cpp` (кровь пули), `SaBootstrapFight.cpp` (кровь удара),
`SaBootstrapAmbientPeds.cpp` (смерть → лужа), `SaBootstrapFx.cpp` (чтение PNG вынесено в функцию);
`tests/blood_behavior.cpp`, `tests/blood_comparison.cpp`, `tools/prepare_blood_oracle.py`,
`tests/mutations/blood.json`, `cmake/Blood.cmake`.

## Почему прохожие не умирали (ошибка 27)

Воспроизведено офскрин на настоящих прохожих (`shoot-passer-by`, `punch-passer-by` до исправления):
здоровье доходит до 0 («Fight: … health 1.0 -> 0.0, death»), но `CTaskComplexDie` не начинается —
пед продолжает бежать (`CTaskComplexSmartFleeEntity`) или драться (`CTaskComplexKillPedOnFoot`).
Причина — `PedIntelligence::HandleEvents` порта: новое событие того же типа, что текущее, отбрасывалось
всегда. В exe (`CEventHandler::HandleEvents` 0x4C3F10) оно отбрасывается, только если текущее
событие не допускает прерывания таким же (`CEvent` vtable +0x3C): у `CEventDamage` (0x4AD940),
`CEventGunShot` (0x4AC700) и `CEventGunShotWhizzedBy` (0x4B2050) — истина, у `CEvent` по умолчанию
(0x4AC000: `CEventDeadPed`, `CEventPotentialWalkIntoVehicle`, `CEventGunAimedAt`, `CEventInAir`,
`CEventSeenPanickedPed`, `CEventDanger`) — ложь. Прохожий, уже ответивший на первый урон (бегство,
драка), получал «текущее событие = урон», и все следующие, включая смертельный, пропадали. Тестовый
пед `shoot-ped` умирал с первого же смертельного попадания, поэтому сценарий этого не ловил.
Исправлено в `PedFallEvents.cpp` (`CanBeInterruptedBySameEvent`); для типов, чьи vtable не прочитаны
(в воде, угроза машиной, наезд, звуки), оставлено поведение `CEvent` (ложь).

## Как это устроено в exe

- `Fx_c::AddBlood(point, direction, count, brightness)` (0x49EB00): при `CLocalisation::Blood` и камере
  ближе 25 м (квадрат расстояния ≤ 625) — `count` частиц системы `prt_blood`
  (`Fx_c::m_fxSysBlood`, создана в `Fx_c::InitStaticSystems` 0x49E660 как
  `CreateFxSystem("prt_blood", 0, nullptr, true)` и никогда не играет). На частицу: размер
  `rand%10000·0.0001·0.3 + 0.7`, скорость `direction·1.5 + (2r − 1)` по каждой оси (три `rand`),
  множители `FxPrtMult_c(0.5, 0, 0, 1, size, 0, 0.8)`, `AddParticle(point, v, 0, mult, −1, brightness,
  0.6, false)`. Затем точка пятна: `point + direction·0.5`, x и y ± 0.1 (`rand`), z + 1;
  счётчик `m_nBloodPoolsCount` (+0x50) растёт, и при `count & 7 == 5` — постоянное пятно 0.1 м на
  `2000 + (rand & 0xFFF)` мс, при `== 2` — 0.2 м на `8000 + (rand & 0xFFF)` мс
  (`AddPermanentShadow(1, gpBloodPoolTex, …, 255, 200, 0, 0, 4.0, life, 1.0)`).
- `FxSystem_c::AddParticle` (0x4AA440): `rand & 0xFFFF` в проценты против качества эффектов (на высоком
  качестве ничего не отбрасывается, но `rand` берётся всегда); множитель света
  `brightness < lightMult ? 1 − lightMult + brightness : 1`; каждому включённому эмиттеру —
  `FxEmitter_c::AddParticle` (0x4A3EA0): эмиссия в момент 0 с шагом 0, матрица в точке (умноженная на
  родительскую матрицу системы, не на её локальную), сверху матрица эмиттера, `CreateParticle` со
  скоростью вызывающего; `rotZ ≥ 0` записывается в частицу как `ftol(rotZ·0.5)`.
- Кто зовёт `AddBlood`: `CWeapon::DoBulletImpact` (0x73BADE) — в точку попадания по нормали, 8 частиц
  (4 при `incrementalHit`), в голову 16 (32 мёртвому); только если `GenerateDamageEvent` вернул
  истину. `CTaskSimpleFight::FightHitPed` (0x61CF90..0x61D068) — шанс `100 − health` (у колющих
  всегда), направление к нападающему (нормированное), 8 частиц; колющие (наборы 8..12) по живому —
  16 частиц и направление ×1.5; по мёртвому направление (0, 0, 2). Ещё смертельное падение
  (`CEventHandler::ComputeDamageResponse` 0x4C0855, 10 вызовов), кровоточащий пед
  (`CPed::PreRenderAfterTest` 0x5E71A9), `CBulletInfo::Update` и два места машин — не перенесены.
- `CTaskSimpleDead::ProcessPed` (0x630600, кровь с 0x630932): через 2 с после смерти, если пед не
  утонул: на первом кадре после двух секунд — `CWaterLevel::GetWaterLevelNoWaves`, под водой лужи нет;
  затем 5 с лужа растёт (`StoreStaticShadow` с осями `t·0.00015`, t — мс после двух секунд), потом
  постоянное пятно 0.75000006 м на 40 с. `CPed::DeadPedMakesTyresBloody` и кровавые шины машин из
  сканера педа — не перенесены.
- `CShadows::AddPermanentShadow` (0x706F60): 48 слотов по 0x38; первый свободный; если все заняты —
  старейший (беззнаковое время создания) из тех, у кого обе оси короче 0.5 м (квадрат < 0.25);
  иначе ничего.
- `CShadows::UpdatePermanentShadows` (0x70C950, `CGame::Process`): отжившее освобождается; в последней
  четверти жизни (`elapsed ≥ (life·3)>>2`) интенсивность и цвет × `1 − (elapsed − 3/4) / (life>>2)`;
  `StoreStaticShadow(..., 4.0, 1.0, 40.0, false, 0)`; если он вернул ложь — пятно освобождается
  (кроме типа 8). Ветка бензиновых следов (типы 4..8, `CFireManager::StartFire`) не перенесена — порт
  таких пятен не создаёт.
- `CShadows::StoreStaticShadow` (0x70BA00): дальше `drawDistance` по 2D от камеры — «истина» без
  записи; от 0.75 дистанции цвет и интенсивность гаснут `1 − (d − 0.75D)·(4/D)`. Слот ищется по id
  (адрес источника) среди занятых; тот же источник в пределах `upDistance` по x и y или в пределах
  5 см по x/y, 2 м по z и с теми же осями — обновляется только вид и время; иначе полигоны строятся
  заново в том же слоте. Новый — в первый свободный; свободных нет — «истина». Ложь — только когда
  `GeneratePolysForStaticShadow` не нашёл под тенью полигонов.
- `CShadows::UpdateStaticShadows` (0x707F40, после отрисовки кадра): не записанное с прошлого вызова
  освобождается (временное — через 5 с после последней записи).
- `CShadows::RenderStaticShadows` (0x708300): тип 1 рисуется с `SRCALPHA / INVSRCALPHA`, цвет —
  `AffectColourWithLighting(r, g, b)` с освещённостью полигона, альфа из интенсивности; вершины на
  6 см (0x859934) выше полигонов.

- Тело (ошибка 50: живой прохожий застрял, стоя на трупе): `CTaskSimpleDead::ProcessPed` на первом
  кадре ставит `PEDSTATE_DEAD` и здоровье 0 и снимает `bUsesCollision` (+0x1C бит 0, 0x6306FF), если
  тело не утонуло, не стоит на машине или объекте (`m_pStandingOnEntity`) и не цель игрока; если в
  момент смерти пед был в воздухе — снимает, как только он лёг на землю (0x630847). Пока тело не
  утонуло, его скорость обнуляется каждый кадр (0x630EC5). Без `bUsesCollision` сектора столкновений
  его пропускают, гравитация к нему не применяется — живые проходят сквозь тело, как в оригинале.
  Обходить тела прохожие в exe специально не обходят (их реакция на `CEventDeadPed` не перенесена).

## Кровавые следы (ошибка 61)

Ветка `claude/bodies-headshot-d8e1da`: `MarkBloodyFootprints`, `TickBloodyFootprints`, `BloodyFootprint`,
`JumpBloodyFootprints` в `Blood.h`; хост `SaBootstrapBodies.cpp`.

- `CTaskSimpleDead::ProcessPed` (0x630939..0x630D1B), каждый кадр с кровью и не утонувшим телом: радиус
  лужи 0 первые 2 с после смерти, затем `(t − 2000)·0.00015` (FILD беззнакового), после 7 с —
  0.75000006. Каждому педу из `CPedScanner` мёртвого (`CPedIntelligence` + 0x130, 16 мест, дыры
  пропускаются) с квадратом трёхмерного расстояния строго меньше квадрата радиуса — `bDoBloodyFootprints`
  (+0x46C бит 28) и счётчик 200 в +0x750 (общее поле с `m_nDeathTime`). Найдено поиском записей в +0x750
  (`tools/exe_find_insn.py`); gta-reversed этого места не знает.
- Голова `CPed::PlayFootSteps` (0x5E585D): счётчик от 1 до 299 уменьшается на 1 каждый кадр, на нуле флаг
  снимается (200 кадров ≈ 6.7 с).
- `CPed::DoFootLanded` (0x5E5380), вызывается из `PlayFootSteps` на том же шаге, что звук шага (0x36 —
  левая нога, кость 43; 0x37 — правая, 53), если пед нарисован (`bCalledPreRender`, не `bOffscreen`):
  пятно `gpBloodPoolTex` в точке кости + forward·0.2, z − 0.1; оси forward·0.26 и right·0.14;
  255, 200, 0, 0; 3 с; затем счётчик − 20 (≤ 20 — ноль и флаг снят). Обычные следы на песке
  (`SurfaceInfos_c::LeavesFootsteps`, другая текстура) не перенесены.
- `CTaskSimpleJump::Launch` (0x679D63..0x67A00E): два пятна сразу (левая, правая стопа), цвет 255, 0, 0;
  счётчик − 40. gta-reversed здесь неверен (оси от forward·0.2 и forward); exe берёт forward·0.26 и right·0.14.
- Тело без коллизии (ошибка 50) уже было. Офскрин-сценарий `bloody-footprints` (пистолет по прохожим
  площади Першинг, затем `-SaPedWalkToBody`) провёл игрока через тело (в 1.03 м от его центра, тело длиной
  около 1.8 м) без единого касания педа: на этой упаковке «через труп нельзя пробежать» не воспроизвелось.
  Если у пользователя тело всё-таки держит — это другое тело (например, не прохожего) или иная причина;
  нужен кадр или сохранение с местом.

Хост: игрок — `TickBloodyFootprints` и шаг (`FSaAudio::Footstep`, тот же выбор ноги, что звук) в
`CPed::ProcessControl`; прыжок — по выходу `jumpLaunched` ядра. Прохожие — то же в их шаге (звук их шагов
не играется). Лужа метит ближайших 16 педов (игрок, если не в машине, и прохожие с физикой) — период и
дальность `CPedScanner` не перенесены, это важно только на 0.75 м. Позиции костей — из клампа на матрице
шага. `-SaPedWalkToBody` (только для проверок): после смерти прохожего игрок перестаёт стрелять и идёт
через тело на 3 м дальше.

Проверено: `bodies_executable_comparison` исполняет в Unicorn `DoFootLanded` до конца крови (с
настоящим `AddPermanentShadow`), голову `PlayFootSteps`, кровь `Launch` и кусок `CTaskSimpleDead`
(16 мест, в т. ч. педы ровно в 0.75 м от тела): вместе с выстрелами в машину **10000 случаев, 0
расхождений**; поломки (`tests/mutations/footprints.json`) **19 из 19**. `bodies_behavior`: 10 шагов
из счётчика 200, затухание по кадрам.

## Что перенесено

| Функция | Адрес | Где |
| --- | --- | --- |
| Fx_c::AddBlood | 0x49EB00 | `sa::AddBlood` |
| FxSystem_c::AddParticle, FxEmitter_c::AddParticle | 0x4AA440, 0x4A3EA0 | `fx::Manager::AddParticle` |
| CShadows::AddPermanentShadow, UpdatePermanentShadows (без бензина) | 0x706F60, 0x70C950 | `PermanentShadows` |
| CShadows::StoreStaticShadow, UpdateStaticShadows, CStaticShadow::Free | 0x70BA00, 0x707F40, 0x707670 | `StaticShadows` |
| CTaskSimpleDead::ProcessPed, кровь | 0x630932..0x630AB2 | `ProcessDeadPedBlood` |
| CTaskSimpleDead::ProcessPed, тело (состояние, `bUsesCollision`, скорость) | 0x630600..0x630858, 0x630EB2 | `ProcessDeadPedBody` |
| Кровь CTaskSimpleFight::FightHitPed | 0x61CF90..0x61D068 | `SaBootstrapFight.cpp`, `MeleeBlood` |

## Хост

- Частицы — в менеджер FX взрывов (`FExplosionHost::Fx`), система `prt_blood` создаётся при первой
  крови (`AddBloodParticle`). Без FX `rand` частицы всё равно берётся.
- `rand` — `FMath::Rand() & 0x7FFF`, как у других хостовых систем. Камера — нарисованная камера
  прошлого кадра (`DrawnCameraPosition`).
- Шаг (`StepBlood`, после `StepExplosions`): `UpdateStaticShadows` (отрисовка прошлого кадра уже была),
  лужи мёртвых прохожих (пока тело в пуле `CPopulation`), `UpdatePermanentShadows`; затем
  `DrawBlood` перестраивает меш пятен (раз на шаг, а не на кадр: пятна между шагами не меняются).
- Лужа стартует в момент `CEventDeath` прохожего (`Context.deathEvent` → `StartDeadPedBlood`), время
  смерти — время шага; позиция — матрица педа каждый шаг.

## Явные отличия от exe

- `GeneratePolysForStaticShadow` не перенесён: «есть полигоны» = `FindGroundZFor3DCoord` от точки
  +0.5 м нашёл землю не ниже `z − zDistance`. Пятно рисуется одним плоским квадом на высоте этой
  земли + 6 см по осям тени (exe режет полигоны зданий под тенью — на склоне и на краю бордюра
  картинка другая; пятна на машинах и объектах exe тоже не рисует).
- Цвет пятна освещается `CShadows::AffectColourWithLighting` (0x707850, ядро `Blood.h`, оракул
  `weapon_fx`, docs/notes/weapon-fx.ru.md) байтом `CColLighting` земли под центром пятна (в exe — байт,
  который `CastShadowSectorList` записал по полигонам, на которые легла тень; на неровной земле может
  отличаться). Раньше цвет не освещался, и пятно было заметно ярче оригинала (ошибка 131). Альфа =
  интенсивность.
- Материал пятна — материал частиц FX (`M_GtaFx_Alpha`, без него `M_GtaWorld_Alpha` с добавкой
  ambient, см. `fx.ru.md`) с текстурой `textures/particle/bloodpool_64.png` контента.
- Качество эффектов считается высоким (как в `fx.ru.md`).

## Не перенесено

- Кровь смертельного падения (0x4C0855), кровоточащего педа (`CPed::PreRenderAfterTest` 0x5E7181: условия по полям 0x46C, 0x754, 0x530,
  0x478 и раз в 8 кадров), кровь `CPed::ProcessControl` (0x5E93F2), кровавые шины, кровь под мёртвым
  игроком (ответ на `CEventDeath` для CJ не перенесён — `ped-damage.ru.md`).
- `CBulletInfo::Update` (пули не мгновенного оружия) и вызовы из кода машин.

## Проверено

- `blood_executable_comparison` (`-DSA_BLOOD_EXE=<gta_sa.exe>`): `tools/prepare_blood_oracle.py`
  исполняет в Unicorn настоящие `AddBlood` (с конструктором `FxPrtMult_c` и
  `AddPermanentShadow`; `AddParticle` — заглушка, записывающая аргументы и берущая один `rand`),
  `AddPermanentShadow` на случайно заполненном списке, `UpdatePermanentShadows` с настоящим
  `StoreStaticShadow`, `StoreStaticShadow` и `UpdateStaticShadows` на случайном статическом списке;
  `GeneratePolysForStaticShadow` — заглушка с последовательностью «есть/нет полигонов». Сверяются
  побитово все поля всех изменённых слотов, частицы и число `rand`. **8000 случаев, 22000 значений,
  0 расхождений.** Поломки (`tests/mutations/blood.json`): **18 из 18** замечены.
- `blood_behavior`: дальность 25 м, число `rand`, фазы пятен (2 и 5 из 8), замена старейшего
  маленького, затухание жизни и расстояния, освобождение пятна «на пустоте», рост лужи и вода.
- `FxSystem_c::AddParticle` оракулом не сверялся (по листингу 0x4AA440 / 0x4A3EA0; оракул FX
  его не исполняет). `CTaskSimpleDead` — по листингу и поведенческому тесту.
- Офскрин на упаковке main с exe этой ветки (`tools/run_scenarios.ps1`): `shoot-passer-by` (пистолет
  по прохожим площади Першинг, `-SaPedAimAtPed`) — попадания, кровь пуль, пятна, смерть прохожего,
  тело без коллизии, лужа через 7 с; `punch-passer-by` (кулаки, пед даёт сдачи, население включено) —
  кровь ударов, смерть, тело без коллизии, лужа. Соседние `fight`, `ped-fight-back`, `shoot-ped`,
  `shoot-car`, `fx-burning-car` проходят. Оракулы `ped_events`, `ped_combat` после правки
  `HandleEvents` — 0 расхождений (одинаковые события подряд в них не проверяются).
- Не проверено: картинка (частицы и пятна глазами не сравнивались с оригиналом), застревание живого
  на трупе в игре (проверено только снятие `bUsesCollision` в логе), полный `ctest`, упаковка.
