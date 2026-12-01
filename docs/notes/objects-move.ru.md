# Движение объектов мира (ветка agent/objects-move)

База — `main` `475386a`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`),
gta-reversed `afbc26d7` — только карта имён и смещений. Установка `gta sa glb` только
читалась.

Новые файлы: `Source/SaGameCore/Private/ObjectPhysicsInternal.h`, `ObjectPhysicsForces.cpp`,
`ObjectPhysicsCollision.cpp`, `ObjectPhysicsWorld.cpp`, `CollisionWorldMoving.cpp`,
`tests/objects_move_behavior.cpp`, `tools/prepare_objects_move_oracle.py`. Изменены файлы
физики педа: `PedPhysics.h` (поля объекта, API мирового шага), `PedPhysicsInternal.h`,
`PedPhysicsCollision.cpp`, `PedPhysicsObjects.cpp`, `PedPhysicsWorld.cpp`. **Общий файл**
`CollisionWorld.h` — только добавлены методы `MutableMatrix`, `RemoveAndAddObject`,
`PhysicalBoundRect` (реализация в новом `CollisionWorldMoving.cpp`); прежние методы не
тронуты. В конец `CMakeLists.txt` и `THIRD_PARTY_NOTICES.md` дописаны свои разделы.
`Source/SaUnreal/**` и `docs/roadmap.ru.md` не менялись.

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CWorld::Process, цикл движущегося списка | 0x5685A1..0x5689D2 | ProcessControl всех (статичные уходят из списка, 0x542860), повтор отложенных с bForceProcessControl, проход коллизий, 4 прохода с bNoMoreCollisionTorque, проход «застрял», два прохода shift, гашение застрявшего игрока; каждый проход — по всему списку от головы, добавленные в голову во время прохода видны со следующего |
| CPhysical::AddToMovingList / RemoveFromMovingList | 0x542800 / 0x542860 | голова списка, не добавляется уже стоящий в списке и bIsStaticWaitingForCollision |
| CPhysical::RemoveAndAdd, Add | 0x542560, 0x544A30 | объект уходит из всех списков CRepeatSector и встаёт в голову списков по прямоугольнику CPhysical::GetBoundRect (0x5449B0, ограничивающая сфера); для педа — его списки педов (объекты видят педа только через них). Вызовы — там же, где в exe: выходы ProcessCollision и ProcessShift без попадания |
| CObject::ProcessControl | 0x5A2130 | бегущие средние m_vecForce/m_vecTorque и m_nFakePhysics: 10 кадров с |v|² и |ω|² меньше (0.003·ts)² → SetIsStatic(true) и обнуление скоростей; CPhysical::ProcessControl; снятие bTouchingWater (воды нет); bIsBIGBuilding → безопасная позиция; дверь (возврат к m_fDoorStartAngle: atan2 через fpatan, предел 0.3, 0.002·ts, порог 0.02, bIsDoorOpen при 30°, остановка при |Δ| < 0.01 и LockDoor 0x59F5C0 / ResetDoorAngle 0x59F4B0) |
| CPhysical::ProcessControl, ApplyFriction(), ApplyGravity, ApplyAirResistance | 0x5485E0, 0x5483D0, 0x542FE0, 0x544C40 | для объекта: сбросы, трение бильярдного шара (bDisableZ), сила тяжести для подвешенного (bInfiniteMass) — ApplyForce в центре масс, сопротивление обеими ветками |
| CObject::SetIsStatic | 0x5A0760 | угол открытия двери при первом сдвиге, снятие bDoorHitEndStop |
| CPhysical::ProcessCollision, CheckCollision | 0x54DFB0, 0x54D920 | подшаги, повтор CheckCollision, «неподвижный» без проверки, восстановление матрицы и упругости, m_fMovingSpeed |
| CObject::SpecialEntityCalcCollisionSteps | 0x5A02E0 | все ветки: bDisableZ/граната (радиус), дверь (поворот дальнего края), подвешенный (скорость нижнего угла, 0.15), временный, фонарь (верх/низ, 0.3), bIsLiftable/малый ящик/часть забора (половина меньшей стороны), прочие (0.3) |
| CPhysical::ProcessCollisionSectorList (this — объект) | 0x54BA60 | здания, объекты (+8), пед (+4) в порядке таблицы 0x54CFE0; ветки «пропустить», одного тела (ApplyCollisionAlt / ApplySoftCollision + трение, ObjectDamage объекта-цели при интенсивности > 20) и двух тел (четыре варианта по bHasContacted, откладывание friction-скоростей, SetDamagedPieceRecord обоим, счёт мягких точек), сброс m_pEntityIgnoredCollision вне касания; [esp+0x14]/[esp+0x1c] интенсивностей общие на весь вызов, как в exe |
| CPhysical::ProcessEntityCollision | 0x546D00 | ProcessColModels объекта с моделью другой сущности (для педа — ms_colModelPed1), записи столкновения обоим, bHasHitWall от зданий и статичных |
| CObject::SpecialEntityPreCollisionStuff | 0x59FEE0 | игнорирование, bDisableZ, двери/подвешенные (bDisableMoveForce/bInfiniteMass), упавший фонарь против педа, граната, «неспособный сдвинуться» объект с uproot > 0 и массой ·10, флаг «застрял» |
| CPhysical::ApplyCollisionAlt (объект) | 0x544D50 | скорость в точке, масса в точке, упругость (ветка -0.98 для объекта всегда перекрывается), накопление move/turn или ApplyForce для bDisableZ/bInfiniteMass/bDisableMoveForce |
| CPhysical::ApplyFriction (одно тело) | 0x5454C0 | вращающаяся ветка (значения на стеке x87 — `X()`), прежняя ветка педа |
| CPhysical::ApplyCollision (одно тело) | 0x5435C0 | обе ветки |
| CPhysical::ApplySoftCollision (одно тело) | 0x543890 | для объекта и педа (сначала ApplyCollision у bDisableTurnForce), глубина ≤ 0.5, ·2·0.008·ts, 0.95 |
| CPhysical::ApplyCollision (два тела) | 0x548680 | множители масс, статичный объект-цель (выкорчёвывание по m_fUprootLimit, «застрял и у стены», ObjectDamage, стекло, гидрант/счётчик/bIsExploded, толчок назад при uproot > 200, AddToMovingList), объект против педа (0x5496F6), два вращающихся тела (0x549B3D), UnsetIsInSafePosition цели |
| CPhysical::ApplyFriction (два тела) | 0x545980 | объект о педа (0x545EF6), два вращающихся тела (0x546217, ×0.05 при |v·n| < 0.2·0.707) |
| CPhysical::ApplySoftCollision (два тела) | 0x54A2C0 | множители масс, статичный объект-цель (мягкий вариант), пед о вращающееся тело, объект о педа, два вращающихся тела с вложенным UnsetIsInSafePosition (0x54B954) |
| CPhysical::ApplySpeed, ApplyMoveSpeed, ApplyTurnSpeed, UnsetIsInSafePosition | 0x547B80, 0x542DD0, 0x542E20, 0x548320 | дверь: упор в 108° (1.884956) с отскоком ·-0.2 и bDoorHitEndStop, остановка закрывающейся запираемой двери при переходе через начальный угол; центр масс в повороте |
| CPhysical::ProcessShift, ProcessShiftSectorList (this — объект) | 0x54DB10, 0x546670 | гашение только во втором shift, списки объекты/пед/здания (0x546CF0), сдвиг (n·глубина)·1.5 (·0.75 при z < -0.5), повторная проверка |
| ApplyMoveForce, ApplyTurnForce, ApplyForce, ApplyFrictionMoveForce, ApplyFrictionForce, GetSpeed, AddCollisionRecord, SetDamagedPieceRecord | 0x5429F0, 0x542A50, 0x542B50, 0x5430A0, 0x543220, 0x542CE0, 0x543490, 0x5428C0 | общие для педа и объекта (`objphys::Body`) |

Сторона педа (изменено): `UnsetIsInSafePosition` объекта в ApplyCollision педа (0x549A95)
теперь выполняется; мягкие ответы педа (застрявший пед против двери, подвешенного объекта)
идут через перенесённый ApplySoftCollision, а не считаются в `unportedSoftCollisions`;
выкорчёвывание педом ставит объект в движущийся список.

## Расхождения с gta-reversed (следую exe)

- 0x59FFDD: упавший фонарь запоминает в m_pEntityIgnoredCollision машину и сразу выходит
  для педа (без проверки «застрял»); в upstream наоборот.
- 0x5A0646: bIsLiftable / SMALLBOX / FENCEPART — половина *меньшей* стороны бокса.
- 0x543727, 0x5439D8: масса в точке через |cross(r, n)|², upstream возводит в квадрат нормаль.
- 0x54B954: мягкий ответ двух вращающихся тел снимает безопасную позицию цели.
- 0x5467A2: фильтр «после удара о стену» в ProcessShiftSectorList считается для каждой
  сущности, а не «залипает» на весь список.
- 0x5A0384: у двери в шагах берётся отрицательный минимум бокса (fabs скрывает знак).

## Что не перенесено

- Машины, их ветки (KillPedWithCar, ObjectDamage машинами, carline, буксир, вилы погрузчика в
  CObject::ProcessControl, SwitchVehicleToRealPhysics).
- Вода: mod_Buoyancy (0x6C3EF0) не находит воды, бит bTouchingWater снимается каждый кадр.
- Борта бильярдного стола (CWorld::SnookerTableMin/Max ставит скрипт): объект с bDisableZ
  в ApplySpeed двигается свободно и увеличивает `unportedResponses`. В object.dat нет строк
  со special 9, в IPL бильярдных шаров нет — шары создаёт скрипт.
- Взрыв объекта с m_bCausesExplosion (случайное исчезновение 1/32), RC-бомба, CEntity::UpdateAnim,
  звук (ReportCollision, ReportDoorMovement), искры (FxManager::AddSparks), статистика и
  havoc, CStats/rand — нет; `PedPhysicsWorld::propertyDamage` считает выкорчёвывания педом.
- Эффекты — только события: `objectDamage` (ObjectDamage, ломание — хоста), `windowCollisions`
  (CGlass::WindowRespondsToCollision; мягкий вариант WindowRespondsToSoftCollision — не
  сообщается), `objectEffects` (TriggerWaterHydrant, CreateSomeMoney).
- Прикреплённые объекты (m_pAttachedTo, канаты, краны), STATUS_SIMPLE для объекта (увеличивает
  `unportedResponses`), пед против педа.
- Флаги модели, которые знает только хост (`fireHydrant`, `parkingMeter`, `animated`,
  `atomicModel`, `glass`, `lampPost`, `swaysInWind`): оракул задаёт их ложными, кроме
  bIsLampPost, который ставится у объектов со special 1 (фонари) — так же делает тест.

## Проверено

- `objects_move_behavior` без данных: брошенный ящик падает, ложится на пол, становится
  статичным и уходит из списка; пед сдвигает лёгкий ящик, тот останавливается; дверь
  открывается от педа, возвращается к начальному углу и снова статична.
- Оракул `tools/prepare_objects_move_oracle.py`: кусок карты (как в оракуле объектов педа,
  радиус 16 м, ≤ 120 сущностей), объекты — оригинальные `SetObjectData` и `CPhysical::Add`,
  пед — `CPhysical::Add` и `AddToMovingList`; кадр — оригинальный CWorld::Process с 0x5685A1
  по 0x5689D2 (оригинальные RemoveAndAdd/AddToMovingList, пулы узлов заменены линейным
  аллокатором). Сцены (по 10): фонарь (special 1) или выкорчёвываемый объект, сбитый
  «машиной» (скорость и вращение), лёгкий объект, который толкает пед, объект, поднятый на
  0.5–3 м и брошенный, дверь, к которой идёт пед, объект, брошенный в педа, подвешенный объект.
  Сравнение после каждого кадра: пед целиком, каждый объект, отличающийся от начального
  (включая матрицу, m_fMovingSpeed, средние, m_nFakePhysics, m_pEntityIgnoredCollision,
  узел списка), вызовы ObjectDamage и порядок движущегося списка.
- Последний прогон: 70 сцен × 160 кадров = **11 200 кадров побитово**, 7 168 кадров с
  движущимися объектами (до 9 одновременно), 86 объектов сдвинулись, 48 вернулись в покой
  (SetIsStatic), 303 кадра с движущейся дверью, 9 вызовов ObjectDamage. Вызовы exe за прогон:
  ApplyCollision двух тел объект/объект 14 734, объект/пед 362, пед/объект 1 669; мягкие
  объект/объект 3 965, объект/пед 57, пед/объект 62, объект/здание 11; трение двух тел
  объект/объект 955, объект/пед 122; ApplyCollisionAlt объект/здание 25 439, объект/объект 160;
  ProcessShift объектов 1 650.
- Ошибки, найденные оракулом по ходу: вложенный UnsetIsInSafePosition в мягком ответе
  (0x54B954), UnsetIsInSafePosition педа объектом, перепутанные ветки фонаря (0x59FFDD),
  имя модели двери без сфер в фикстуре.
- Мутации (8 правок, исходники восстановлены), все пойманы: порог 10 кадров покоя, множитель
  сдвига 1.5, вставка в голову движущегося списка, вложенный UnsetIsInSafePosition мягкого
  ответа, упругость 0.5, отскок двери -0.2, порог трения 0.2·0.707, вставка в голову списков
  секторов в RemoveAndAdd.
- CTest с SA_PED_PHYSICS_*, SA_PED_OBJECTS_*, SA_JUMP_*, SA_COLLISION_*, SA_LINES_*,
  SA_OBJECTS_MOVE_* (и уже заданными в кэше камерой/управлением): **48/48**. Оракул педа на
  зданиях — 18 000/18 000 кадров. Оракул педа среди объектов (`ped_objects`, 80 сцен,
  12 000 кадров) теперь проходит целиком: сцена с застрявшим в двери педом, раньше
  остановленная на ApplySoftCollision, сравнивается до конца (0 сцен остановлено).

Не проверено: ветка ApplyCollision одного тела для объекта (0x543695; в прогоне ни разу:
объект упирается в статичный объект с высоким uproot только на скоростях выше бросков
оракула), ветки bInfiniteMass в ApplyForce/ApplyGravity сверены только косвенно (подвешенные
объекты в прогоне раскачиваются, но редко), WindowRespondsToCollision/гидрант/счётчик
(флаги модели в оракуле ложны), UE-хост, Linux, реальное железо против Unicorn (fpatan
двери в Unicorn считается через binary64 atan2, порт — так же).

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_OBJECTS_MOVE_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_OBJECTS_MOVE_CONTENT=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure
```

Отладка: `python tools/prepare_objects_move_oracle.py <exe> <content> out.txt --trace S:F`
печатает вход в каждую процедуру CPhysical/CObject кадра F сцены S (this, скорости, флаги,
вторая сущность); `SA_OBJECTS_MOVE_TRACE=S:F objects_move_behavior <фикстура> <content>`
печатает то же из порта (хук `objphys::gTrace`), `SA_OBJECTS_MOVE_VERBOSE=1` — полные строки
первого расхождения. `--verbose` у оракула — счётчики вызовов по типам сущностей.

## Интерфейс для хоста

Объекты добавляются как в `ped-objects.ru.md` (п. 1–2), с двумя уточнениями:

```cpp
std::int32_t e = world.AddObject({model, matrix, usesCollision}, camera);
world.RemoveAndAddObject(e);        // CPhysical::Add: сектора по ограничивающей сфере
sa::PedPhysicsObject o = sa::MakePedPhysicsObject(modelId, &info, colModel, swaysInWind, lampPost);
o.atomicModel = true;               // почти все объекты; false у clump-моделей
o.fireHydrant = ...; o.parkingMeter = ...; o.animated = ...;   // по ModelIndices / модели
physics.SetObject(e, o);
// для дверей (special 6/7) у копии модели убрать сферы: CObject::Init (0x59F944)
```

Пед: после создания `physics.PlacePed(ped)` (CPhysical::Add педа: его сектора и место в
хвосте движущегося списка; без вызова это сделает первый `ProcessWorldFrame`). Объект,
который должен двигаться сам (сбит машиной, брошен скриптом): снять `kIsStatic`, задать
`moveSpeed`/`turnSpeed`, `physics.AddToMovingList(e)`.

Каждый кадр вместо `ProcessFrame`:

```cpp
physics.ProcessWorldFrame(ped, input, intelligenceHook);   // весь CWorld::Process движущихся
for (std::int32_t e : physics.MovingList()) {              // голова первой, -2 — пед
    if (e >= 0) draw(e, physics.ObjectMatrix(e));          // поза объекта (right/forward/up/position)
}
// объекты, ушедшие из списка в этом кадре, остаются в последней позе (они статичны)
// события: physics.objectDamage, windowCollisions, objectEffects — применить и очистить
```

Матрицы движущихся объектов живут в `CollisionWorld` (`BuildingAt(e).matrix` /
`ObjectMatrix(e)`), так что линии камеры и запросы мира сразу видят новые позы. Ось модели —
как у размещения из IPL (`matrix_rows`). `ProcessFrame` (только пед, объекты стоят)
оставлен для старых тестов и для хоста без движущихся объектов.
