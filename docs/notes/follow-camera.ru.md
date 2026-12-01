# Камера за пешим игроком (FollowCamera)

Ветка `agent/camera` (от main `13df285`). Порт в ядро `SaGameCore` камеры от третьего
лица за пешим игроком на PC. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`),
имена — gta-reversed `afbc26d7` (там все нужные функции, кроме ConeCastCollisionResolve,
SetColVarsPed, ResetDuckingSystem и GetVectorsReadyForRW, не реверснуты — порт целиком по exe).

Файлы: `Source/SaGameCore/Public/FollowCamera.h`, `Private/FollowCamera.cpp` (CCam::Process
для игрока, зум, CameraColDetAndReact, хелперы), `Private/FollowCameraFollowPed.cpp`
(Process_FollowPed_SA), `Private/FollowCameraMath.h` (константы exe, x87-хелперы),
`tests/follow_camera_behavior.cpp`, `tools/prepare_follow_camera_oracle.py`.
Общие файлы: в конец `CMakeLists.txt` — цели и опция `SA_FOLLOW_CAMERA_EXE`, в конец
`THIRD_PARTY_NOTICES.md` — свой раздел.

## Какая функция работает на PC

`CCam::Process` (0x526FC0), режим 4 (MODE_FOLLOWPED), ветка 0x5279BB:
`if (CCamera::m_bUseMouse3rdPerson && !byte[0x8CCF00]) Process_FollowPedWithMouse (0x50F970)
else Process_FollowPed_SA (0x522D40, последний аргумент false)`. Байт 0x8CCF00 в образе
равен 1, и в exe нет ни одной записи в него (единственная ссылка — чтение 0x5279C5).
Поэтому **Process_FollowPedWithMouse в 1.0 US — мёртвый код**, а мышь обрабатывает
Process_FollowPed_SA (чтения 0xB6EC2E в 0x523F3F / 0x524014). Перенесена она.

## Что перенесено (адреса exe)

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CCam::Process`, часть для игрока | 0x52706A..0x52707F, 0x52731E..0x52769D, 0x527793..0x52792F | счётчик кадров коллизий, цель (позиция игрока, сглаживание для геймпада), направление взгляда (gCameraDirection, GetLookBehindForPed) |
| `CCam::Process_FollowPed_SA` | 0x522D40..0x5245A6 | целиком для игрока-педа |
| `CCamera::CameraColDetAndReact` | 0x520190 | ветка педа (gCurCamColVars < 10) |
| `CCamera::ConeCastCollisionResolve` | 0x51A5D0 | вызов колбэка конуса |
| `CCamera::SetColVarsPed` | 0x50CC50 | таблица 0x8CC8E0 |
| `CCamera::ResetDuckingSystem`, `HandleCameraMotionForDucking` | 0x50CEF0, 0x50CFA0 | |
| `CCam::GetVectorsReadyForRW`, `ClipBeta` | 0x509CE0, 0x509C50 | |
| хелпер округления координат | 0x50A0A0 (и 0x50A120) | `RoundCameraCoordinate(x, 4)` |
| `CPad::AimWeaponLeftRight/UpDown(ped)`, `GetLookBehindForPed` | 0x541040, 0x5410C0, 0x53FEC0 | |
| зум педа из `CCamera::CamControl` | 0x528D89..0x528DBD, 0x528F8B..0x529136 | без скриптового зума |
| `m_fOrientation` | 0x51517A..0x515188 (CalculateDerivedValues) | `atan2(front.x, front.y)` |
| CRT `asin`, `pow` | 0x821E70, 0x822130 | asin = fpatan(x, sqrt((1+x)(1−x))) с PC24 |

Константы: настройки камеры педа 0x8CC548 (улица) / 0x8CC584 (`CGame::currArea != 0`),
переменные коллизии 0x8CC8E0 (12×6), значения CCamera::Init (0x5BC520) для Cams[0]
(TargetZoomGround −0.55/1.5/3.6, ZExtra 0.06/−0.1/0/−0.07), статические начальные значения
(gCurCamColVars = 5, gCurDistForCam = 1, last alpha/beta = −9999, previous target (0,0,10000)).

### Как это работает (кратко)

- Цель = позиция игрока; с мышью (`Using3rdPersonMouseCam`) без сглаживания, с геймпадом
  горизонталь сглаживается `1 − 0.6^step` с предсказанием по скорости (`1 − 0.8^step`),
  если цель ближе 3 м и `step ≥ 0.2`. Над целью +0.6 м.
- Дистанция = `m_fPedZoomSmoothed + 2` (зум 1/2/3 → −0.55/1.5/3.6, сглаживание 0.12/шаг);
  при укорочении фактического расстояния до истории камера отстаёт (но не ближе 2 м).
- Мышь: `beta += X · −2.5 · (FOV/80) · m_fMouseAccelHorzntl`,
  `alpha += Y · 2.5 · (FOV/80) · m_fMouseAccelHorzntl` — **обе оси используют
  m_fMouseAccelHorzntl** (0xB6EC1C); m_fMouseAccelVertical здесь не читается.
  Alpha ограничена `[−85°, 45°]` (в интерьере `[−45°, 45°]`). Пока экран тёмный
  (fade-out > 45 или FadeValue > 200), alpha возвращается к покою по 0.05.
- Без мыши — стик с квадратичной кривой, скорости beta/alpha с затуханием `0.8^step`
  (у alpha веса наоборот — так в exe), автоповорот за бегущим игроком (0.1·|v|, ≤ 0.02/шаг),
  ограничение наклона при беге на камеру, тянущий наклон при плавании/джетпаке.
- Изменения углов меньше 0.0001 отбрасываются (статики 0x8CCE74/0x8CCE6C).
- Front = `(−cos β cos α, −sin β cos α, sin α)`, source = target − front·dist, координаты
  округляются до 4 знаков (0x50A0A0) несколько раз, как в exe.
- Приседание опускает source и target (`m_fDuckCamMotionFactor`, 0.1·step).
- Столкновения (только при взгляде вперёд): радиус `dist·0.65·0.2939`, не меньше 0.65,
  minDist = 0.3/dist; колбэк `CameraConeCastVsWorldCollision`; gCurDistForCam сразу
  уменьшается до найденной доли, восстанавливается не быстрее 0.05/шаг (только когда source
  сдвинулся больше чем на 0.01). При доле ≤ 0.3 (0.5 для строк 4 и 7) ставится near clip 0.05.
- FOV возвращается к 70 по 1°/шаг и защёлкивается на 70.

## Интерфейс для хоста

Всё состояние — в экземпляре `sa::FollowCamera` (`FollowCameraState`: поля CCam,
CCamera-зум/приседание, статики функций 0xB6EC50, 0xB6EC54, 0x8CCE74/6C, 0x8CCC3C, 0xB6EC7C,
gCameraDirection, gCurCamColVars, gCurDistForCam, 0xB700DC, 0xB6EC6C). Глобальных и
статических переменных нет (только константные таблицы) — логических камер может быть
несколько.

Каждый кадр (после `CTimer::Update`, ввода и физики/анимации педа; в exe CCamera::Process
идёт после CWorld::Process):

```cpp
camera.UpdatePedZoom(cycle, timeStep);       // cycle: -1 CycleCameraModeUp, +1 Down, 0
sa::FollowCameraInputs in;                   // timeStep, timeInMilliseconds, mouse X/Y
in.useMouse3rdPerson = true;                 // PC: мышь + клавиатура
in.mouseX = mouseDeltaX; in.mouseY = mouseDeltaY;   // CPad::NewMouseControllerState.X/Y
in.cameraForward = lastFrameFront;           // TheCamera.GetForward() прошлого кадра
in.interior = currArea != 0;
sa::FollowCameraPed ped{...};                // позиция, forward матрицы, скорость, задачи
const auto out = camera.ProcessFrame(pad, ped, in, &world, &hooks);
// out.source / out.front / out.up — камера в осях GTA; out.fov — градусы (вертикальный
//   FOV RenderWare при 4:3); out.orientation → PlayerControlInputs::cameraOrientation,
//   cameraMode = 4 (MODE_FOLLOWPED).
// out.aimingRotationSet → ped.m_fAimingRotation = out.aimingRotation
// out.lookAtRequested → IK взгляд CJ в out.lookAtPoint (1500 мс)
// out.nearClipSet → near clip out.nearClip
```

`pad` — тот же `sa::PadInput`, что у PlayerControl (правый стик, LS1 «камера за спину»,
shockButtonR «назад», `disablePlayerControls`, `mode`). Мышь в exe приходит в
`NewMouseControllerState.X/Y` как дельта за кадр в «пикселях» DirectInput; хост передаёт
дельту мыши за кадр (знак: X вправо положительный, Y вниз положительный — как DirectInput).

Мир: `sa::CameraCollisionWorld::CameraConeCastVsWorldCollision(lookAt, camera, distance,
minDistance)` — аналог CCollision::CameraConeCastVsWorldCollision (0x41B000): сфера движется
от lookAt к camera, при попадании вернуть true и долю пути. В main теперь есть CWorld-запросы
линий (ProcessLineOfSight, TestSphereAgainstWorld, фильтр камеры cameraIgnore /
cameraCollisionVars), но **конус камеры — это свип сферы по кэшу BuildCacheOfCameraCollision,
не линия**, поэтому оставлен колбэк; его реализацию на CollisionWorld нужно перенести
отдельно (0x41B000 и BuildCacheOfCameraCollision). Пока хост может отдать `nullptr` (без
столкновений) или временную реализацию. Колбэк должен игнорировать самого педа и предмет
в его руках (CameraGenericModeSpecialCases → TheCamera.m_pExtraEntity).

Задачи: `FollowCameraTaskHooks` — climb (GetCameraTargetPos, GetCameraStickModifier) и
TASK_COMPLEX_ENTER_CAR_AS_DRIVER (0x63A380); по умолчанию ничего не делают.

### Перевод в UE

В этом уровне GTA (x, y, z) → UE (x, −y, z)·100 (см. `tools/world_coordinates.py`):

```cpp
FVector Ue(const sa::Vector3& v) { return FVector(v.X, -v.Y, v.Z) * 100.0; } // для точек
FVector UeDir(const sa::Vector3& v) { return FVector(v.X, -v.Y, v.Z); }      // для направлений
const FVector location = Ue(out.source);
const FRotator rotation = FRotationMatrix::MakeFromXZ(UeDir(out.front), UeDir(out.up)).Rotator();
```

Отражение Y меняет хиральность, поэтому строить поворот надо из front и up (как выше), а не
переносить углы. FOV: `out.fov` — это `m_fFOV` CCam в градусах (70 по умолчанию), то же
значение, что GameMode уже принимает как `-SaFov`; переводить его в FOV UE так же, как там.
Как CCamera::Process и CDraw превращают его в FOV RenderWare, здесь не переносилось.

## Проверка

- `follow_camera_behavior` (без exe): округление, GetVectorsReadyForRW, зум, первый кадр
  (камера за спиной, FOV 70, дистанция 2, ориентация), поворот мышью, пределы наклона,
  коллизия (сразу ближе, восстановление 0.05), взгляд назад, idle-камера, сглаживание
  для геймпада.
- `follow_camera_executable_comparison` (с `-DSA_FOLLOW_CAMERA_EXE=<gta_sa.exe>`): Unicorn
  исполняет `CCam::Process` целиком (с Process_FollowPed_SA, CameraColDetAndReact,
  ConeCastCollisionResolve, ResetDuckingSystem, HandleCameraMotionForDucking, SetColVarsPed,
  CPad, CRT pow (SSE2-путь, как на SSE2-машинах: 0xC9C400 = 1) и asin — оригинальным кодом;
  x87 PC=24, MXCSR 0x1F80, fs:[0], guard-флаги), сегменты зума CamControl и
  CalculateDerivedValues. 4000 случайных кадров + 40 последовательностей по 150 кадров
  (игрок ходит, мышь/геймпад, зум, столкновения) + 6000 шагов зума: **все поля состояния и
  выходы совпали побитово** (15998 строк). Заглушки (Python, вход случая): задачи
  (climb, swim, jetpack, parachute, use gun, duck, hold, fighting, active task), FindPlayerPed,
  IsCoopGameGoingOn, конус 0x41B000 (возвращает заданный результат, аргументы сверяются),
  IK LookAt (аргументы сверяются), ImproveNearClip, LookBehind/LookRight, CIdleCam::Process,
  RwCameraSetNearClipPlane. Состояние снимается на 0x527CF3 (до скриптовых переопределений).
- Покрытие условных переходов (`--coverage`): не достигнуты только недостижимые для
  пешего игрока ветки (транспорт в CameraColDetAndReact и CCam::Process, скриптовый вызов
  с последним аргументом true, нулевая матрица, педы не-игроки/второй игрок, |front.z| > 1,
  скорости поворота > 1 при step ≤ 3, скриптовый зум) и пределы тянущего наклона.
- Мутации: веса alpha-скорости, защёлка FOV на 70, z-составляющая истории — пойманы;
  порядок суммы квадратов в расстоянии до истории и граница `== 0.0001` данными не
  различаются.
- CTest 31/31 после слияния main (Release x64, MSVC, `/fp:precise`, с оракулами камеры и player control). Unicorn 2.1.4, capstone
  5.0.7. Фикстура — `build/headless/follow_camera_oracle/fixture.txt` (не коммитится).

## Расхождения с gta-reversed и особенности exe

- Process_FollowPedWithMouse недостижима (байт 0x8CCF00 = 1, нет записей).
- Вертикаль мыши масштабируется `m_fMouseAccelHorzntl`, не `m_fMouseAccelVertical`.
- Веса затухания у alpha-скорости обратные (`(1−p)·old + p·stick`), у beta — прямые.
- Защёлка FOV: в пределах шага FOV ставится ровно 70.
- CamControl зум: 1 → GroundOne, 3 → GroundThree, иначе GroundTwo; кнопка «вверх» уменьшает
  зум.
- `CPad::ClearMouseHistory` (0x541BD0) очищает только кнопки мыши, не X/Y.
- Если source совпал с target (дистанция 0: при сбросе `dist == m_fPedZoomBase` берётся
  `m_fPedZoomTotal = 0`), ConeCastCollisionResolve не пишет долю и CameraColDetAndReact
  читает неинициализированный стек. Порт берёт 1; оракул такие кадры пропускает (2 из 4000).
- `m_fPedZoomTotal` в exe никто не пишет (0).

## Не перенесено

`CCamera::ImproveNearClip` (0x516B20) перенесён отдельно (`camera-near-clip.ru.md`; работает при
`FollowCamera::nearClipEnvironment`),
`CIdleCam::Process` (`out.idleCamProcess`),
`KeepTrackOfTheSpeed`, m_fTrueBeta/TrueAlpha, скриптовые переопределения FOV/source/look-at
в конце CCam::Process, интерполяция/тряска/переходы CCamera::Process, скриптовый зум,
сам конус по миру (0x41B000). `CCam::LookBehind` и условия цикла зума перенесены (раздел
«Смена вида» ниже). Вызов
Process_FollowPed_SA с `scriptCall = true` (скриптовая команда) перенесён, но оракулом
не проверен.

## Не проверено

Реальное x87-железо (оракул эмулирует fsin/fcos/fpatan через double хоста, как QEMU);
UE-сборка и рантайм, подключение к хосту, ощущение мыши в UE, Linux, производительность.

## Смена вида (V) и взгляды назад и в стороны

Баг 58: V ничего не делал. Запрос пада, зум и его сглаживание были перенесены, но хост всегда
передавал «нет нажатия», а `CamControl` читает не 0x540530 (её порт и звал), а
`CycleCameraModeUpJustDown` (0x5404A0: select в раскладках 0, 2, 3; d-pad вверх в 1) и
`CycleCameraModeDownJustDown` (0x5404F0: только d-pad вниз в раскладке 1). На PC V — select,
то есть «вверх»: зум уменьшается. 0x540530 `CamControl` читает только для щелчка интерфейса.

Ядро, `Source/SaGameCore/Public/CameraZoom.h`, `Private/CameraZoom.cpp`:

| Что | Адрес | Примечание |
| --- | --- | --- |
| цикл зума машины | 0x528160..0x528283 | 0..5, «вверх» −1; 4 пропускается (вверх → 3, вниз → 5); 0 пропускается при `m_bDisableFirstPersonInCar` (вверх → 5, вниз → 1) |
| цикл зума пешком | 0x528D19..0x528DBD | 1..3; не в первом лице (`m_bFirstPersonBeingUsed`) |
| условия обоих циклов | там же | не повтор (`CReplay::Mode` 0xA43088), нет широкого экрана, нет провала cull-зоны, `m_bLookingAtPlayer` или `m_nWhoIsInControlOfTheCamera == 2`, нет кооператива (0x441390) |
| `GetArrPosForVehicleType` | 0x50AF00 | автомобиль 0, мотоцикл 1, вертолёт 2, самолёт 3, лодка 4 |
| база и сглаживание зума машины | 0x528AE6..0x528CD9 | таблицы 0x8CC3E0/0x8CC3F4/0x8CC408 (зум 1/2/3 × 5 колонок); зум 0 → `MODE_1STPERSON` (не в гараже), зум 4 → 1; 0.12·ts; в cull-зоне «camera close in» тянется к −0.65 (0x863274) |
| база и сглаживание зума пешком | 0x528F8B..0x529136 | в cull-зоне тянется к 0.5 (0x8CCF14) |
| проверка cull-зоны | 0x52802D..0x528075 | раз в `m_nCheckCullZoneThisNumFrames` (6) вызовов, счётчик знаковый |

Порядок по V от зума 2: пешком 2 → 1 → 3 → 2; в машине 2 → 1 → 0 (вид из салона) → 5
(кинокамера) → 3 → 2. Расстояния (зум 1/2/3): автомобиль −1/1/6 (плюс смещение и длина машины в
Process_FollowCar_SA), мотоцикл −0.2/1.4/6, вертолёт −3.2/0.65/15.9, самолёт 0.05/1.9/15.9,
лодка −2.41/6.49/15.

Вид из салона и взгляды, `Private/FollowCameraLook.cpp`:

- `CCam::Process_1stPerson` (0x517EA0) для машины, не мотоцикла: источник —
  `Multiply3x3(матрица, (0, seat.y + 0.08, seat.z + 0.62)) + позиция` от `ped_frontseat`
  (`m_avDummyPos[4]`; у лодок `[0]`), FOV 60, у лодки +0.5; перевёрнутая (up.z ≤ −0.9) машина
  поднимает вид до 0.5 по 0.03 за кадр (0xB7004C); front и up — оси машины, ортогонализованные.
- `CCam::LookBehind` (0x520690): машина — камера уходит вперёд на `m_fCaMaxDistance`
  (дистанция Process_FollowCar_SA, 0x524AF5) вдоль forward (+0.2 по z) от цели камеры 0xB6F018
  (0x525E31) и смотрит на машину, с коллизией; вид из салона — разворот назад со сдвигом 0.25
  (у вертолёта вниз), near clip 0.05; пешком — за спину по beta камеры с наклоном по нормали
  земли, дистанция `2 + m_fPedZoomSmoothed` (не меньше 0.6), высоты по зуму (0x8CCE40,
  0x8CCE34), при плавании отражение через педа (0x8CCE28, 0x8CCE1C), приседание
  (`HandleCameraMotionForDucking` с обновлением фактора), коллизия, near clip 0.05 на зуме 1.
- `CCam::LookRight` (0x520E40): машина — камера сбоку на `m_fCaMaxDistance` под углом
  `atan(forward) ± π/2`, высота — не ниже борта и крыши по боксу + 0.1 и цели камеры,
  front.z + 1.1; вид из салона — сдвиг −0.35 вдоль right, взгляд `forward × up` (вправо) или
  `up × forward`, near clip 0.05. Вертолёты и самолёты смотрят только назад.
- `CCam::Process` для машины теперь целиком: счётчик коллизий, направление взгляда, режим, затем
  LookBehind/LookRight (`FollowCamera::ProcessCarFrame` / `ProcessCarFirstPersonFrame`). Зум
  машины `ProcessCarFrame` больше не трогает: его ведёт `UpdateCarZoom` до камеры, как
  `CamControl`. Пешком — `FollowCamera::ApplyLookBehindPed` после `ProcessFrame` (оракул камеры
  педа сравнивает `ProcessFrame` без взгляда, как exe до 0x527CF3).

Хост, `Source/SaUnreal/Private/SaBootstrapCameraZoom.cpp` (лог `LogSaCameraView`):

- Камеры идут каждый нарисованный кадр, пад — каждый шаг 30 Гц. Фронт кнопки, увиденный шагом
  (`LatchCameraCycle` в `StepControls`), ждёт следующего кадра камеры и тратится один раз;
  кадры без нового шага видят пад без фронта. Один щелчок V — один шаг зума при любой частоте
  кадров.
- Баг 174 (в машине V срабатывал будто дважды): по логу пользователя одно нажатие давало пять смен
  зума подряд (2 → 1 → 0 → 5 → 3 → 2 за 85 мс). Хост брал прошлое состояние пада из `PedPad`, а
  его обновляет только шаг пешком: в машине `select` прошлого шага всегда был 0, и фронт виделся на
  каждом шаге, пока V держится. Теперь фронт считает `sa::CameraCycleLatch` (`CameraZoom.h`): своё
  прошлое состояние CPad 0 каждого шага, как `CPad::Update` (OldState = NewState), пешком и в
  машине одинаково; защёлка до кадра камеры — как прежде. Проверка —
  `camera_zoom_behavior` (`PressCountsOnce`): V, удержанный 12 шагов 60 Гц, меняет зум один раз
  пешком и в машине при 1, 2, 4 кадрах камеры на шаг и при кадре на два шага; два нажатия — два
  раза. С отключённым обновлением прошлого состояния тест даёт 14 провалов. В игре не проверено.
- Каждый кадр камеры: проверка cull-зоны (`CCullZones::CamCloseInForPlayer` хоста), цикл и
  сглаживание зума пешком или в машине (зум машины хранится в `PedCamera`, как в одном
  `CCamera`, и пишется в сейв и читается из него: `cameraCarZoom`/`cameraPedZoom` блока 0, как
  `CSimpleVariablesSaveStructure`), режим машины 16 (`MODE_1STPERSON`, near clip 0.3, 0.05 у
  взглядов) или 18; в 16 и из 16 — склейка без перехода, как в exe. Затем щелчок интерфейса
  0x20 (0x52B6BC, `CPad` 0x540530), если вид сменился или работают камеры следования.
- Строки лога: `Camera view: on foot zoom a -> b`, `Camera view: vehicle zoom a -> b`,
  `Camera: vehicle mode 16 (car zoom 0)`, `Camera view: frontend click (event 0x20)`. Сценарий
  `camera-view` в `tools/scenarios.json` (V пешком три раза, F, V в машине пять раз).

Не перенесено (лог один раз):

- Зум 5 — кинокамера: перенесена, см. `obbe-camera.ru.md`. (Прежде рисовалась камера
  машины на сохранённой базе зума.)
- Вид из салона мотоцикла (`Process_WheelCam`, кость головы) и лодки — рисуется камера машины;
  `Process_WheelCam` первых 3 с времени `CTimer`; боковой взгляд из головы водителя лодки;
  подводное размытие (`SetMotionBlur`).
- Камера поезда (`MODE_BEHINDCAR`): зум в поезде не меняется.
- `ImproveNearClip`, `CameraVehicleModeSpecialCases` (игнор предмета в руках — забота мира
  коллизий), `KeepTrackOfTheSpeed`.
- Камера машины (`Process_FollowCar_SA`) — все типы CARCAM_SET (вертолёт, самолёт, мотоцикл, лодка, RC), см.
  `aircraft.ru.md`; ветка прицепа не перенесена.

- `KeepTrackOfTheSpeed`. (`ImproveNearClip` и `CameraVehicleModeSpecialCases` перенесены:
  `camera-near-clip.ru.md`.)
- Камера машины (`Process_FollowCar_SA`) по-прежнему только для типа 0: колонка зума берётся по
  виду машины, остальные константы — автомобиля.
- В хосте всегда выключены: `m_bFirstPersonBeingUsed` (взгляд от первого лица с джойпада),
  `m_bDisableFirstPersonInCar` (скриптовая команда), гаражи (`m_bPlayerIsInGarage`), скриптовый
  зум (`m_bUseScriptZoomValue*`), повтор.

Проверено:

- Оракул `tools/prepare_camera_zoom_oracle.py` → `tests/camera_zoom_comparison.cpp`, CMake
  `SA_CAMERA_ZOOM_EXE`: 17282 строки — запросы пада, оба цикла с условиями, порядок циклов от 2
  (с первым лицом и без, раскладки 0 и 1), база и сглаживание зума машины по всем 5 колонкам (в
  том числе 40-кадровые прогоны и cull-зона), зума пешком, проверка cull-зоны,
  `GetArrPosForVehicleType`. Всё совпадает побитово.
- Порча (`tests/data/camera_zoom_mutations.json`, `camera_zoom_pad_mutations.json`): поймано
  17 из 17 и 3 из 3. Снятие «снапа» зума 3 к базе 0 равносильно исходному коду (у зума 3 база
  из таблицы всегда 6..15.9) и убрано из списка.
- Оракул камеры педа (15998 кадров) после переноса `UpdatePedZoom` сходится.
- Поведенческие тесты: взгляд назад пешком разворачивает вид и проверяет свою коллизию; камера
  машины с `UpdateCarZoom` (vehicle_ingame, follow_car_frame_rate).

Не проверено оракулом: `Process_1stPerson`, `LookBehind`, `LookRight` (перенесены по
дизассемблеру). Нужен оракул, который ставит машину и педа в Unicorn и запускает эти функции
(по образцу `prepare_follow_camera_oracle.py`). В exe `HandleCameraMotionForDucking` сравнивает
квадрат скорости с 0x358637BE; встроенная копия в `FollowCameraFollowPed.cpp` (0x52442B)
берёт 0x358637BD — на ulp меньше; не тронуто, нужно сверить.

## Камера за спиной: старт, загрузка, конец катсцены (баг 229)

Симптом: после старта камера смотрела на север, а CJ — на восток (снимок пользователя: CJ
2239.4,-1261.9, камера 2239.3,-1265.4). Первый шаг камеры ставил её за CJ по курсу на тот момент,
а потом скрипт поворачивал CJ (SET_CHAR_HEADING) и звал `SET_CAMERA_BEHIND_PLAYER` /
`RESTORE_CAMERA_JUMPCUT`. В хосте обе команды для камеры за игроком ничего не делали.

Как это делает exe:

- `SET_CAMERA_BEHIND_PLAYER` (0x0373, вызов 0x483320) → `CCamera::SetCameraDirectlyBehindForFollowPed_CamOnAString`
  (0x50BD40): `m_bCamDirectlyBehind = true` (и `m_fPedOrientForBehindOrInFront`, его перенесённые
  режимы не читают). Следующий шаг Process_FollowPed_SA / FollowCar_SA ставит камеру за спину.
- `RESTORE_CAMERA_JUMPCUT` (0x02EB, 0x4807A3) → `CCamera::RestoreWithJumpCut` (0x50BAB0):
  `m_bRestoreByJumpCut`, режим FOLLOWPED пешком / CAM_ON_A_STRING в машине. Следующий
  `CamControl` (0x52A2C7..0x52A4AA): `m_bResetStatics` активной камеры, сглаженные зумы = база,
  конец перехода (`m_bTransitionState`, `m_bDoingSpecialInterPolation`). `SetCameraDirectlyBehind`
  там зовётся только для других режимов или без мышиной камеры (0xB6EC2E) — для наших не нужен.
- Тот же RestoreWithJumpCut: конец катсцены с данными камеры (`DeleteCutsceneData_overlay`
  0x5AFEEE), воскрешение (0x4422EF SetCameraDirectlyBehind + 0x4422F9), вход/выход в интерьер
  (`CEntryExit::TransitionFinished` 0x440775).
- Загрузка сохранения: `CGame::ReInitGameObjectVariables` (0x53BCF8) зовёт `CCamera::Init`
  (0x5BC520): `CCam::Init` всех камер (`m_bResetStatics`), зумы 0, `m_bCamDirectlyBehind/InFront`
  false, переход выключен. Курса педа в сохранении нет (CPedSaveStructure хранит только позицию).

Порт: ядро — `sa::SetCameraDirectlyBehind`, `sa::ApplyRestoreWithJumpCut`
(`CameraTransition.h`); хост — `CameraSetBehindPlayer`, `CameraRestoreWithJumpCut`,
`CameraReinitialiseForLoad` (`SaBootstrapCameraTransition.cpp`), вызовы в скриптовой камере
(`SaScriptWorld.cpp`), CLEAR_CUTSCENE и `-SaCutscene` (по `CutsceneManager::HasCameraData`),
воскрешении, entry/exit и загрузке. Действует на камеру, которую показывает состояние игрока
(машины в машине, педа пешком).

Проверено: `follow_camera_behavior` (BehindPlayerChecks: камера осталась на старом курсе после
поворота CJ, после SetCameraDirectlyBehind и после ApplyRestoreWithJumpCut — за спиной,
запрос израсходован, зум = база). Не проверено: сборка Unreal, запуск игры, кадр оригинала
(вывод сделан по exe, кадр не снимался). Курс CJ после загрузки в порте остаётся прежним, а в
exe пед создаётся заново (курс 0) — это отдельное расхождение, здесь не менялось.
