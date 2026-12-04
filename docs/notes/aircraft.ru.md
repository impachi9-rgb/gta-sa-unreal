# Самолёты и вертолёты: что есть и чего нет (сессия aircraft)

Эталон — gta_sa.exe 1.0 US (SHA-256 `237dcd1b…0e059`). Модели полёта CPlane и CHeli уже
перенесены и сверены оракулами раньше (`planes.ru.md`, `heli.ru.md`); здесь — что добавлено
этой сессией и что осталось.

## Камера: Process_FollowCar_SA для всех типов (перенесено)

Раньше `FollowCamera::ProcessFollowCar` всегда брал константы автомобиля. Теперь:

- `FollowCarCameraType` (**0x524624..0x5246C6**) выбирает строку CARCAM_SET: RC-машины
  (441, 464, 564, 594) → 5, RC-вертолёты (465, 501) → 6, класс +0x590 = 9 (мотоцикл, BMX) → 1,
  подтип +0x594: квадроцикл 2 → 1, вертолёт 3 → 2, самолёт 4 → 3 (Hydra с соплом
  +0x86C ≥ 3000 (0x8D33C8) → 2, Vortex → 0), лодка 5 → 4, остальное → 0.
- Таблица **0x8CC600** целиком, 7 строк × 15 float (`kCarCamSet`); таблица наклона зума
  **0x8CC41C/0x8CC430/0x8CC444** по всем 5 колонкам GetArrPosForVehicleType (раньше — только 0).
- Ветки по типу: вертолёт (вид Heli, статус ≠ 8) смотрит на точку `0.6·boxTop` вдоль своей оси up
  вместо подъёма над высокой машиной (**0x5249E6**); подъём камеры мотоцикла/квадроцикла с
  пассажиром по 0.02 за шаг до 0.4 высоты бокса (**0x524911**, раньше всегда 0);
  множитель 0.65 истории на зуме 1 только для типов 0 и 1 (**0x524ABA**); расширение FOV со
  скоростью только для подтипов 0 и 9 (**0x524B0B**); «взгляд над крышей» не для мотоцикла с
  < 4 колёс на земле, вертолёта и самолёта в воздухе (**0x5250F5**), его поправка крена — только
  класс 0 (**0x5252DD**); наклон от руля вверх/вниз — только тип 0 (**0x52553F**); у вертолёта и
  самолёта мышь отключает флаг mouse flying 0xC1CC03, а не mouse steering (**0x525639**);
  подъём к целевому наклону — только типы 0/1 (**0x52593E**, колёса +0x960 / +0x804);
  строки коллизии SetColVarsVehicle **0x50CCA0**: 9 (типы 0 и 4), 12, 15, 18, 21, 24 + зум.
- CameraColDetAndReact **0x52034B**: для игнорируемой машины не-автомобильного подтипа
  (вертолёт, самолёт, мотоцикл, лодка) радиус сферы ограничен наименьшей полуосью бокса модели,
  а не нижней точкой сфер (та ветка — только подтип 0, **0x520217**).
- Хост: `FollowCarVehicle.vehicleType` теперь класс как в exe (вертолёт и самолёт — 0, раньше 3/4),
  добавлен `vehicleSubType` (BMX 10, monster truck 1). Квадроцикл и сопло Hydra хостом не
  передаются (их нет в порте): Hydra получает камеру самолёта всегда. Лог
  `Camera: follow car type N (model M)` при смене типа.

Это меняет и камеру мотоциклов/лодок (их строки таблицы и коллизия) — по exe.

Не перенесено: ветка прицепа (**0x52478C**), взгляд пассажира при drive-by (**0x525749**, задача
0x51D у +0x464), mouse steering/flying (меню-опции остаются выключенными в хосте: сами
управления мышью не перенесены, иначе мышь просто перестала бы вращать камеру).
Кинокамеры вертолёта/самолёта (0x526AE0, 0x526C80) по-прежнему не перенесены.

### Проверено

`tools/prepare_follow_car_oracle.py` → `tests/follow_car_comparison.cpp`, CMake
`SA_FOLLOW_CAR_EXE` (cmake/FollowCar.cmake). Исполняет сам 0x5245B0 в Unicorn с синтетической
машиной: 6000 случайных кадров по 13 видам машин и 36 последовательностей по 120 кадров
(вертолёт, самолёт, Hydra, RC-вертолёт, машина, мотоцикл, лодка, квадроцикл, Vortex),
сравнение 38 полей состояния камеры побитово. Заглушки: GetColModel, GetVehicleAppearance,
GetHeightAboveRoad, ApplyVehicleCameraTweaks (1, 1, 0), AimWeapon* (правый стик),
GetActiveTask (задача вождения или выхода), CameraVehicleModeSpecialCases, ImproveNearClip; конус коллизии
всегда «без попадания». **10 320 кадров совпадают побитово** (все 38 полей).

Оракул впервые сверил камеру машины с exe и нашёл ошибки и в прежнем автомобильном порте
(исправлены, это не отклонения): в оракуле сначала было ~7400 расхождений.

- x87 при PC=24: `frontBeta` (0x524E3D) и `1 − pow` (0x5253C7) округляются до float; дальняя
  точка истории умножает неокруглённый FSIN (0x525CA1), а cos цели берётся из float
  (0x525C4F); в «взгляде над крышей» произведения округляются перед суммой (0x5252BE, 0x525360),
  а asin получает неокруглённый |sin| из ST0 (0x5251FC → 0x821E70).
- `GetATanOfXY` 0x53CC70 — октантный, не atan2: взят готовый порт из CarAI.cpp.
- Порог скорости 0x863244 = 0x3D23D70B (на ulp больше 0.04f), сумма квадратов x+y+z.
- Флаг handling 0x20000 отключает стик только у класса 0 (0x5254F6).
- Наклон от руля вверх/вниз требует активной задачи водителя (не выход, 0x525583).

Порча порта (временные правки, исходник восстановлен): 8 из 8 пойманы — точка цели
вертолёта, строка коллизии вертолёта, условие FOV, множитель 0.65, alphaMax самолёта, порог
сопла Hydra, флаг mouse flying, пропуск «над крышей» у вертолёта.

`--trace LINE` генератора печатает каждое float-сохранение функции для строки фикстуры: так
искались расхождения выше.

Повтор:

```powershell
cmake -S . -B build/headless -A x64 "-DSA_FOLLOW_CAR_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target follow_car_comparison
ctest --test-dir build/headless -C Release -R follow_car
```

Не проверено: сборка Unreal, сценарии `camera-heli` / `camera-plane` (добавлены, не
запускались), вид в игре.

## Прожектор и стрелок полицейского вертолёта (перенесено)

`HeliSearchLight.h/.cpp`: **CHeli::ProcessControl 0x6C7050**, участок **0x6C705E..0x6C77EC**
(после CAutomobile::ProcessControl, до SendDownSwat):

- гудок переключает m_bSearchLightEnabled (+0xA11); под крышей (флаг +0x40 0x20000000) или где
  не идёт дождь (PlayerNoRain) интенсивность 0;
- выбор цели: тип +0x3BA = 0x28 (полиция) — сущность игрока, если он не летит (подтип машины не
  3/4), и стрелок; 0x27 — сущность слежения +0x41C при флаге +0x988 бит 1; полицейский Maverick
  (497) игрока со включённым светом — точка на 10 м вперёд и 30 м вниз; флаг +0x40 0x100 гасит;
- история цели раз в секунду (+0x9C0/+0x9D8, время +0x9F0), с упреждением 100 шагов скорости;
  луч идёт между 2-й и 3-й точками (отстаёт на 1–2 с); интенсивность 1 до 40 м по горизонтали,
  0 после 60, линейно между;
- стрелок держит цель, пока свет ≥ 0.9 и цель в 7 м от луча; ожидание по розыску: 0–2 — 999999 мс,
  3 — 10000, 4 — 5000, 5 — 3500, 6 — 2000 (> 6: exe берёт биты float со стека как int — повторено),
  NoPolice — пополам, игрок в машине — 5000; флаги розыска +0x1E & 7 сбрасывают; на первом шаге
  после ожидания проверка видимости пушка (матрица·(0, 3.5, −1)) → цель; выстрел
  FireOneInstantHitRound(начало, конец, 20) с разбросом ±2.56 м, следующий через 150 мс или
  (15 %) 400 мс; SayPedless при розыске > 0.
- CHeli::PreRender **0x6C5459..0x6C54F7**: источник матрица·(0, 3.5, −0.3), только 19..6 ч.

Проверено: `tools/prepare_heli_searchlight_oracle.py` → `tests/heli_searchlight_comparison.cpp`
(`SA_HELI_SEARCHLIGHT_EXE`): 6000 случайных шагов и 30 последовательностей по 400 шагов
(полицейский вертолёт над идущим игроком) — **18000 шагов бит в бит**, 1504 выстрела, 40
проверок видимости. Порча: 11 из 11 поймано.

Хост: `ASaVehicle::StepSearchLight` для вертолёта игрока — только гудок на модели 497 и луч
вперёд; лог `Heli searchlight: on/off`. Не перенесено (лог один раз): отрисовка конуса, короны и
тени (SearchLightCone **0x6C58E0**, RenderAllHeliSearchLights 0x6C7C50); полицейских вертолётов
в порте нет (CHeli::GenerateHeli 0x6C6520, UpdateHelis 0x6C79A0), поэтому стрелок не подключён;
флаги +0x40 хост не ведёт (0). Сценарий `heli-searchlight` добавлен, не запускался.

## Урон, горение, взрыв и починка (перенесено)

Ядро — `CarDamage.h/.cpp` (тот же `CarDamageState`, что у автомобиля: в exe `CHeli` и `CPlane` —
наследники `CAutomobile`, `m_damageManager` у них тот же).

- **CHeli::BlowUpCar 0x6C6D30, CPlane::BlowUpCar 0x6CCCF0** (`sa::BlowUpHeli`, `sa::BlowUpPlane`).
  Чужой вертолёт или самолёт (статус ≠ 0) при первом вызове только получает миссию автопилота
  «crash and burn» (+0x3BA = 58 у вертолёта, 57 у самолёта) и здоровье 0 и выходит; взрывается
  он при следующем вызове, когда миссия уже стоит. RC Raider (465), RC Goblin (501) и RC Baron
  (464) взрываются сразу. У игрока (статус 0) обнуляются скорости и флаги сущности +0x1C & ~0x81;
  самолёт ещё ставит `bDontRender` водителю и восьми пассажирам (ped +0x474 бит 1, событие
  `OccupantHidden`) и гасит `m_bSmokeEjectorEnabled` (+0xA00). Отличия от `CAutomobile::BlowUpCar`:
  нет подброса +0.13 по z, нет `KillPedsGettingIn`, взрыв ровно в позиции машины (тип 7, у RC —
  12) и **никогда не скрыт** (аргумент hideExplosion exe не читает). News Chopper (488) гасит
  `bUseNewsHeliInAdditionToPolice` (только вертолёт).
- **Виртуальный BlowUpCar** (`sa::BlowUpVehicle`, vtable +0xA4) — выбор по подтипу 3/4/прочее;
  через него теперь идут все вызовы внутри `VehicleDamage`, горения и бомбы (раньше вертолёт
  взрывался автомобильной функцией).
- **Горение (ветка ProcessCarOnFireAndExplode 0x6A71CD..0x6A7521).** Ниже 250 здоровья счётчик
  +0x981 один раз запоминает, загорелся ли аппарат в воздухе (`CAutomobile::IsInAir` 0x6A6140:
  флаг +0x40 0x2000, или все 4 сжатия подвески ≥ 1 и ненулевая скорость; 2 — в воздухе). Таймер
  растёт на миллисекунды шага, в воздухе ×0.2 (у RC-моделей 464/465/501/441/564 — всегда полностью);
  после 5000 мс — виртуальный BlowUpCar. Иначе через кадр (`m_FrameCounter & 1 == 0`) частица огня
  (`FireParticle`: 5 `rand` — скорость ±1.5, ±1.5, 0..1, смещение ±2, ±2; у RC ±0.5, 0..0.4, ±0.7 и
  альфа 0.5 при статусе 8, иначе 0.15). Не у игрока (статус ≠ 0 и ≠ 8) и не RC — шанс 3 из 250 за
  шаг на малый взрыв (тип 2); **и после взрыва этого же шага тоже** (статус 5 ≠ 0) — как в exe.
  Игроку после 2500 мс — «fire_large» у двигателя.
- **CPlane::VehicleDamage 0x6CC4B0** (`sa::PlaneVehicleDamage`). Vortex (539) — автомобильная.
  Проверки: `bCanBeDamaged`; не у игрока с флагом +0x40 0x400000 урон только от игрока (обе ветки
  смотрят `m_pDamageEntity`, а не аргумент); от удара (интенсивность 0): пороги
  max(масса/10000, 1)·500 и масса/10000·5000, сила частиц 1; удар педом не ранит; от оружия —
  только 19, 20, 21, 51 (ракеты, огнемёт, взрыв), интенсивность обнуляется. Здоровье −
  интенсивность × множитель handling × доля (как у машины: 1/2, 1/6, 1/12, 2/3, 1/4); упало до ≤ 0 —
  ставится 1. Выше второго порога или здоровье ≤ 1 (было > 0) — `BlowUpCar(this)`. Выше первого
  порога или тяжёлое оружие, масса > 1000, не обломки: ближайшая к удару рама из узлов 12..24 (в
  осях самолёта, `Multiply3x3` 0x59C810), нос (16) с вероятностью 1/2 заменяется крылом 17 или 18;
  `ProgressAeroplaneDamage` 0x6C2460 (по 2 бита на узел в `m_nPanelsStatus`, до 2); статус 1 у
  узлов 16..22 — свободная качающаяся панель (`SetPanel(node, 0, −0.02)`), статус 2 — повреждённый
  атомик; частицы удара; дым «fire_med» у рамы (`SmokeFxCreate`, скорость −5·скорость самолёта),
  `m_nSmokeTimer` = 2000..4000 (+0x9FC).
- **CHeli::Fix 0x6C4530, CPlane::Fix 0x6CABB0** (`sa::FixHeli`, `sa::FixPlane`): сброс
  менеджера урона (у самолёта с флагом модели 0x100 двери 2..5 «нет») и `bIsDamaged`; атомики,
  рамы и колёса exe не трогает.

Хост: `ASaVehicle` теперь создаёт урон и самолётам (раньше нет), ставит `Damage.subType` 3/4;
`vehicleDamage` и `FightDamage` для самолёта зовут `PlaneVehicleDamage`; `BlowUp` — виртуальный
`BlowUpVehicle` (лог `crash-and-burn mission (not ported)`, если аппарат только получил миссию);
`CheatFix` (HESOYAM) — `FixHeli`/`FixPlane`. `FireParticle` и дым логируются (система частиц не
перенесена), `OccupantHidden` — предупреждение (флаг `bDontRender` педа не перенесён).

**Поведение меняется и без новых функций:** вертолёт раньше имел подтип 0 и взрывался как
автомобиль; теперь чужой вертолёт при первом BlowUpCar не взрывается, а получает миссию крушения.
Сама миссия (ИИ падения, `CCarAI` 57/58, взрыв при касании земли в `CHeli/CPlane::ProcessControl`)
**не перенесена** — такой аппарат остаётся с 0 здоровья и горит до 5000 мс таймера.

Проверено: `tools/prepare_car_damage_oracle.py` получил 6 новых видов случаев (`hblow`, `pblow`,
`hfix`, `pfix`, `afire` — горение вертолёта/самолёта с вызовом виртуального BlowUpCar, `pvd` —
`CPlane::VehicleDamage`), узлы 19..24 и новые поля состояния (+0x1C, сжатия подвески, +0x3BA, +0x981,
+0xA00, +0x9F8/+0x9FC, пассажиры с перехватом записи в ped +0x474). `car_damage_behavior` с
фикстурой: **11520 случаев, 0 расхождений** (из них 2520 новых). Порча: 15 из 16 поймано (не
поймано `<` → `<=` при выборе ближайшей рамы: равенство квадратов расстояний в случайных
данных не встречается).

Не перенесено (самолёты/вертолёты): миссии крушения 57/58; `CPlane::ProcessControl` с таймером
дыма (+0x9FC) и случайными отказами; столкновения лопастей вертолёта (**0x6C501D..0x6C5404**);
частицы огня и дыма в отрисовке; оторванные детали (`SpawnFlyingComponent` — только лог, как у
машины); `bDontRender` пассажиров.

## Не сделано (передача)

- **Парашют — частично (см. «Парашют: команды скриптов» ниже).**
- Повреждения самолёта/вертолёта, взрыв, столкновения лопастей (**0x6C501D..0x6C5404**),
  размытый/движущийся винт, mouse flight — см. границы в `planes.ru.md` и `heli.ru.md`.

## Парашют: команды скриптов (перенесено в VM, хост — частично)

В 1.0 US нет `CTaskSimpleParachute`: `CPedIntelligence::GetUsingParachute` 0x6011B0 проверяет
оружие 46 и анимацию группы "parachute", а прыжок ведут streamed-скрипты `player_parachute.scm`
(игрок) и `parachute.scm` (пед) командами, анимациями PARACHUTE и объектом парашюта. Пикап и
модель парашюта (оружие 46) — уже перенесённые пикапы/оружие.

`ScriptCommandsAirborne.cpp` + интерфейс `sa::scm::ScriptAirborne` (`ScriptWorldAirborne.h`) —
16 команд, которых не было (по `tools/scm_script_coverage.py`; 01FB, 04AD, 0604 тем временем
перенесли другие): 0172 GET_CHAR_HEADING (0x47CAA9: рад × 57.29578, < 0 → +360, > 360 → −360;
у педа в машине — курс машины), 04A5 GET_DEAD_CHAR_PICKUP_COORDS, 04D9/04DA запись столкновений
объекта (+0x40 0x10000000, +0xB9 > 0), 05B9 TASK_PAUSE, 068D GET_ACTIVE_CAMERA_COORDINATES
(Source активной камеры), 069B ATTACH_OBJECT_TO_CHAR (поворот ° × π/180, 0x8595EC), 0800
IS_2PLAYER_GAME_GOING_ON (всегда нет), 0815 SET_OBJECT_COORDINATES_AND_VELOCITY, 0818
IS_CHAR_IN_AIR (0x473CB3), 0819 GET_CHAR_HEIGHT_ABOVE_GROUND (z − FindGroundZFor3DCoord), 083C
SET_CHAR_VELOCITY (× 0.02), 083D GET_CHAR_VELOCITY (× 50), 083E SET_CHAR_ROTATION
(SetOrientation в радианах), 08D2 SET_OBJECT_SCALE (+0x15C), 09A2 REMOVE_OBJECT_ELEGANTLY.
Арифметика команд — в ядре, мир — виртуальные методы с нейтральными умолчаниями (лог один раз).

Хост `FSaScriptAirborne` (`SaScriptAirborne.cpp`): для педа игрока — курс (машины или педа),
скорость, ориентация (`SetFrameRotation` = CMatrix::SetRotate), «в воздухе» (`bIsInTheAir`,
стоит — нет), земля под точкой (`CollisionWorld::FindGroundZFor3DCoord`). **Не перенесено**
(умолчания ядра, лог один раз): те же вопросы о скриптовых педах (у них нет физики в хосте),
ветка IS_CHAR_IN_AIR с задачей падения 0xCF (0x473CEB, предупреждение), TASK_PAUSE, координаты
подбора с мёртвого педа, камера, все команды объекта парашюта (прикрепление к педу, масштаб,
скорость, запись столкновений, плавное удаление). Поэтому прыжок с парашютом в игре **не
проверен** и, скорее всего, без купола: скрипт дойдёт до команд объекта и получит умолчания.

Проверено: `script_vm_behavior` (`AirborneCommands`: перевод единиц и вызовы мира),
`script_vm_layouts` против таблицы exe — 885 команд, 0 расхождений; покрытие двух скриптов —
0 неперенесённых команд. Сборка Unreal, игра и сценарий не запускались.


## Вертолёт: presentation helpers (issue #139)

`HeliPresentation.h/.cpp`, источник Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`, `src/Game/Vehicles/Heli.cpp`
(GPL-3.0). Поведение сверено с GTA SA 1.0 US (`237dcd1b…e0e059`).

- `0x6C4320 SetUpWheelColModel`, `0x6C4330 BurstTyre` всегда возвращают false.
- `0x6C4340 ~CHeli`: собственное тело до `0x6C43D8`, без базового
  CAutomobile::~CAutomobile. Для ненулевого массива gun flashes: Kill и Destroy
  каждого ненулевого элемента, delete[] массива, обнуление handle; затем audio
  Terminate независимо от наличия массива. Владелец отдельно уничтожает базовый
  автомобиль. Span содержит ровно GetPlaneNumGuns() элементов; oracle выполняет
  настоящий `0x6D3F30` и передаёт полученное количество как вход порту.
- `0x6C4400 Render`: deadline = time + 3000 с uint32-переполнением, четыре цвета
  модели; static main/tail rotors получают alpha 255, moving main/tail — alpha 0.
  Для нулевого frame обхода нет, для отсутствующего atomic нет SetAlpha.
  Последним вызывается entity render. Значение rotor speed здесь не используется.
- `0x6C4550 SetupDamageAfterLoad` сбрасывает только bit 0 байта damage flags.
- `0x6C4560 InitHelis` обнуляет два heli handles, source/target/radius/brightness
  двух прожекторов и count, разрешает police helis. Unique ID и два флага
  прожектора не сбрасываются. Время следующей генерации и остальные renderer
  fields, не представленные этим API, не входят в сбрасываемое состояние.
- `0x6C45B0 AddHeliSearchLight` записывает source/target, radius/brightness, ID и
  byte flags в текущий slot и увеличивает count. Как у EXE, предусловие — свободный
  slot (count < 2), без молчаливого clamp/drop. Флаги хранятся как uint8, не bool.
- `0x6C4640 PreRenderAlways` — пустой PC stub, имя класса условное: matching
  называет его nullsub_428 и не подтверждает использование.

Сервисы RenderWare/FX/audio/allocation явные, идентичность объектов — переносимые
handles, существующий подход ADR 0202. Нового архитектурного решения нет.

`tools/prepare_heli_presentation_oracle.py`, `tests/heli_presentation_comparison.cpp`:
865 случаев, 0 расхождений (256 Render, 96 cleanup, 128 Init, 128 Add, 256 damage
flags, 1 stub group). Сравниваются итоговые поля, все аргументы и порядок сервисов.
Проверены все damage flag bytes, наличие/отсутствие rotor frames и atomics,
переполнение time, null/ненулевой массив, нулевые и повторяющиеся FX handles,
counts 0/1/2/6 из настоящего GetPlaneNumGuns, оба light slots и metadata после Init.
`tools/heli_presentation_mutations.json` воспроизводит пять смысловых поломок.

### Подключение к хосту (вертолёт)

- Content (`SaVehicleContent.cpp`) больше не выбрасывает moving rotors: каждый
  rotor frame получает `HeliRotor` (0 static_rotor, 1 static_rotor2, 2 moving,
  3 moving2 — порядок CHeli::Render). `ASaVehicle::RenderHeliRotors` в
  `DrawVisual` вызывает `sa::heli::Render` каждый нарисованный кадр; alpha 0
  скрывает компоненты кадра в `ApplyHiddenMeshes` (Render даёт только 0 и 255).
  SetVehicleColours — no-op: цвета уже в материалах со спавна. Deadline
  (`DontUseSmallerRemovalRange`) сохраняется, но удаление машин хоста его не читает.
- Реестр прожекторов: `ASaBootstrapGameMode::HeliLights`. `InitHelis` — перед
  первым шагом (CGame::Init2) и при загрузке (ReInitGameObjectVariables).
  `UpdateHeliSearchLights` перед шагом машин обнуляет count (начало
  CHeli::UpdateHelis 0x6C79A0); перед этим «рендер» (RenderAllHeliSearchLights)
  только логирует содержимое: SearchLightCone 0x6C58E0 не портирован.
  `FinishStep` вертолёта → `HeliSearchLightPreRender` (часы 19..6) →
  `AddSearchLight` (радиус 20, ID = UObject unique id + 11 вместо указателя,
  флаги 1/1). Третий свет за кадр EXE пишет за массив; хост его отбрасывает и
  логирует.
- Полицейский вертолёт теперь передаёт прожектору свой mission (40 —
  gunner), игрока (позиция/скорость FindPlayerEntity, subtype его машины),
  wanted level и флаги +0x1E, NoPolice/PlayerNoRain, line of sight по зданиям и
  rand игры: свет следует за игроком. Выстрел gunner и SayPedless не портированы
  (лог один раз).
- `SetUpWheelColModel`/`BurstTyre` CHeli отвечают false в хосте; `ReleaseResources`
  — в `EndPlay` (gun flashes хост не создаёт).
- Не подключены: `SetupDamageAfterLoad` (нет загрузки vehicle pool),
  `PreRenderAlways` (пустой PC stub без подтверждённого вызова).

Сценарий `air-sea-parts-heli` (не запускался) ждёт `rotor alpha 255 255 0 0`.

Oracle выполняет полный Render с заменой presentation-сервисов; cleanup выполняет
настоящий пролог и тело до базового деструктора, **не подменяет** CAutomobile stub.
Реальный обход RenderWare, материалы, FX/audio destruction, allocator и базовый
деструктор не проверены. Уникальные данные игры/рендерера не перенесены в fixtures.
Новые light cases используют конечные координаты; signaling-NaN преобразования
при FLD/FSTP не входят в контракт.

Consumer существующей системы — вызов `ProcessHeliSearchLight` из `SaVehicle.cpp` и
полицейские вертолёты. Новые `sa::heli` helpers этим production host **пока не
вызываются**. Для подключения нужны UE backend rotor/model visibility, lifetime
FX/audio и пакет прожекторов; текущая отрисовка конуса не появляется от этого PR.
Unreal не собирался/не запускался; build/CTest/audit приведены в PR.
## CPlane: собственный lifecycle и шасси (issue #166)

Источник: Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`, `src/Game/Vehicles/Planes.cpp`
(GPL-3.0), проверенный GTA SA 1.0 US (`237dcd1b…e0e059`).

- `0x6C8E20 CPlane`: Initialise выполняет собственную часть после CAutomobile.
  Нулевые controls/таймеры, script throttle 1, высоты 15/25/20, subtype 4,
  flyer flag кроме Vortex, увеличенный removal range. Сохраняются соседние flags.
  Hydra/Rustler/Cropdust/Stunt, Shamal и Nevada задают разные параметры двери;
  Shamal скрывает первый объект wheel LF, Stunt — wheel LR/RR. Vortex заводит
  bouncing panel только при свободном slot. Для четырёх колёс высота изменяется
  как old - firstModelZ + alternateModelZ. FX/target handles сбрасываются,
  firing rate = 16, Hydra получает переданный nozzle limit.
- `0x6C9140 SetUpWheelColModel`, `0x6C9150 BurstTyre`: всегда false.
- `0x6C9160 ~CPlane`: собственный cleanup до CAutomobile. Ненулевые gun flashes
  сначала Kill, затем Destroy; delete[] массива и обнуление handle. Четыре nozzle
  FX и fire получают только Kill с обнулением. Последним audio Terminate.
  Число flashes разрешается вызывающим кодом; oracle выполняет GetPlaneNumGuns
  (`0x6D3F30`), а не подменяет его.
- `0x6CAB90 IsAlreadyFlying` записывает time - 20000 как uint32, включая wrap.
- `0x6CAC10 SetupDamageAfterLoad` сбрасывает только bit 0 damage flags.
- `0x6CAC20 SetGearUp`, `0x6CAC70 SetGearDown`: выставляют gear angle 1/0,
  wheel status missing/intact и air resistance в оригинальном порядке div/mul.
  Теперь это публичные SetPlaneGearUp/Down; StepPlaneGear вызывает их напрямую.

В прежнем gear коде промежуточный результат сохранялся как float, хотя EXE
держит его в x87 с 24-битной мантиссой и расширенным диапазоном экспоненты.
На добавленных subnormal drag cases старая реализация даёт **3 расхождения**;
существующий Round24 устраняет их. Обычные данные не меняют алгоритм. Это
восстановление поведения EXE, без нового ADR или намеренного отклонения.

`tools/prepare_plane_lifecycle_oracle.py`, `tests/plane_lifecycle_comparison.cpp`:
1217 случаев, 0 расхождений: 96 constructors (8 model branches), 96 cleanup,
384 gear states, 384 таймера, все 256 damage flag bytes и группа constant methods.
Конструктор выполняется настоящим диапазоном `0x6C8E52..0x6C912A`, после базового
конструктора; cleanup — `0x6C9160..0x6C9234`, до базового деструктора.
CAutomobile не выполняется и не заменяется gameplay-заглушкой. Сравниваются все
представленные собственные поля, сохранённые значения двери/panel, скрытые
atomics, порядок и аргументы сервисов. Заменены только model geometry input,
RenderWare first-object lookup, FX/audio и allocator. Реальные ресурсы/geometry
и базовый automobile lifetime не проверены.

`tools/plane_lifecycle_mutations.json` и `tools/plane_gear_mutations.json`:
5/5 ошибок пойманы — flyer у Vortex, неверный Stunt node, обратная поправка
высот колёс, неочищенный fire handle, прежнее float-округление шасси.
Явные state/handles и внешние сервисы следуют подходу ADR 0202.

Consumer: PlaneKeyboardControls → StepPlaneGear → SetPlaneGearUp/Down, уже
достижимый из vehicle host.

### Подключение к хосту (`SaVehicleAirSea.cpp`)

- `Initialise` вызывается в `ASaVehicle::Spawn` после `BuildMeshes` (как CPlane
  после конструктора CAutomobile). Flyer flag и `bNeverUseSmallerRemovalRange`
  самолёт теперь получает отсюда, а не из общего с вертолётом кода (у Vortex 539
  flyer flag не ставится, как в EXE). Controls, propeller, gear и stall counter
  копируются в `State.plane`. HideFirstObject скрывает колесо хоста (узлы
  2/4/5/7 → rf/rr/lf/lr) через `ApplyHiddenMeshes`.
- `WheelPositionZ`: false — z колеса в пространстве модели, true — z в кадре
  родителя (`Invert(ParentRest) * Rest`, восстановлено из GLB, не исходная
  RwFrame-матрица). Пересчитанные высоты остаются в `PlaneLife.wheelHeights`:
  хост рисует колёса самолёта в пространстве модели (`VehicleWheelMatrix`), не
  под кадром шасси, поэтому `State.wheelPosition` не перезаписывается. Это
  отличие представления, а не формулы; оно логируется один раз со значениями.
- `ReleaseResources` — в `EndPlay` до `VehicleEndPlay`. Хост не создаёт gun
  flashes/nozzle/fire FX (все handles 0), аудио-сущность завершает
  `VehicleEndPlay`; вызов FX-сервиса логируется как непортированный.
- `SetUpWheelColModel`/`BurstTyre` CPlane отвечают false в
  `ASaVehicle::WheelColModel`/`BurstTyre` (раньше — предупреждение «не портировано»).
- Не подключены: `IsAlreadyFlying` (единственный вызов — обработчик script
  command `0x46E42F`, не портирован), `SetupDamageAfterLoad` (хост не загружает
  vehicle pool), дверь/panel, AI-высоты, sizeFlags и extended removal range:
  их читатели не портированы. Hydra nozzle limit не передаётся: спавнятся
  только Rustler и Dodo.

Сценарий `air-sea-parts-plane` (не запускался) ждёт строку Initialise.
Unreal собран в `tools\build_branch.ps1`; игра не запускалась.
Новые constructor/wheel cases используют конечные модельные координаты;
полная content-dependent plane comparison остаётся вне quick path.
Результаты общей сборки/CTest/audit — в PR.
