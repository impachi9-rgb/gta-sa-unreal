# Реактивный ранец (CTaskSimpleJetPack)

Задача `TASK_SIMPLE_JETPACK` (0x517, `GetTaskType` 0x67B5B0) из gta_sa.exe 1.0 US. Ядро —
`Source/SaGameCore/Public/JetPack.h`, `Private/JetPack.cpp`; хост —
`Source/SaUnreal/Private/SaBootstrapJetPack.cpp`; оракул — `tools/prepare_jetpack_oracle.py`
+ `tests/jetpack_comparison.cpp` (CMake-опция `SA_JETPACK_EXE`). Разблокирует строку 64
(Jetpack) бага 218.

## Адреса

| Функция | Адрес | В порте |
|---|---|---|
| конструктор | 0x67B4E0 | `JetPackTask::Make` (чит и пикап: высота 10.0, зависание 0) |
| `ProcessPed` | 0x6801F0 | `JetPackTask::ProcessPed` |
| `ProcessAnims` | 0x67B5C0 | внутри `ProcessPed`; бленд IDLE / `SetRealMoveAnim` — хост |
| `ProcessControlInput` | 0x67E7B0 | `JetPackTask::ProcessControlInput` |
| `ProcessThrust` | 0x67EF20 | `JetPackTask::ProcessThrust` |
| `MakeAbortable` | 0x67E6E0 | `JetPackTask::MakeAbortable` (без события) + правило в хосте |
| `DropJetPack` | 0x67B660 | `JetPackTask::DropJetPack`; пикап — `CreateJetPackPickup` + `Pickups::CreatePickupCoorsCloseToCoors` (0x458A80) |
| `RenderJetPack` | 0x67F6A0 | `RenderJetBalls` (углы шаров, `m_fPrevHeading`), модель — хост |
| `DoJetPackEffect` | 0x67B7F0 | `UpdateFxKeyTime`; системы FX — хост |
| `ApplyRollAndPitch` | 0x67B720 | `RollAndPitch` (углы бёдер); в хосте не применяется |
| `CPhysical::ApplyMoveForce` | 0x5429F0 | `JetPackApplyMoveForce` |
| `CAEPedAudioEntity::TurnOnJetPack` / `TurnOffJetPack` / `UpdateJetPack` | 0x4E28A0 / 0x4E2A70 / 0x4E0EE0 | `JetPackAudio` (параметры), `AudioPedEntity::TurnOnJetPack` / `TurnOffJetPack` / `UpdateJetPack` (звуки) |
| `CAEPedAudioEntity::StopJetPackSound` / `UpdateParameters` (ветка ранца) | 0x4E1120 / 0x4E1180 | `AudioPedEntity::TurnOffJetPack` / `UpdateParameters` |
| `CCheat::JetpackCheat` | 0x439600 | `FSaCheats::GiveJetpack` → `StartJetPack` |
| пикап ранца | `GivePlayerGoodiesWithPickUpMI` | событие `PickupEventKind::JetPack` → `StartJetPack` |

Константы читаются из exe (0x8D2F38..0x8D2F88, 0x863984, 0x8AE5F0..0x8AE640); множитель
скорости звука 0xB613B0 = 0.93 − 1.0 пишет статический инициализатор CRT 0x84C7E0, глобал
0xB61384 (смещение громкости) никто не пишет — 0.

## Где gta-reversed расходится с exe (порт следует exe)

- `ProcessThrust`: ограничение z = 0.75 стоит на **сумме** наклонённого вектора, а не на его
  передней части; ослабление полной тяги — `1 − (z − (земля + 100)) × 0.05` (на 20 м, не на
  100); тормозная сила умножается на массу.
- `ProcessControlInput`: в мышином режиме курс — `atan2(−a, b)` от фронта камеры, а при взгляде
  не вперёд фронт **инвертируется** (а не вычитается π); без мыши интерполяция угла тяги идёт
  каждый шаг, а не только при повороте; прямая тяга без мыши — только `GetAccelerate` (без
  `GetPedWalkUpDown`); у толчка от выбранного объекта делитель `max(0.1, dist)`, множитель
  `(1 − dist / порог) × 3`, и сила умножается на массу и шаг; стоя, с кнопкой прицеливания или
  выбранным объектом курс берётся через `GetRadianAngleBetweenPoints − ориентация камеры` и
  `LimitRadianAngle` (не `atan2` стика).
- `RenderJetPack`: поворот курса прибавляется к углу шара 1 и **вычитается** у шара 2; при
  торможении x второго шара — `sin × −45`.
- `DoJetPackEffect`: ключевое время растёт при `m_nThrustFwd != 0 || strafe != 0` и
  сбрасывается в 0 при создании системы; смещение (0, 0, −0.15).
- `UpdateJetPack`: скорость звука 0 — `|sin| × (0.93 − 1) + 1` по несохранённому синусу;
  звука 2 — `(|sin| × 0.2 + 1) × mult` по сохранённому.

## Что сверено

Оракул: 6000 последовательностей по 1–6 шагов (21 031 шаг, 925 954 сравнения), `ProcessPed`
целиком в Unicorn (`ProcessControlInput`, `ProcessThrust`, `DropJetPack`, `MakeAbortable`,
`ApplyMoveForce`, `GetRadianAngleBetweenPoints`, `LimitRadianAngle`, CRT `pow` по пути SSE2,
`UpdateJetPack` на трёх фальшивых звуках): 0 расхождений бит в бит — скорость, курс, доля
бленда, все поля задачи, флаги, вызовы оружия/звука/FX/пикапа, параметры звука. Мутации
(`tests/mutations/jetpack.json`): поймано 11 из 12; пропущено двойное округление в затухании
скорости (на 21 тыс. шагов не встретилось ни разу).

Не сверено оракулом: `RenderJetBalls` (в режиме торможения деление времени на 79.577 считается
в double — только для отрисовки), `UpdateFxKeyTime`, `RollAndPitch`, `TurnOnJetPack`
(в оракуле заглушка-счётчик). Поведенческие тесты без exe — `jetpack_behavior`.

## Хост

- Старт: чит, пикап, `-SaJetPack`. Как `CEventScriptCommand` ставит задачу, не перенесено:
  старт ждёт окончания задач прыжка/падения (`CPedIntelligence`), в машине не стартует.
- Шаг: `StepJetPack` внутри `ProcessWorldFrame` после `PedIntelligence->Process`; PlayerOnFoot не
  идёт (`Tasked`), курс поворачивает `CalculateNewHeading`. Флаги `taskJetPack` (PlayerControl),
  `jetPack` (камера, смена оружия, пикапы) выставлены.
- Стрельба: `UpdatePedWeapons` идёт и в полёте, если оружие мгновенного попадания целится рукой
  (условие `ProcessControlInput` 0x67E7E5). Порядок — до шага ранца, как у PlayerOnFoot в хосте.
- Оружие: `RemoveWeaponWhenEnteringVehicle(1)` на первом шаге, `ReplaceWeaponWhenExitingVehicle`
  при снятии.
- События: `defaultTaskAbortable` ped-интеллекта = правило `MakeAbortable` для события урона
  (мёртв и стоит/в воде); если ответ всё же занял слот — `MakeAbortable` и конец полёта.
- Модель: `content/weapons/jetpack.glb` на матрице Spine1 (+0xC0 массива иерархии), сдвиг
  (0.1, 0.08, 0) и 90° вокруг y до неё (оба `PRECONCAT`). Шары `jetball1/2`: матрица кадра
  заменяется поворотом вокруг x (`REPLACE`), затем к ней слева приписывается поворот вокруг y
  (`PRECONCAT`), позиция кадра (+0x40) сохраняется — то есть вершина шара сначала
  поворачивается вокруг y, потом вокруг x, потом переносится в точку кадра. Кадры в glb есть:
  (±0.387, −0.229, 0.175) в осях GTA (glTF `matrix` узла, (x, y, z) → (x, −z, y)). Загрузчик
  оружия запекает вершины в систему клампа и теперь хранит матрицу узла
  (`FSaWeaponPart::NodeToClump`), хост возвращает вершины шара в систему его кадра.
- Освещение: `CPed::Render` (0x5E7680) рисует ранец внутри `SetupLighting` педа, как оружие в
  руке; геометрия DFF — флаги 0x10037 (без `PRELIT`), у материала нет расширений (ни MatFX
  env map, ни спекуляра), `surfaceProperties` 1/1/0. Хост красит вершины `LightPedVertex` по
  светам педа (`M_GtaPedVertex`), как `PlaceWeaponModel`.
- Звук: три петли запрашиваются через `FSaAudio::PlayerJetPackOn/Update/Off` на сущности CJ
  (`AudioPedEntity`). `CAESound::Initialise(слот, звук, сущность, позиция педа, −100, 1, 1, 1, 0,
  0, 0, 0)`, затем `m_fSpeed = 1` и флаги `SOUND_REQUEST_UPDATES` (4); банк не проверяется — играет
  то, что лежит в слотах 19 (bank 138 GENRL_VEHICLE_GEN, звук 26), 5 (оружие, звук 10) и 0
  (frontend game, звук 0). `UpdateParameters` двигает петли за педом и забывает закончившиеся.
  Лог: `Audio: jetpack on, N of 3 loops`, с `-SaAudioLog` раз в 30 шагов громкости и скорости.
- FX: две системы `jetpack`; `FxSystem_c::SetMatrix` и `CopyParentMatrix` в порте FX нет —
  родитель системы — мировая матрица шара.

## Не перенесено (логируется один раз: `JetPack: <что> is not ported.`)

- `ApplyRollAndPitch` в хосте (качание ног);
- `CPlayerPed::m_pTargetedObject` (толчок от выбранного объекта; в ядре есть);
- `CCamera::GetLookDirection` (всегда «вперёд»); `CalculateGroundHeight(ENTITY_BB_TOP)` заменён
  землёй коллизии под камерой, как в стриминге;
- `MakeAbortable` для события огня и событий с приоритетом ≥ 63;
- запуск через `CEventScriptCommand` (обрыв прыжка/падения), ранец в машине.

## Баг 251 (2026-11-24)

- Белый ранец: хост создавал материалы без текстуры. Теперь у каждой части — растр модели
  (`Jetpac8bit128` из `jetpack.glb`) через `SaMakeWeaponTexture`, как у оружия в руке.
- Ранец сразу надевался снова: `CreateJetPackPickup` клал пикап в точку CJ. В exe
  `DropJetPack` берёт точку из `CPickups::CreatePickupCoorsCloseToCoors` (0x458A80): случайный
  угол `rand() & 0xFF` × 2π/256, 1.5 м от CJ, z = земля + 0.5; первые 17 попыток отвергают точки
  ближе 2 м к игроку (а при 1.5 м от самого CJ это все), затем принимается точка с чистым лучом
  к CJ (здания; машины и объекты — только до 16-й попытки), после 32 — точка CJ + 0.4 по z.
  Игрок подбирает пикап с √1.8 ≈ 1.34 м (`CPickup::Update`), так что стоящий CJ его не берёт.
  Отдельной задержки «не подбирать, пока игрок не отойдёт» в exe нет: её роль играет расстояние.
  Портировано в ядро, сверено оракулом пикапов (см. `docs/notes/pickups.ru.md`).
- В сценарий `jetpack-drop-pickup` добавлены запреты: повторный старт от пикапа и строка о
  ненайденной текстуре.

## Баги 282–284 (2026-11-25)

- 282, «турбины выворачиваются»: хост вращал шары вокруг начала координат ранца, а не вокруг
  их кадров, поэтому при тяге вперёд/назад (поворот вокруг x до ±90°) сопла описывали дугу
  радиусом ~0.3 м и уходили к плечам. Углы (`RenderJetBalls`) и порядок поворотов были верны,
  сверено по 0x67F6A0 и `RwMatrixRotate` 0x7F1FD0/0x7F1D00 (поворот против часовой стрелки,
  как `FQuat`; `PRECONCAT` = новая матрица слева).
- 283, освещение: ранец рисовался `M_GtaPedVertex` без цветов вершин; теперь — свет педа.
- 284, нет звука: петли не запрашивались; портированы (см. «Хост»). Тест
  `jetpack_audio_game_data` (`tests/jetpack_audio_behavior.cpp`, нужен `SA_AUDIO_GAME_DIR`): слоты,
  звуки, начальные громкости, запись громкости/скорости, следование за педом, выключение,
  повторное включение, `Terminate`. Мутации: 4 из 4 пойманы (нет `SetPosition`, звук 25 вместо
  26, скорость не пишется, нет `StopSoundAndForget`). Формулы громкости и скорости по-прежнему
  сверяет оракул `jetpack_executable_comparison` (прошёл).
- Сценарий `jetpack-sound-nozzles` (visual): зависание, тяга вперёд (W) и назад (S), строки
  звука в логе, кадры `jetpack-nozzles_t*.png` каждые 2 с, WAV `build/scenarios/jetpack.wav`.

## Баг 302 (2026-11-25): поза при стрельбе в полёте

Кадры оригинала (`tools/jetpack_302_shots.txt`, `build\original-frames\302\` главного checkout;
порт — `302\port\`): CJ на ранце с пистолетом, Tec-9 и Uzi, зависание, тяга вперёд, прицел и
огонь, сзади и сбоку. У оригинала левая кисть всегда на рукояти рычага ранца (`Jetpack_Idle`),
правая рука без прицела висит с оружием, с прицелом вытянута (IK руки, `colt45_fire` ключует
только правую руку, Spine1 и правую ключицу). У порта обе руки висели: хост не передавал
`GetTaskJetPack` в `CPlayerPed::ProcessAnimGroups` (0x609998 → группа `playerjetpack`, 0x46),
CJ летал с обычным idle. Исправлено (`SaBootstrapWeaponAnims.cpp`); после исправления кадры
сбоку совпадают по позе (`jetpack-hover-side`, `jetpack-shoot-side`). Какие оружия остаются в
руке — `RemoveWeaponWhenEnteringVehicle(1)`, было портировано раньше; оригинал с Tec-9 и Uzi
стреляет так же одной рукой.

Не сверено: тяга вперёд с огнём и Tec-9/Uzi у порта (кадры оригинала есть, сценарии порта —
только пистолет); кадры сзади у оригинала сняты с камерой сцены `aim`, у порта — с камерой
следования, ракурсы близкие, не те же; FrameCapture держит CJ в точке, поэтому у оригинала он
стоит на земле (z игрока — центр педа), у порта висит в воздухе — поза та же.

## Не проверено

Unreal-сборка, пакет и запуск игры не делались (по правилу «пишем сейчас, проверяем раз»).
Сценарии `jetpack-cheat-fly` и `jetpack-drop-pickup` добавлены, но не запускались; кадров
оригинала нет.
