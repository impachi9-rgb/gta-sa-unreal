# Снаряды (CProjectileInfo)

## Портировано

- `CProjectileInfo::AddProjectile` (0x737C80) — только ветки броска: граната (16), слезоточивый
  газ (17), коктейль Молотова (18), радиоуправляемая бомба (39). Ядро:
  `sa::projectile::ThrownLaunch` (`Source/SaGameCore/Public/Projectile.h`). Считает матрицу
  запуска (SetTranslate(0,0,0) 0x59AF40 + RotateZ 0x59B390 + origin), скорость
  (`force*0.22+0.15`, у бомбы ×0.5, у молотова не меньше 0.2), подъём по z, время взрывателя
  (now+2000 / +20000 у газа), упругость (0.5, у бомбы 0.03, у молотова 0.75 по умолчанию),
  флаг гравитации и флаг 5 (объектная инфа 0xBB4BD0). Особенности exe сохранены: от машины
  граната/бомба летит с курсом +π (LimitRadianAngle 0x53CB50); скорость создателя добавляется
  только если его модель 0x195 (405), а не по типу сущности.
- x87 на PC24: fadd/fmul округляются во float, fsin/fcos/fpatan — нет (`pedphys::MulPow`).

## Проверено

- Оракул `tools/prepare_projectile_oracle.py`: Unicorn исполняет exe с 0x737CBA (после SEH-пролога)
  до 0x73836A (конец switch, до пула объектов), FPU CW = 0x007F; ничего не подменено.
  4000 случайных случаев, `tests/projectile_comparison.cpp` — 0 расхождений побитово
  (матрица, скорость, взрыватель, упругость, флаги). CMake: `SA_PROJECTILE_EXE`.
- Мутационная проверка: `tests/data/projectile_mutations.json`, 11 мутаций (запуск и Update),
  оракул ловит все 11. Граница молотова dist² = 2.0 поймана только после добавления в генератор
  целых координат с расстоянием ровно √2.
- Unreal-цель не компилировалась.

## Не портировано

- AddProjectile: ракеты 19/20 (Multiply3x3 направления, камера игрока для RLHS, скорость машины),
  бомба 21, ветка 58; создание CObject, ColSphere модели (радиус×0.75), регистрация ссылок,
  слот gaProjectileInfo (32 штуки), FX `teargasAD`, метка радара `CODEPRJ`, звук.
- `CProjectileInfo::Update` (0x738B20): полёт, отскок, взрыватели, разбитие молотова, наведение
  ракеты (`EvaluateTargetForHeatSeekingMissile` 0x73E560), газ (`SetPedsChoking` 0x565800),
  вызов взрыва.
- `RemoveProjectile` (0x7388F0), `RemoveIfThisIsAProjectile` (0x739A40), `RemoveNotAdd`,
  `RemoveDetonatorProjectiles`, `IsProjectileInRange`.
- `CWeapon::FireProjectile` (брошенные типы), задача броска и хост — раздел «Бросок игроком и хост»
  ниже.

## CProjectileInfo::Update (0x738B20), брошенные типы — добавлено

- `sa::projectile::UpdateThrown`: ветка одного слота для 16/17/18/39. Полёта и отскока в Update
  нет: их делает физика CPhysical/CObject, Update только читает её результат.
  - граната/газ/бомба: упругость > 0.1 и |скорость| < 0.05 по всем осям → упругость 0.03;
  - газ: `fuse - 17500 < now` (беззнаково, jbe 0x738C14) → случайное 0..100 < 10 → `SetPedsChoking`;
  - взрыватель `fuse < now && fuse != 0` → `RemoveProjectile` (взрыв); у бомбы взрыва по
    взрывателю нет: если создатель — игрок без детонатора (тип 40 с патронами), fuse = 0;
  - молотов (взрыватель не вышел): если создателя нет или `dist²(последняя позиция, создатель) >= 2.0`
    (0x858CA0), то при флаге столкновения (+0x40 бит 9) или закрытой линии видимости → разбит;
  - в конце последняя позиция = текущая.
- Оракул: та же `tools/prepare_projectile_oracle.py` запускает в Unicorn весь 0x738B20 с одним
  активным слотом (строки `u` в фикстуре, 4000 шагов). Подменены и записаны: IsPointerValid
  (true), IsPlayer, GetWeaponSlot (слот 12), GetRandomNumberInRange, SetPedsChoking,
  GetIsLineOfSightClear (результат столкновения — из случая, т.е. записанный, а не настоящий
  мир), RemoveProjectile. Сравниваются упругость, взрыватель, последняя позиция и какие вызовы
  были: 0 расхождений. Аргументы SetPedsChoking и линии видимости не сравниваются.
- В exe бомба при истёкшем взрывателе разыменовывает создателя без проверки на null; генератор
  для бомбы всегда даёт создателя, порт требует `hasCreator`.
- Не портировано в Update: ракеты (тяга, дым, наведение), бомба 21, тип 58, прилипание бомбы к
  тому, во что она попала (0x54D690), FX::Kill, RemoveProjectile (создание взрыва/огня).

## Бросок игроком и хост (баг 31)

Ядро: `ThrowProjectile.h/.cpp`; хост: `SaBootstrapWeaponEffects.cpp`.

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CTaskSimpleThrowProjectile` конструктор, `ControlThrow`, `MakeAbortable`, `FinishAnimThrowProjectileCB`, `StartAnim`, `ProcessPed` | 0x61F660, 0x61F810, 0x61F780, 0x61F890, 0x6259E0, 0x62AF50 | `ThrowProjectileTask` |
| `ProcessPlayerWeapon`, ветка брошенного оружия и отпускание кнопки | 0x6859A0 (0x686360, 0x685BE0) | `ProcessPlayerThrow` |
| `CWeapon::FireProjectile`, брошенные типы | 0x741360 | `FireThrownProjectile` |
| `CProjectileInfo::RemoveNotAdd`, `RemoveProjectile` (тип взрыва) | 0x737C00, 0x7388F0 | `RemoveNotAddExplosion`, `RemoveProjectileExplosion` |

Как работает (по exe):
- Нажатие огня (`WeaponJustDown`) без вторичной задачи создаёт задачу со временем старта «сейчас»;
  клип 0xE4 (начало броска) смешивается с дельтой 16. Когда он кончается — `finished`, затем клип
  броска с дельтой 1000: 0xE6 (снизу), если цель дальше 10 м или кнопка ещё держится (не для
  сумки), иначе 0xE5. Отпускание кнопки — `ControlThrow(true)`: время удержания `сейчас − старт`.
- Бросок — кадр, когда время клипа переходит `m_fAnimLoopFire` (0xE5) / `m_fAnimLoop2Fire` (0xE6):
  у игрока удержание (если не отпущено — до сих пор) ограничивается 533 мс,
  `m_fAttackButtonCounter = мс · 0.05`; точка — `m_vecFireOffset` в матрице кисти (кость 24),
  `CWeapon::Fire` → сила `counter · 0.0375` → `FireProjectile`.
- `FireProjectile`: дуло не ближе 0.3 м перед педом по его оси; линия от проекции дула на плоскость
  педа до дула (при дуле выше педа — ещё 0.6 м вперёд), здания/машины/объекты. Свободна —
  `AddProjectile(дуло, сила)`. Закрыта: граната и сумка падают за спину педа
  (`позиция − ось`, z − 0.4) с силой 0, если там (сфера 0.3, **только педы**) никого; иначе и для
  остальных типов — `RemoveNotAdd` (граната/сумка — взрыв 0, молотов — 1, газ — ничего).
- Второй конец клипа — `aborting`, задача кончается.
- Объект: модель `m_nModelId1` строки std, коллизия — общая `ms_colModelWeapon` (коробка ±0.25,
  сфера 0.25), которой `AddProjectile` даёт одну сферу радиуса `0.25 · 0.75`, поверхность 0x38.

Хост:
- `UpdatePedWeapons`: для брошенного оружия (16, 17, 18, 39) — `UpdatePedThrow`; задача стрельбы,
  оставшаяся от другого оружия, продолжает идти.
- Снаряд — объект физики объектов (`PedPhysicsWorld::SetObject` + `AddToMovingList`) с данными
  object.dat своей модели, скоростью, упругостью и гравитацией из `ThrownLaunch`,
  `m_pEntityIgnoredCollision` = CJ; летит и отскакивает в `CWorld::Process` (objects-move.ru.md).
  Шаг: `StepThrownProjectiles` после `StepExplosions` — `UpdateThrown`, при `remove` взрыв типа
  `RemoveProjectileExplosion` через `SaBootstrapExplosions.cpp` (молотов — взрыв 1, его огонь —
  `CExplosion::Update`), объект удаляется. Модель рисуется процедурным мешем между двумя шагами.
- В логе: `Weapons: throw task starts`, `Weapons: GRENADE thrown, force …`,
  `Weapons: GRENADE at … removed, explosion type 0`, `Weapons: … blocked …: RemoveNotAdd`.

Не перенесено (явно): объектная инфа 0xBB4BD0 (флаг 5 запуска) — объект остаётся с строкой
object.dat; FX `teargasAD` и `SetPedsChoking`; детонатор сумки (`GiveWeapon(40)`,
`UseDetonator`, `RemoveDetonatorProjectiles`); метка радара; звук броска; прилипание сумки;
ракеты (19/20) и их запуск из ракетницы; сфера «только педы» хоста — метр вокруг центра педа
(сферы педа не обходятся). `CTaskSimpleThrowProjectile` для ИИ (цель-сущность хостом не даётся).

Проверено:
- `area_effect_executable_comparison` (часть «throw»): настоящий `FireProjectile` до вызова
  `AddProjectile`/`RemoveNotAdd` (0x741A5B), 3000 случаев всех четырёх типов, свободная и закрытая
  линия, пед за спиной и нет: сдвиг дула, концы линии, сфера, тип, позиция и сила — **0 расхождений**;
  мутации `tests/data/throw_mutations.json` — **6 из 6**.
- Задача броска оракулом не сверялась (анимации): `weapon_effects_behavior` — удержание ~300 мс,
  один бросок, `counter` 14..18, конец задачи после клипа; падение за спину и взрыв в руке.
- Unreal-цель собирается. В игре не запускалось: полёт, отскок, взрыв на кадре, сценарии
  `throw-grenade`, `throw-molotov` не прогонялись.
