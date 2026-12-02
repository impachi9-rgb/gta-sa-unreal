# Следы пуль (CBulletTraces), баг 319

Источник истины — gta_sa.exe 1.0 US; gta-reversed — только карта имён.

## Что в exe

| Функция | Адрес | В порту (`BulletTraces.h/.cpp`) |
| --- | --- | --- |
| `CBulletTraces::Init` | 0x721D50 | `BulletTraces::Init` |
| `AddTrace(start, end, radius, lifetime, transparency)` | 0x723750 | `BulletTraces::AddTrace` (первая) |
| `AddTrace(start, end, weaponType, entity)` — его зовёт `CWeapon::DoBulletImpact` | 0x726AF0 | `BulletTraces::AddTrace` (вторая) |
| `Update` (из `CSpecialFX::Update` 0x726AA0) | 0x723FB0 | `BulletTraces::Update` |
| `Render` (из `CSpecialFX::Render` 0x726AD0) | 0x723C10 | `BulletTraceGeometry` + `kBulletTraceIndices` |
| `CAEFrontendAudioEntity::AddAudioEvent`, события 27..30 | 0x4DD4A0 (0x4DDE5A..0x4DE1D3) | `AudioFrontendEntity::AddAudioEvent` |

- Пул из 16 следов (0x2C байт, 0xC7C748). Свободный слот — первый; нет свободного — след не
  сохраняется, но звук всё равно считается. При 10 и более живых следах время жизни делится на 4,
  при 5..9 — на 2 (`_ftol`, усечение).
- Вызов из `DoBulletImpact`: если стрелок — пед игрока или машина игрока и режим активной камеры
  34, 7, 46, 8, 51, 42, 39, 40, 52, 45 (снайпер, ракеты, вид от первого лица), а скорость игрока (его
  машины, если есть) меньше 0.05 — следа нет. Иначе след начинается в случайной точке линии
  (`rand · 1/32767 · длина`), длина — остаток, но не больше `rand · 1/32767 · 3 + 2` (третий `rand`,
  только когда остаток длиннее первой пробы). Радиус 0.01, 300 мс, прозрачность 70.
- Звук пролёта: линия пересекает плоскость камеры (`m_mCameraMatrix`, вперёд) в пределах 2 м от
  оси камеры → `ReportFrontendAudioEvent(27..30, 20·log10(1 − d/2), 1)`: справа — 28 (начало
  впереди) или 27, слева — 30 или 29. Порядок сложений в скалярных произведениях — как в
  инструкциях (0x7238F7..0x723A6F).
- Frontend: банк слота 42 (28..31), не чаще раза в 5 кадров; после 11 звуков, когда в слоте ничего
  не играет, грузится следующий банк. Звук `rand(0..2)`, позиции (∓0.1, ∓1, 0), разброс скорости
  0.03125, флаги 7.
- `Render`: хвост `end − dir · len · t`, где `t = 1 − возраст/время жизни`; ширина `t · radius` по
  `normalize(cross(normalize(start − камера), dir))`; цвет 0xFFFF80, непрозрачна только вершина
  конца (`_ftol(transparency · t)`); 4 треугольника, без отсечения граней, альфа-смешение, z не
  пишется, текстуры нет.

## Хост (`SaBootstrapBulletTraces.cpp`, лог `LogSaBulletTraces`)

- `BulletImpactOfShot` (единственный путь `DoBulletImpact`) передаёт `ImpactCall::Trace` в
  `AddShotTrace`: и выстрелы игрока, и выстрелы педов скрипта (drive-by). Камера — нарисованная
  последней (`DrawnCamera*`, `right = forward × up`). Звук пролёта — в `CAudioEngine`.
- `Update` — раз в 30-кадровый кадр после `StepMissionSystems` (как `CSpecialFX::Update`).
- Рисование — каждый кадр одним `UProceduralMeshComponent` (материал частиц с белым текселем,
  как треугольник цели мыши), время — между двумя последними шагами (`Alpha`).
- След, чей возраст уже не меньше времени жизни, не рисуется: в exe `Update` идёт перед `Render`
  в каждом кадре, а здесь `Update` реже кадров.

## Проверка

- `bullet_traces_behavior` + `tools/prepare_bullet_traces_oracle.py`
  (`-DSA_BULLET_TRACES_EXE=<gta_sa.exe>`): настоящие 0x726AF0 (с 0x723750, `Normalise`, `log10`,
  `_ftol`), 0x723FB0 и 0x723C10 (с `CrossProduct`) в Unicorn, слово управления x87 0x7F; 8500
  сцен (4000 добавлений, 1500 `Update`, 3000 `Render`): **0 расхождений**, 222 звука пролёта.
- Мутации: порог «10 живых» `>`, номера событий 27/28, непрозрачная вершина, `<=` в `Update` —
  пойманы (27..2950 сцен); порядок сложения в `start·right` и `<` → `<=` у длины следа — не
  пойманы (не меняют бит в сгенерированных сценах).
- События 27..30 frontend — без оракула (последовательность уже сверенных вызовов менеджера звуков).
- Не проверено: вид следов в Unreal, громкость пролёта на слух.
