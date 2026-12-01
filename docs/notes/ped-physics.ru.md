# Физика пешего педа против статического мира (ветка agent/ped-physics)

База — `8ce9cd8`, затем слит `main` (`fae81f8`). Новые файлы:
`Source/SaGameCore/Public/PedPhysics.h`, `Private/PedPhysicsControl.cpp`,
`Private/PedPhysicsCollision.cpp`, `Private/PedPhysicsWorld.cpp`,
`Private/PedPhysicsInternal.h`, `tests/ped_physics_behavior.cpp`,
`tools/prepare_ped_physics_oracle.py`. В конец `CMakeLists.txt` и `THIRD_PARTY_NOTICES.md`
дописаны свои разделы.

**Изменён общий файл** `Source/SaGameCore/Private/CollisionModels.cpp` (одна строка цикла,
заголовки не трогал): `ProcessColModels` обходил face groups модели B в порядке файла,
а exe (0x418B27) — с конца, от группы рядом со счётчиком. Ошибку нашёл оракул педа:
при `returnAllCollisions` (застрявший пед) порядок точек контакта другой, и
последовательные `ApplyCollisionAlt` дают другую скорость. Без `returnAll` порядок влияет
только на равные расстояния и на обрезку списка треугольников, поэтому прежний оракул пар
(`pcm`) этого не видел. Мутация «вернуть прямой порядок» ловится оракулом педа.
Прогон collision-оракулов с этим изменением — см. «Проверено».

## Что перенесено (адреса 1.0 US)

Всё по дизассемблеру; gta-reversed — карта имён и раскладки полей. Для
`CPed::ProcessControl`, `UpdatePosition`, `CalculateNewVelocity`,
`ProcessEntityCollision`, `SpecialEntityCalcCollisionSteps` в gta-reversed исходника нет
(только вызов exe).

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CPed::ProcessControl | 0x5E8CD0 | сбросы флагов кадра, высвобождение bHeadStuckInCollision (0x5E8F54), ограничение подъёма в воздухе (игрок: z = 0.25, остальные: × 0.95^ts), SkipPhysics для стоящих неподвижных не-игроков, место CPedIntelligence::Process (флаги задач), хвост CalculateNewVelocity, UpdatePosition |
| CPhysical::ProcessControl / SkipPhysics | 0x5485E0 / 0x5433B0 | сбросы, ApplyFriction() 0x5483D0, ApplyGravity 0x542FE0, ApplyAirResistance 0x544C40 |
| CPed::CalculateNewVelocity, хвост | 0x5E526E..0x5E52D3 | сдвиг мира за кадр → за шаг: × 1/ts, при ts < 0.01 без slow-mo × 0.01 |
| CPed::UpdatePosition | 0x5E1B10 | SetRotateZOnly(m_fCurrentRotation), скорость из сдвига анимации, сползание по поверхностям IsSteepSlope, ограничение bFallenDown |
| CPhysical::ProcessCollision | 0x54DFB0 | подшаги (SpecialEntityCalcCollisionSteps 0x5E3E90: игрок ≥ 2), «лестничная» поправка z, Reorthogonalise 0x59B6A0, безопасная позиция, m_fMovingSpeed |
| CPhysical::CheckCollision | 0x54D920 | bIsStanding → bWasStanding, скан-коды, обход секторов bound rect |
| CPhysical::ProcessCollisionSectorList | 0x54BA60 | ветка зданий: ApplyCollisionAlt 0x544D50 (ветка bDisableTurnForce), трение ApplyFriction 0x5454C0 (adhesive/n × 150 × intensity), SetDamagedPieceRecord 0x5428C0, AddCollisionRecord 0x543490, bSecondShift |
| CPed::ProcessEntityCollision | 0x5E2530 | линия земли модели педа (длина 1 + 0.15·ts после стояния), «прилипание» к земле (z = точка + 1), ступеньки (повтор сфер игрока при подъёме > 0.1), линия над головой (bCheckColAboveHead) и потолок m_fCeilingZ (+0x588), голова в потолке (bHeadStuckInCollision), выравнивание нормалей стен, точка сползания под низким потолком, bHitSteepSlope, контакт/поверхность/нормаль земли |
| CPhysical::ProcessShift / ProcessShiftSectorList | 0x54DB10 / 0x546670 | гашение скорости при ударе о стену, выталкивание по глубине, повторная проверка |
| CWorld::Process | 0x568743..0x5689CF | 1 + 4 прохода коллизий, проход «застрял», два прохода shift, гашение застрявшего игрока |
| CTempColModels::Initialise (ped1) | 0x5BAB5C | три сферы 0.35 (z −0.2/0.2/0.6, SURFACE_PED, части 0..2), две линии, бокс и сфера |

Расхождения с gta-reversed (следую exe): ProcessShift гасит скорость педа, не стоящего на
физическом объекте (0x54DB74; в upstream — наоборот); ProcessShiftSectorList двигает педа
один раз на 1.5·глубина, зажатое в 0.005..0.3 (0x546B12; upstream прибавляет дважды);
время подшага не меньше 1e-5 (0x54E4D3); сравнение потолка идёт с 99999.99 (0x86C328), то
есть по умолчанию «потолка нет». CRT pow (0x822130) на SSE2-процессорах уходит в
SSE2-ветку (0x829B80) и возвращает binary64: в ApplyAirResistance и в гашении
CWorld::Process множитель binary64 умножается на float с округлением x87 PC=24 —
это `MulPow` (round-to-odd). Где exe сохраняет результат pow во float (×0.95, shift),
так же и в порте. UCRT pow отличается от SSE2-pow игры на 1 ulp binary64 примерно в 0.1%
вызовов (замерено на 20 000 аргументах); на float это сказывается только у границы
округления (~2⁻²⁹), в 18 000 кадрах не встретилось.

## Интерфейс для хоста

```cpp
sa::CollisionWorld world;          // здания карты (AddModel/AddBuilding)
sa::SurfaceInfos surfaces;         // surface.dat + surfinfo.dat (нужны трение и steep slope)
sa::PedPhysicsWorld physics(world, surfaces);   // один на мир: глобальные состояния CWorld

sa::PedPhysicsState ped;           // поля CPed/CPhysical; значения по умолчанию — как в конструкторе
sa::SetRotateZOnly(ped.matrix, heading);
ped.matrix.position = spawn;       // origin педа: на 1 м выше подошвы
ped.pedType = 0;                   // 0/1 — игрок (CPed::IsPlayer)
ped.status = 0;                    // STATUS_PLAYER; NPC — 4

// каждый кадр, после анимаций и PlayerControl:
ped.currentRotation = playerPedState.currentRotation;  // поворот делает PlayerControl
ped.moveState = /* m_nMoveState */;
sa::PedPhysicsFrameInput in;
in.timeStep = timer.timeStep;      // CTimer::ms_fTimeStep
in.timeInMilliseconds = timer.timeInMilliseconds;
in.rootShiftX = shiftWorld.x;      // сдвиг корня за кадр в мировых осях, метры
in.rootShiftY = shiftWorld.y;
in.checkColAboveHead = false;      // флаги, которые ставят задачи (лазание и т.п.)
in.fallenDown = false;
physics.ProcessFrame(ped, in);

// выход: ped.matrix.position, ped.moveSpeed (за шаг 1/50 с), ped.IsStanding(),
// ped.groundNormal (+0x578), ped.contactSurface, ped.contactEntity (индекс здания),
// ped.HasHitWall(), ped.HitSteepSlope(), ped.lastCollisionImpactVelocity (нормаль удара),
// ped.movingSpeed.
```

`rootShiftX/Y` — то, что CPed::CalculateNewVelocity пишет в m_vecAnimMovingShift до
деления на шаг: `right · local.x + forward · local.y` (с множителями наклона тела из той же
функции), где `local` — `movement` клампа (m_vecAnimMovingShiftLocal). **Моя часть —
только деление 0x5E526E..0x5E52D3** (включая причуду ×0.01 при ts < 0.01). Перевод
local → world (0x5E51F9..0x5E526D) и поворот (0x5E4C50..0x5E4F3D, он в PlayerControl) я не
переносил. Если агент anim-manager перенесёт 0x5E51F9..0x5E52D3 целиком, пусть хост
выставит `in.calculateNewVelocity = false` и запишет готовый m_vecAnimMovingShift в
`ped.animMovingShiftX/Y`; тогда деление не повторится.

Высота: ProcessEntityCollision ставит origin на 1.0 м над точкой земли, модель педа —
сферы на z −0.2..0.6 (+0.35). Для glTF-скелета хост вычитает 1 м до ступней.

## Что не перенесено

- Мир только из зданий. Объекты (`AddObject`, CRepeatSector) и dummy из нового
  `CollisionWorld` физикой педа не читаются: в exe они идут другой веткой
  ProcessCollisionSectorList (SpecialEntityPreCollisionStuff 0x5E3C30, ApplyCollision с
  двумя телами, трение между телами) — не перенесено. Машины и другие педы — тоже.
- Стояние на физическом объекте (m_standingOnEntity, лодки, 6.67 шагов, скорость опоры
  в UpdatePosition) — нет: здания не физические, поле всегда пустое.
- События урона при падении (0x5E2D06..0x5E3094, CEventDamage) — не порождаются; хост
  может сам смотреть скорость перед приземлением. Освещение m_fContactSurfaceBrightness
  — не считается.
- Вода (ProcessBuoyancy), задачи плавания/джетпака/лазания (их поворот в UpdatePosition и
  bSkipLineCol в CheckCollision), сбитие с
  байка (bKnockedOffBike), прицеливание, ProcessAttachedEntities, RemoveAndAdd (списки
  секторов самого педа), звук, ссылки CReferences, PlayFootSteps, SetMoveAnim.
- DoesNotCollideWithFlyers для зданий считается false (нужны флаги модели).
- ProcessShiftSectorList в exe держит массив точек на стеке без инициализации; порт —
  постоянный массив. Читаются только записанные точки (линия в shift отключена, точка
  сползания там не возникает), так что расхождения нет.

## Проверено

- `ped_physics_behavior` (без данных): свободное падение, приземление (z = 1.0 над полом),
  ходьба с разными ts, упор в стену, ступенька 0.3 м проходится, блок 1.2 м — нет,
  сползание по steep-поверхности и стояние на обычном склоне 45°, Reorthogonalise.
- Оракул: `tools/prepare_ped_physics_oracle.py` исполняет в Unicorn оригинальные
  CPed::ProcessControl, ProcessCollision, ProcessShift и всё, что они вызывают, кроме
  заглушек (звук, ссылки, события, anim-запросы, задачи, плавучесть, шаги, RemoveAndAdd,
  ClearScanCodes). x87 PC=24, MXCSR 0x1F80 и `__sse2_available = 1`, как после старта CRT
  на любом SSE2-процессоре. Поверхности грузятся оригинальными загрузчиками из
  `content/data`. 120 сцен × 150 кадров на реальных .col (по три модели, повороты и наклоны,
  у границ секторов, внутри зданий, на STEEP_SLIDYGRASS/STEEP_CLIFF, подброс вверх, NPC с
  разными move state, ts от 0.008 до 2.5, линия над головой, bFallenDown). Сравнивается
  всё состояние после каждого кадра: **18 000 кадров побитово** (10 233 стоя, 4 199 у
  стены, 402 подъёма на ступеньку, 1 588 на крутых склонах, 354 под потолком, 607 с
  застрявшей головой, 638 «застрял»). Конфигурация ~80 с.
- Мутации (20 правок констант и веток): на итоговой фикстуре поймано 19/20. Не ловится
  порог «голова в потолке» −0.99 → −0.98 (в этих сценах нет нормалей между ними; на
  предыдущей фикстуре ловился). Исходники после мутаций восстановлены.
- CTest без опций: 29/29. С опциями SA_PED_PHYSICS_*, SA_COLLISION_* (линии, примитивы и
  пары `pcm` с новым порядком face groups) и SA_LINES_*: 34/34.

Не проверено: UE-хост (не трогал), производительность, Linux, реальное железо против
Unicorn (fsin/fcos в SetRotateZOnly эмулируются через double).

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_GTA_REVERSED_ROOT=%SA_REFS_DIR%/gta-reversed" "-DSA_PED_PHYSICS_EXE=%SA_GAME_DIR%/gta_sa.exe" "-DSA_PED_PHYSICS_CONTENT=%SA_GAME_DIR%/content"
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure
```

Отладка расхождения: `python tools/prepare_ped_physics_oracle.py <exe> <content> out.txt
--trace S:F` печатает состояние после каждой стадии кадра F сцены S; то же в порте —
`SA_PED_PHYSICS_TRACE=S:F ped_physics_behavior out.txt <content>`
(`SA_PED_PHYSICS_VERBOSE=1` — полные строки первого расхождения).
