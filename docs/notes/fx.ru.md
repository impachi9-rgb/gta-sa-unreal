# Частицы FX (огонь, взрывы)

Ошибка 28: вместо огня — жёлтые квадраты. Причина — частицы `FxManager_c` не были перенесены, хост
рисовал квады без текстуры. Теперь перенесена часть `FxManager_c`, нужная огню и взрывам.

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`): Ghidra (`sa-exe`), дизассемблер
(`tools/exe_disasm.py`); gta-reversed `afbc26d7` (pinned) — только карта имён (в нём не разобраны
`UpdateParticle`, `CreateParticles`, `Render`, `FxSystem_c::Update`). Данные — `data/effects.fxp`
и `textures/effects/*.png` пользовательского контента (только чтение).

Файлы: `Source/SaGameCore/Public/Fx.h`, `Private/Fx.cpp`; `Source/SaUnreal/Private/SaBootstrapFx.h`,
`SaBootstrapFx.cpp`; `tests/fx_comparison.cpp`, `tests/mutations/fx.json`,
`tools/prepare_fx_oracle.py`, `tools/ue_fx_materials.py`, `cmake/Fx.cmake` (подключён одной строкой
в конце `CMakeLists.txt`). Вставки в общие файлы: `SaBootstrapExplosions.cpp` (вызовы FX взрывов,
огней и горящих двигателей, отрисовка), `tools/scenarios.json` (сценарий `fx-burning-car`),
`docs/notes/explosions-fire.ru.md` (замена удалена).

## Как это устроено в exe

- `FxManager_c::LoadFxProject` (0x5C2420) читает `effects.fxp` построчно (`CFileMgr::ReadLine` +
  `sscanf`): 82 системы (`FxSystemBP_c`), в каждой эмиттеры (`FxEmitterBP_c`), в эмиттере — набор
  «инфо» (`FxInfo*_c`), у каждого — кривые (`FxInterpInfo*_c`). Время ключа хранится как
  `uint16(t · 256)`, значение — по классу: `float`, `uint16(v · 256)` (U255), `int16(v · 1000)` (32),
  `int16(v · 128)` (255). Матрица эмиттера — `int16(v · 32767)`, LOD — `uint16(d · 64)`, дистанция
  отсечения — `uint16(d · 256)`.
- `FxSystem_c::Update` (0x4AAF70) раз в кадр из `CGame::Process` (`Fx_c::Update`, шаг
  `ms_fTimeStep · 0.02`): время системы, режимы 0 (один раз; `PlayAndKill` — уничтожить), 1
  (держать конец), 2 (петля, с паузой `LOOPINTERVAL`), 3 (перезапуск при возвращении в дистанцию);
  отсечение по `CULLDIST` и по сфере в пирамиде камеры; после отсечения шаг +0.25 с.
- `FxEmitter_c::CreateParticles` (0x4A41E0): интеграл кривой `RATE` за шаг × LOD-видимость ×
  `rateMult`, целая часть — столько частиц, остаток копится; ветер и дождь (`EMWEATHER`) — условие.
- `FxEmitter_c::CreateParticle` (0x4A2580): жизнь с разбросом, позиция в боксе или сфере, скорость
  в конусе `EMANGLE` вокруг `EMDIR` (быстрый синус `CMaths::ms_SinTable`, `RotateVecIntoVec`),
  `velAdd` системы, сразу `UpdateParticle(timeSince)`.
- `FxEmitterBP_c::UpdateParticle` (0x4A21D0): жизнь, позиция по скорости, инфо движения (сила,
  трение `pow(f, dt·50)`, ветер `CWeather::Wind · WindDir`, дрожание, скорость вращения).
- `FxEmitterBP_c::Render` (0x4A2C40): инфо отрисовки (цвет, «яркий» цвет с разбросом, размер с
  разбросом, self-lit), квад по осям камеры с поворотом частицы, цвет × яркость дня/ночи
  `(1 − dnBalance) · 0.6 + 0.4` (кроме self-lit); смешение `SRCBLENDID` / `DSTBLENDID`.

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| FxManager_c::LoadFxProject, LoadFxSystemBP, FindFxSystemBP | 0x5C2420, 0x5C1F50, 0x4A9360 | целиком (без загрузки txd: текстуры по имени читает хост) |
| FxSystemBP_c::Load, SetBoundingSphere; FxPrimBP_c / FxEmitterBP_c::Load; FxInfoManager_c::Load, AddFxInfo | 0x5C05F0, 0x4AA200, 0x5C2010, 0x5C25F0, 0x5C0B70, 0x4A7B00 | целиком, все 32 типа инфо читаются |
| FxInterpInfoFloat/U255/32/255_c::Load и GetVal; FxInterpInfoFloat_c::GetVal(кривая, время, отрезок) | 0x5C16F0.., 0x4A8470, 0x4A8800, 0x4A89C0, 0x4A8B80, 0x4A85C0 | целиком |
| FxInfoManager_c::ProcessEmissionInfo / ProcessMovementInfo / ProcessRenderInfo | 0x4A4960, 0x4A4A10, 0x4A4A80 | целиком с умолчаниями структур |
| GetValue инфо испускания (RATE, SIZE, SPEED, DIR, ANGLE, LIFE, POS, WEATHER, ROTATION) | 0x4A4B60 .. 0x4A5240 | все |
| GetValue инфо движения: FORCE, FRICTION, WIND, JITTER, ROTSPEED, FLOAT, UNDERWATER | 0x4A54E0, 0x4A55E0, 0x4A5AA0, 0x4A5BB0, 0x4A5D40 | перечисленные |
| GetValue инфо отрисовки: COLOUR, SIZE, HEATHAZE, SELFLIT, COLOURBRIGHT | 0x4A6030, 0x4A6210, 0x4A67C0, 0x4A6860 | перечисленные |
| FxEmitter_c::CreateParticles, CreateParticle, Update, Reset; FxEmitterBP_c::UpdateParticle, Update, FreePrtFromPrim | 0x4A41E0, 0x4A2580, 0x4A4460, 0x4A2570, 0x4A21D0, 0x4A2BC0, 0x4A2510 | целиком |
| FxSystem_c::Init, Play, Stop, PlayAndKill, Kill, Update, IsVisible, SetOffsetPos, SetConstTime, SetRateMult, SetTimeMult, SetVelAdd, SetLocalParticles, SetMustCreatePrts | 0x4AA750, 0x4AA2F0, 0x4AA390, 0x4AA3D0, 0x4AA3F0, 0x4AAF70, 0x4AAF30, 0x4AA660 .. | целиком (кроме звука) |
| FxManager_c::Init (пул 1000 частиц), CreateFxSystem, ShouldCreate, Update, DestroyFxSystem, GetParticle, FreeUpParticle | 0x4A98E0, 0x4A95C0, 0x4A9BE0, 0x4A9500, 0x4A9A80, 0x4A9810, 0x4A93C0, 0x4A9400 | целиком |
| FxEmitterBP_c::Render (путь обычного спрайта), Fx_c::RotateVecIntoVec / RotateVecAboutVec, CMaths::InitMathsTables | 0x4A2C40, 0x4A1660, 0x4A1780, 0x59AC90 | целиком для спрайта; вершины квада отдаёт ядро |

Найдено по exe (gta-reversed разбирает иначе или не разбирает):

- `RATE` за шаг — интеграл кривой трапециями; при шаге через начало петли — два куска
  (`[length − (dt − t), length] + [0, t]`). В ветке «время в первом отрезке» exe берёт **время** как
  значение кривой (регистр не перезаписан) — перенесено как есть.
- `LIFE` хранится как U255 (0.7 → 179/256 = 0.69921875), `SIZE`, `SPEED`, `DIR` — как `int16 · 1000`.
- `UpdateParticle` вызывается из `CreateParticle` и результат «умерла» не проверяется: частица с
  нулевой жизнью попадает в список и снимается на следующем шаге.
- `FxEmitterBP_c::Update` возвращает убитой системе статус 2, пока у неё есть живые частицы: система
  уничтожается только после их смерти.
- Яркость частиц `CreateParticles` — 1.2 (байт 120 > 100), поэтому при отрисовке берётся яркость
  дня/ночи; меньшие значения (у `AddParticle`) заменили бы её.
- `Render` пишет в частицу: угол `rotZ · 2` и угол, приведённый к `[0, 360)`.
- `IsVisible` без сферы у системы — всегда «видно»; `ShouldCreate` с `ignoreBounds = false` (взрывы,
  горящий двигатель) не создаёт систему вне пирамиды камеры; двигатель пробует каждый кадр.

## Что не перенесено и почему

Каждый пункт пишется в лог один раз (`LogSaFx`, «FX: not ported: …»):

- Инфо `NOISE`, `ATTRACTPT`, `ATTRACTLINE`, `GROUNDCOLLIDE` (движение), `ANIMTEX`, `COLOURRANGE`,
  `SMOKE` (отрисовка) читаются, но не исполняются. `SPRITERECT`, `DIR`, `TRAIL` и `FLAT` перенесены
  (баг 131, ниже).
- Тепловое марево (`HEATHAZE`, `FxEmitterBP_c::RenderHeatHaze`) — эмиттеры `heathaze` огня не
  рисуются (в exe это искажение кадра, а не спрайт).
- Звук огня `FxSystem_c::DoFxAudio` (`CAEFireAudioEntity`).
- `FxSystem_c::AddParticle` (кровь, искры, пыль, брызги, `Fx_c::Add*` статических систем) и остальные
  системы `effects.fxp` (выхлоп, дым, кровь) — к ним некому обращаться: вызовы не перенесены.
- Качество эффектов (`Fx_c::GetFxQuality`): считается «высоким» (`SetRateMult(1.0)`, без
  прореживания `AddParticle`).
- `FxManager_c::FreeUpParticle` в exe ищет систему бесконечно; в порте — до 100000 попыток, потом
  отказ (в лог).

## Отрисовка вдоль направления, следы и плоские частицы (баг 131, ветка `agent/night-lights`)

В порте кровь (`prt_blood`), искры (`prt_spark`, `prt_spark_2`), вспышки выстрела и струи рисовались
круглыми квадратами к камере: инфо отрисовки, задающие форму, не исполнялись. Теперь, по exe:

- `FxInfoSpriteRect_c::GetValue` (0x4A6140): прямоугольник спрайта (`RenderInfo +0x1C..+0x28`, верх,
  низ, лево, право; по умолчанию ±0.5). У `prt_blood` — 1/−1 по высоте и ±0.3 по ширине: вытянутый штрих.
- `FxInfoDir_c::GetValue` (0x4A64D0): направление (`+0x7C`), флаг (`+0x79`); короче 0.001 (0x858CDC) —
  берётся скорость частицы (`+0x7A`). У `prt_blood` направление нулевое — штрих вдоль скорости.
- `FxInfoTrail_c::GetValue` (0x4A62B0): время следа (`+0x30`), режим 1, а при втором значении больше
  0.1 (0x858B1C) — режим 2 (след в экранном пространстве: вычитается сдвиг камеры за кадр,
  `CCamera::m_mCameraMatrixOld` 0xB6FA14, и `CTimer::ms_fTimeStep · 0.02`).
- Инфо `FLAT` (GetValue по таблице 0x85A908, 0x4A63B0): три оси матрицы спрайта (`+0x38`, `+0x48`,
  `+0x58`), `RwMatrixUpdate`.
- `FxEmitterBP_c::Render` (0x4A2C40), выбор осей (0x4A3058..0x4A36B9): у следа (режим ≥ 1) ось «вверх» —
  нормализованный сдвиг (нулевой — (0, 0, 1)), «вправо» — вектор к камере × ось, «вперёд» — вправо × ось,
  верх спрайта — длина сдвига, низ — 0; позиция частицы здесь берётся сырой (без матрицы системы), как в
  exe. У `DIR` — то же с направлением или скоростью и позицией в мире. `FLAT` — оси из инфо. Иначе —
  оси камеры. Поворот частицы — вокруг полученной оси «вперёд».

Хост (`SaBootstrapFx.cpp`): для режима 2 — шаг времени последнего шага и сдвиг камеры за этот шаг
(позиции камеры на двух последних шагах); при 30 Гц это и есть кадр exe.

Проверка: `tools/prepare_fx_oracle.py` теперь после каждого случая `emit` вызывает настоящий
`FxEmitterBP_c::Render` для частиц эмиттера со случайной камерой и пишет все треугольники
`Fx_c::RenderAddTri_` (позиции и цвета); `fx_comparison` сравнивает их со спрайтами `Manager::Sprites`
побитово. 310 случаев, 307 совпадают; в трёх (`prt_blood`, `shootlight`, `prt_spark_2`) одна координата z
одной вершины отличается на 1 ulp — причина не найдена (нужен дамп промежуточных осей exe через хук
в `RenderAddTri_`; инструмента нет). Кроме того, после смены случайной последовательности оракула
всплыли два случая `emit` у `explosion_crate` с расхождением скорости частицы в 1 ulp — путь
`CreateParticle`, этой веткой не тронутый (до неё в фикстуру не попадал). Значения инфо
(`render`) сравниваются и по новым полям: 2909 случаев, 0 расхождений.

Кадр (`-SaFxProbe=blood,2490,-1666,13.6,0,0,1,8,1.0,10`, 12:00): до — капли круглыми точками, после —
короткие штрихи вдоль полёта, как в кадре оригинала той же пробы (fx-visible). Мутации
(`mutation_check.py`, фикстура без пяти известных строк): поймано 5 из 8; пропущены границы `<`/`<=`
порогов 0.001 и 0.1 и нулевая скорость — в данных этих значений нет.

## Хост

- `FSaFxHost` (SaBootstrapFx.cpp) — `sa::fx::Project` из `<content>/data/effects.fxp`, менеджер,
  текстуры `<content>/textures/effects/<имя>.png` (по имени без учёта регистра, читаются при первой
  частице; фильтр линейный, повтор, без мип-уровней, как в `asset.json`).
- `FExplosionHost` (SaBootstrapExplosions.cpp): взрыв — `CreateFx` → система (на жертве — с её
  матрицей как родительской, матрица обновляется каждый шаг) и `PlayAndKill`; огонь — система по
  силе и `Play`, `KillFx` / `FxOffset` / `FxConstTime`; горящий двигатель — `fire_car` (`fire_bike`
  у мотоцикла и BMX) на точке `engine` модели с матрицей машины, каждый шаг `SetVelAdd(скорость ·
  50)`, `Kill`, когда двигатель потух или машины нет. Шаг FX — в конце `StepExplosions` (после
  огней), как в `CGame::Process`.
- Отрисовка: `Manager::Sprites` даёт квады (углы, цвет); хост собирает их в одну
  `UProceduralMeshComponent`, по секции на пару «текстура, смешение»: (4, 5) — полупрозрачный, (4, 1)
  — аддитивный. Цвет вершины — байты частицы (как дневной prelight мира, ночная пара — те же байты,
  поэтому смешение дня/ночи шейдера его не меняет).

Явные отклонения хоста:

- `rand` — `FMath::Rand() & 0x7FFF` (как у остальных систем хоста).
- Пирамида видимости (`FxFrustumInfo_c::IsCollision` по плоскостям камеры RW) — проверка сферы
  против четырёх боковых плоскостей рисуемой камеры (FOV `CameraCurrent.Fov` по горизонтали, аспект
  окна), без ближней и дальней плоскости.
- Отрисовка между шагами: частица, живая в обоих последних шагах, рисуется с интерполированными
  позицией, жизнью и углом (правило фиксированного шага); exe рисует раз за шаг.
- Материалы: `tools/ue_fx_materials.py` делает `/Game/SaMaterials/Fx/M_GtaFx_Alpha` и
  `M_GtaFx_Additive` — шейдер мира без добавки ambient. **Пока скрипт не запущен в основной
  копии**, хост берёт `M_GtaWorld_Alpha` / `M_GtaWorld_Additive`, и к цвету частиц прибавляется
  ambient time cycle (дым светлее, чем в оригинале) — в лог пишется предупреждение.
- Порядок частиц внутри секции — порядок exe (blueprint от последнего загруженного, эмиттер, частицы
  от новой); между секциями UE сортирует полупрозрачное по расстоянию.

## Проверено

- Оракул `tools/prepare_fx_oracle.py` (`fx_executable_comparison`, CMake `-DSA_FX_EXE=<gta_sa.exe>`,
  `effects.fxp` берётся из `content/data` рядом с exe): настоящий загрузчик exe читает весь
  `effects.fxp` пользователя, затем на загруженных blueprints — кривые, интеграл `RATE`, три
  `Process*Info`, `CreateParticles` с настоящими `CreateParticle` и `UpdateParticle` (и ещё три шага
  каждой частицы), `Play` / `PlayAndKill` / `Kill` и серии `FxSystem_c::Update` с камерой у границы
  отсечения и ответом пирамиды из случая. Сравнение побитовое, включая число вызовов `rand` и сферу,
  которую спросили у пирамиды. Последний прогон: **82 системы, 1470 инфо, 2911 значений кривых, 939
  интегралов, 3000 испусканий, 2917 движений, 2704 отрисовки, 1397 испусканий частиц, 375 серий
  обновления системы — 0 расхождений**; таблица синусов совпадает.
- Баг 313 (2026-11-30): до этой даты тест не запускался в общей сборке (пустой `SA_FX_EXE`). После
  `tools/configure_oracles.ps1` расходились 5 случаев на 1 ULP (emit 2/1395, sprites 3/310). Причина —
  таблица обратного корня `RwV3dNormalize` в порте была построена при 53 битах x87, а exe строит её при
  PC=24 (ADR 0125). FX-код здесь ни при чём: `_rwV3dTransformVectors` порта совпал с exe на всех
  24 996 вызовах генерации фикстуры. После исправления: blueprint 82, emission 3000, emit 1395,
  info 1470, integral 939, interp 2911, movement 2917, render 2909, sprites 310, update 375 —
  **0 расхождений**.
- Своих данных у огня и взрывов мало (нет паузы петли, разброса размера по X ≠ Y): случаи берут и
  другие эмиттеры, у которых все инфо перенесены, а часть серий даёт системе паузу петли (обе стороны
  получают одни значения).
- Поломки (`tools/mutation_check.py tests/mutations/fx.json`): **19 из 20** замечены; пропущена
  «смещение размера X берёт Y» — эквивалентна на этих данных (у переносимых эмиттеров смещения X и Y
  равны).
- `fx_comparison` без аргументов — проверки без данных (кривая U255, петля, интеграл константы).
- Цель `SaUnreal Win64 Development` собирается.

Не проверено: игра не запускалась (в worktree нет `Content/`, упаковка и прогон — у координатора);
сценарий `fx-burning-car` добавлен, но не прогонялся; картинку с оригиналом не сравнивали;
`Manager::Update` целиком (порядок blueprints, обновление частиц всех систем) и `Sprites` оракулом не
сверялись — по листингу. Скрипт материалов не запускался.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_FX_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target fx_comparison
build/headless/Release/fx_comparison.exe build/headless/fx_oracle/fixture.txt "%SA_GAME_DIR%/content/data/effects.fxp"
python tools/mutation_check.py tests/mutations/fx.json --build-dir build/headless --target fx_comparison -- build/headless/Release/fx_comparison.exe build/headless/fx_oracle/fixture.txt "%SA_GAME_DIR%/content/data/effects.fxp"
```
