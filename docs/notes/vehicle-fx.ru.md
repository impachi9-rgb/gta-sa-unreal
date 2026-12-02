# Частицы машин и следы шин

Ошибки 65 (нет следов шин и дыма выхлопа) и 66 (нет дыма от повреждённых машин и других частиц).

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`): Ghidra (`sa-exe`), дизассемблер
(`tools/exe_disasm.py`). gta-reversed `afbc26d7` (pinned) — только карта имён; `CAutomobile::PreRender`,
`Fx_c::AddWheel*` и `Fx_c::AddSparks` в нём не разобраны.

Файлы: `Source/SaGameCore/Public/VehicleFx.h`, `Private/VehicleFx.cpp`;
`Source/SaUnreal/Private/SaBootstrapVehicleFx.cpp`; `tools/prepare_vehicle_fx_oracle.py`,
`tests/vehicle_fx_comparison.cpp`, `tests/mutations/vehicle_fx.json`, `cmake/VehicleFx.cmake`
(одна строка в конце `CMakeLists.txt`). Вставки в общие файлы: `SaBootstrapGameMode.h` (поля и
объявления после крови), `SaBootstrapGameMode.cpp` (вызовы после `StepExplosions`),
`SaBootstrapExplosions.cpp` (в конце: статические системы `Fx_c`, система перегрева, материал следов),
`tools/scenarios.json`, `docs/bootstrap.md`.

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CSkidmarks::Clear, Update, RegisterOne, Render | 0x720590, 0x7205C0, 0x720930, 0x720640 | целиком; Render — вершины полосы (ядро), рисует хост |
| CVehicle::AddSingleWheelParticles | 0x6DE880 | целиком, кроме звука искр и `MakeDirty` |
| CVehicle::AddWheelDirtAndWater | 0x6D2D50 | целиком |
| Fx_c::AddWheelSpray, Grass, Gravel, Mud, Dust, Sand | 0x49FB30, 0x49FF20, 0x4A0170, 0x4A03C0, 0x4A09C0, 0x4A0610 | целиком |
| Fx_c::AddSparks | 0x49F040 | целиком |
| CAutomobile::FindWheelWidth | 0x6A6090 | целиком; слоты CBike (0x6B8940: 0.15) и CBmx (0x6C0550: 0.07) — константы |
| CVehicle::AddExhaustParticles | 0x6DE240 | целиком (матрицу наклона мотоцикла даёт хост) |
| CVehicle::AddDamagedVehicleParticles | 0x6D2A80 | целиком (`overheat_car`, `overheat_car_electric`) |
| CVehicle::AddWaterSplashParticles | 0x6DDF60 | целиком: капли дождя по треугольникам модели столкновений (`prt_splash`) |
| CAutomobile::PreRender, частицы | 0x6AADCF..0x6AB350 | скорость в км/ч, колёса (и средние колёса шестиколёсных), условия выхлопа, дым двигателя |
| CBike::PreRender, колёса | 0x6BD1E2..0x6BD39B | обе колёса: касающаяся линия подвески, сдвиг по `right` на sin(наклон) · minZ рамки · 0.8 |
| CBike::PreRender, выхлоп и дым | 0x6BD3AD..0x6BD40A | условия выхлопа (без `bDisableParticles`, как в exe), дым двигателя |
| CBmx::PreRender, колёса | 0x6C0962..0x6C0B10 | тот же цикл, что у CBike, со своим флагом «без дыма»; других частиц у BMX нет (ошибка 331) |

Стадии повреждения: дым перегрева — здоровье от 250 до 650 (`SetConstTime(1 − (h − 250) · 0.0025)`),
ниже 250 — уже перенесённый `fire_car` (`ProcessCarOnFireAndExplode`, SaBootstrapExplosions.cpp).

Найдено по exe (gta-reversed расходится):

- `CSkidmark::Update` присваивает время угасания (`time + 2500` …), gta-reversed прибавляет.
- Скорость дыма выхлопа по z всегда 0 (0x6DE404), gta-reversed умножает всю скорость на 30.
- Дым перегрева: `(h − 250) · 0.0025`, а не `/ 400` (другое округление).
- `_ftol2` (0x821B40) снимает свой операнд со стека x87: у пыли и песка вертикальная скорость
  `rand · ((f + 0.8) − 0.2) + 0.2`, где f — множитель скорости (не k = 1.5/2, как читается из
  декомпиляции).
- Пыль и песок — `lightMult` 0.7; искры — яркость 1.2 и `timeSince = t · 0.05`; брызги колёс
  идут в `prt_boatsplash`.
- `AddExhaustParticles` держит случайный множитель скорости в статике функции (0xC1CDB4): он
  выбирается один раз за процесс (`World::exhaustFactor`).
- Брызги дождя (`AddWaterSplashParticles`): машина ближе 10 м к камере (сравнение с double 100), на
  каждый треугольник `1 − ftol(Rain · −2)` капель: одна при дожде ниже 0.5, две до 1.0, три при 1.0.
  Точка — `(AB · u + A) + BC · (rand · u)`, частица `prt_splash` (1, 1, 1, 0.35, размер 0.02, жизнь
  0.03), яркость 1.2. Вызов — из PreRender машины на скорости ниже 20 км/ч, при дожде > 0.02, в
  area 0 и вне зон без дождя.
- `FindWheelWidth` виртуальная: у мотоцикла ширина следа всегда 0.15, у BMX 0.07 (раньше порт считал
  мотоциклу ширину по формуле машины, но мотоциклы тогда и не оставляли следов).
- Колёса мотоцикла: переднее берёт линию 0, если она касается (`ratio < 1`), иначе 1, если касается
  она; заднее — 3, иначе 2. Флаг «без дыма» (4) — только у переднего колеса и только если заднее не
  скользит (`wheelStates[1] != 2`). Седьмой аргумент `AddSingleWheelParticles` (±1 по знаку наклона;
  у машины — по стороне) порт не передаёт: оракул всегда давал 1.0 в прямых вызовах; в случаях
  `bike` он идёт из exe и расхождений нет.
- BMX (ошибка 331): `CBmx::PreRender` (0x6C0810) сам вызывает `AddSingleWheelParticles` (0x6C0AFD) —
  прежняя запись «не зовёт напрямую» была ошибкой, и велосипеды не оставляли следов. Цикл
  0x6C0962..0x6C0B10 совпадает с мотоциклетным (тот же порог 1.0 по 0x8714BC, сдвиг 0.8, ±1 по
  наклону, кровь и грязь), кроме флага «без дыма» (4): у BMX он у переднего колеса всегда, у
  заднего — пока заднее колесо заблокировано (`wheelStates[1] == 3`, 0x6C0A0C). Флаг 4 действует
  только на состояние «занос» (2): у BMX переднее колесо в заносе не оставляет ни дыма, ни следа,
  заднее — оставляет; заблокированное колесо (3) оставляет след всегда. Поэтому условие заднего
  колеса (`== 3`) на поведение не влияет; оно перенесено как есть. Выхлопа и дыма повреждения
  у `CBmx::PreRender` нет. Ширина следа BMX — 0.07 (`CBmx::FindWheelWidth`).
- Средние колёса (5 и 6) берут ширину следа как `FindWheelWidth(index & 1)`: 5 — заднее, 6 —
  переднее; так в exe.

## Что не перенесено

Каждый пункт пишется в лог один раз (`LogSaVehicleFx`, «VehicleFx: not ported: …»):

- звук искр колеса на диске (`AudioEngine.ReportCollision`);
- `CVehicle::MakeDirty` (0x6D2BF0): уровень грязи машины (его никто не рисует);
- точки колёс машины на рельсах (STATUS_SIMPLE, 0x6AAE48) из рам колёс.

Без лога (не вызываются из перенесённого кода):

- источник кровавых следов — `CPed::DeadPedMakesTyresBloody` (0x6B4200) → 0x6AE0D0: там же толчок
  машины на теле и вибрация; флаги `wheelBloody` в `VehicleState` есть, но их никто не ставит;
- искры столкновений (`dmgDrawCarCollidingParticles` 0x6A6DC0, событие `CollidingParticles` CarDamage);
- PreRender вертолётов, самолётов и лодок;
- `CReplay` (проверка режима воспроизведения в RegisterOne).

## Хост

- `StepVehicleFx` — после `StepExplosions` (в его конце `Fx_c::Update`): `CSkidmarks::Update`, затем
  частицы PreRender каждой машины и мотоцикла. В exe PreRender идёт при отрисовке после
  `CGame::Process`; новые частицы двигает следующий шаг FX — порядок тот же. Шаг 30 Гц: PreRender
  раз за шаг, `m_FrameCounter` — счётчик шагов.
- Частицы — в статические системы `Fx_c` (`CreateFxSystem(name, origin, nullptr, true)`, не
  играются), как кровь. Дым перегрева — система с матрицей машины как родительской; хост обновляет её каждый шаг
  (`SetVehicleFxParent`). Машины — те же, что у `SyncPedVehicles`: тестовая, трафик, машины скриптов.
- Следы — одна `UProceduralMeshComponent`, полосы из `Skidmarks::Strip`, обе стороны, материал
  частиц с `textures/particle/particleskid.png` (повтор по v).
- Пустышки модели: `exhaust`, `engine`; второй выхлоп (`DUMMY_EXHAUST_SECONDARY`, 11) — `miscPosA`
  (у NRG-500); `m_anExtras[0]` — `Components.first`.

Явные отклонения хоста:

- `rand` — `FMath::Rand() & 0x7FFF`.
- id следа — номер машины в хосте · 8 + колесо (в exe `this` + колесо; на поведение не влияет).
- `bOffscreen` не отслеживается: машина считается на экране.
- `TheCamera.IsSphereVisible` — проверка сферы по боковым плоскостям камеры FX-хоста.

## Проверено

Ошибка 65, вторая сессия (2026-11-24): выхлоп (`AddExhaustParticles`), дым и огонь повреждённой машины
(`AddDamagedVehicleParticles`, `fire_car` в `ProcessCarOnFireAndExplode`), пыль и вода колёс
(`AddWheelDirtAndWater`) уже были перенесены и сверены; добавлены брызги дождя на кузове и колёса
мотоцикла. Вспышек выхлопа (backfire) в exe нет: строк `backfire` нет, `AddExhaustParticles` создаёт
только дым `prt_smokeII_3_expand` (под водой — `prt_bubble`), других частиц выхлопа exe не создаёт. Пустышка `exhaust` есть в glb (`admiral.glb`:
`"dummy":"exhaust"`) и доходит до `Model.exhaust`.

Оракул после второй сессии: **27000 случаев (по 3000 каждого из 9 видов, новые `rain` и `bike`) —
0 расхождений**; в 730 случаях `rain` и 91 случае `prerender` есть капли, в 722 случаях `bike` —
частицы колёс. Поломки: **30 из 30** замечены (8 новых; старая «exhaust up to 140 km/h» раньше не запускалась — её текст встречался дважды, теперь однозначен). Модель столкновений в оракуле — сгенерированные сжатые вершины и треугольники
(`GetColModel` идёт в `m_pColModel` модели). В игре не проверялось (сборка Unreal и запуск — у
координатора).

- Оракул `tools/prepare_vehicle_fx_oracle.py` (`vehicle_fx_executable_comparison`, CMake
  `-DSA_VEHICLE_FX_EXE=<gta_sa.exe>`, `surface.dat` и `surfinfo.dat` из `content/data` рядом с exe
  читает загрузчик самого exe): настоящие `CSkidmarks::RegisterOne` / `Update` / `Render`,
  `AddSingleWheelParticles` со всеми `Fx_c::AddWheel*`, `AddSparks`, `FindWheelWidth` и запросами
  поверхностей, `AddExhaustParticles`, `AddDamagedVehicleParticles` и блок `CAutomobile::PreRender`
  0x6AADCF..0x6AB350 на случайных машинах. Сравниваются побитово все частицы с аргументами, вызовы
  систем FX, все `rand`, флаги кровавых колёс и все 32 следа. Последний прогон: **21000 случаев
  (по 3000 каждого вида) — 0 расхождений**.
- Поломки (`tools/mutation_check.py tests/mutations/vehicle_fx.json`): **21 из 21** замечены
  (в первом прогоне одна поломка оказалась эквивалентной, одна не собиралась; обе заменены
  настоящими и замечены отдельным прогоном).
- `vehicle_fx_comparison` без аргументов — проверки без данных.
- Цель `SaUnreal Win64 Development` собирается.

Не проверено: `BikePreRenderParticles` оракулом не сверялся (по листингу, та же логика выхлопа);
частицы пыли и песка попадают в оракул реже (их режут качество и дистанция). В игре (упакованная игра main + этот exe, `-RenderOffscreen`): сценарий `vehicle-fx-skid` (газ,
руль, тормоз на грунте) — за 15 с 1919 частиц, 9 следов (79 частей); `vehicle-fx-damaged`
(здоровье 400, стоит) — `overheat_car` создан, 172 частицы (дым и выхлоп). Оба прошли. На снимке
повреждённой машины виден слабый дым над капотом; на снимке заноса камера смотрит на машину спереди и
следов в кадре нет — сами полосы глазами не проверены. Картинку с оригиналом не сравнивали. Материалы
частиц (`tools/ue_fx_materials.py`) в пакете main не проверялись этим прогоном.

Ошибка 331 (2026-12-02): в оракул добавлен вид `bmx` (блок 0x6C0962..0x6C0B10, модели 481, 509,
510, слот `FindWheelWidth` CBmx): **30000 случаев (10 видов по 3000) — 0 расхождений**. Поломки
правила BMX и мотоцикла: **3 из 3** замечены (флаг мотоцикла на заднем колесе, BMX без флага на
переднем, «заблокировано» прочитано как «занос»); поломка «заднее колесо BMX никогда без дыма»
эквивалентна (см. выше) и в список не вошла. Сценарий `bmx-skidmarks` (разгон 8 с, тормоз 3 с,
ждёт строку журнала со следами) добавлен; запуск — у координатора.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_VEHICLE_FX_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target vehicle_fx_comparison
build/headless/Release/vehicle_fx_comparison.exe build/headless/vehicle_fx_oracle/fixture.txt "%SA_GAME_DIR%/content/data"
python tools/mutation_check.py tests/mutations/vehicle_fx.json --build-dir build/headless --target vehicle_fx_comparison -- build/headless/Release/vehicle_fx_comparison.exe build/headless/vehicle_fx_oracle/fixture.txt "%SA_GAME_DIR%/content/data"
```
