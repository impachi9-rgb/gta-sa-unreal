# Переход камеры между режимами (CameraTransition)

Ветка `agent/camera-transition`, баг 14 (`docs/bugs.ru.md`): по ПКМ камера прыгала к виду
прицеливания, потому что `CCamera::StartTransition` и смешивание старого и нового вида не были
перенесены. Источник истины — `gta_sa.exe` 1.0 US (SHA-256 `237dcd1b…e059`); gta-reversed
(`943c2a37…`) — карта имён, `CCamera::Process` там заглушка с вызовом оригинала.

Файлы: `Source/SaGameCore/Public/CameraTransition.h`, `Private/CameraTransition.cpp`,
`Source/SaUnreal/Private/SaBootstrapCameraTransition.cpp`, `tests/camera_transition_comparison.cpp`,
`tools/prepare_camera_transition_oracle.py`, `cmake/CameraTransition.cmake`,
`tools/mutation_check.py` + `tests/data/camera_transition_mutations.json`.

## Что перенесено (адреса exe)

| Функция | Адрес | Где в порту |
| --- | --- | --- |
| `CCamera::StartTransition` | 0x515200..0x515B60 | `CameraTransition::StartTransition` — целиком |
| `CCamera::StartTransitionWhenNotFinishedInter` | 0x515BC0 | хост ставит `doingSpecialInterPolation` (как CamControl 0x52B1C3) и вызывает `StartTransition` |
| `CCamera::Process`, часть перехода | 0x52B8A8..0x52C5EA | `CameraTransition::Process` |
| `CCamera::StoreValuesDuringInterPol` | 0x50C290 | `StoreValuesDuringInterPol` |
| `CCam::KeepTrackOfTheSpeed` | 0x509DF0 | `KeepTrackOfTheSpeed` |
| хвост `CCam::Process` (истинные углы, скорость за кадр) | 0x527D0D..0x527DB4 | `TrackCamera` |
| `CCam::Init` | 0x50E490 | `InitFollowCameraCam` — поля, которые есть в `FollowCameraState` |
| `CCam::WrapAngle`, `CGeneral::GetATanOfXY` | 0x509BE0, 0x53CC70 | внутренние хелперы |

Состояние — `CameraTransitionState` в экземпляре `sa::CameraTransition` (поля CCamera,
поля CCam, которые читает только переход, и статики `KeepTrackOfTheSpeed` 0xB6FF5C..0xB6FF8C).
Время, вид активной камеры и флаги CCamera передаются явно, синглтонов нет.

### Как это работает

`StartTransition(новый режим)`:

- по паре «старый → новый» задаёт длительность и две доли. Таблица exe (в порядке проверок):
  SYPHON из SYPHON_CRIM_IN_FRONT — 1800 мс; CAM_ON_A_STRING из пеших режимов
  (4, 11, 28, 35, 53) — 750 мс, 0.1/0.9; из SPECIAL_FIXED_FOR_SYPHON — 1000 мс, 0.2/0.8
  (0x8CCCC4/CC/C8); из FIXED — 0.05/0.95; FOLLOWPED при `m_bPlayerWasOnBike` из
  CAM_ON_A_STRING — 800 мс, 0.02/0.98; CAM_ON_A_STRING/BEHINDBOAT из режимов от первого лица в
  транспорте — 1 мс, 0/1; **в AIMWEAPON — 400 мс, 0/1** (0x8CCCBC, 0xB70044, 0x8CCCC0);
  в FOLLOWPED/SYPHON*/SPECIAL_FIXED из (4, 11, 28, 53) — **350 мс, 0.1/0.9**; иначе 1350 мс,
  0.25/0.75;
- запоминает начало полёта: source, точку взгляда (`m_vecTargetCoorsForFudgeInter`), up,
  истинные alpha/beta и FOV активной камеры (или значения `...DuringInter`, если переход уже
  шёл — `m_bDoingSpecialInterPolation`), и скорости за последний кадр (`...SpeedOverOneFrame`);
- точка взгляда при `m_bLookingAtPlayer` летит отдельно: 0/1, 600 мс, или 350 мс для пар
  «в AIMWEAPON» и «в пеший режим из пешего»; иначе повторяет форму source (или скриптовые
  параметры);
- перезапускает камеру (`CCam::Init`) с сохранением горизонтального угла — кроме пары
  FOLLOWPED ↔ CAM_ON_A_STRING, где меняется только режим; для некоторых режимов ставит углы
  (`m_fTransitionBeta`, углы первого лица, поворот педа при выходе из режима от первого лица).

`Process` (после `CCam::Process` активной камеры):

- переход кончается, когда `m_nTransitionDuration + m_nTimeTransitionStart < время`;
- поворот front камеры за кадр больше 0.3 рад ставит `m_bJust_Switched`;
- боковой и задний вид из транспорта (`m_nDirectionWasLooking != 3`, цель — транспорт) не
  смешивается;
- иначе доля `t = прошло / длительность`. Пока `t <= StopMoving` — старая камера «катится по
  инерции»: `start + ease((m − t)/m) · скорость`; после — догоняет новую:
  `when + (камера − when) · ease((t − m)/CatchUp)`, где `ease(x) = 0.5 − 0.5·cos(x·π)`. То же
  отдельно для точки взгляда со своей длительностью;
- при `m_bLookingAtPlayer` source держится не ближе 1.3 м (0x8CCF20) к точке взгляда в
  плоскости земли, up = (0, 0, 1); front = точка взгляда − source, up перестраивается через
  два векторных произведения (для TOPDOWN/TOP_DOWN_PED — от фиксированного right);
- `StoreValuesDuringInterPol` и `KeepTrackOfTheSpeed` на смешанном виде;
- проверка прямой видимости от позиции цели до source (здания и объекты, с see-through и
  camera-ignore): при попадании source ставится в точку попадания, near clip 0.05.

## Интерфейс для хоста и опции

`SaBootstrapCameraTransition.cpp`, категория лога `LogSaCameraTransition`:

- `BeginCameraMode(режим, состояние камеры)` — решение CamControl о смене режима: стартует
  переход, применяет `CCam::Init`; вызывается из `StepCamera` (4 ↔ 53) и `StepVehicleCamera`
  (→ 18). Первый шаг камеры и телепорт (`CameraCurrent.bValid == false`) переключают без
  полёта.
- `BlendCamera(...)` — после шага камеры: `TrackCamera`, затем `Process`; в `PushCameraPose`
  идёт уже смешанный вид. `PedAimCamera` (его читает выстрел) остаётся видом самой камеры, как
  `Cams[ActiveCam]` в exe; `PedCameraForward`/`Orientation` — смешанные, как матрица TheCamera.
- Камеры получают `transitionState` во входах (это поле оракулов камер уже покрыто).
- Отрисовка между шагами: пока идёт полёт, мышь поворачивает показанный вид на долю
  `cameraWeight` (вес новой камеры в смеси; вне перехода 1) — это производная смешанного вида
  по виду камеры, а не подбор «на глаз»; подстройка `CameraMouseRatio` в полёте выключена.
- `-SaCameraNoTransition` — прежнее мгновенное переключение (только `resetStatics`), для
  сравнения. `-SaCameraAimToggle=<мс>` — держит прицел через период (проверки без человека).
  Лог: `Camera transition: 4 -> 53 at … ms, 400 ms (0.00/1.00), look-at 350 ms.`,
  `Camera transition: finished at … ms.` Сценарий `camera-transition` в `tools/scenarios.json`.

## Особенности exe (перенесены как есть)

- **FOV во второй фазе не смешивается на экране.** Смешанное значение
  `(FOV камеры − FOVWhenInterPol)·k + FOVWhenInterPol` уходит только в `m_fFOVDuringInter`,
  а показывается `m_fFOVWhenInterPol` (0x52C336). При 70° в обоих режимах не видно.
- В фазе инерции up нормализуется дважды, во второй фазе — один раз; порядок сохранён.
- В FOLLOWPED из CAM_ON_A_STRING exe заворачивает в (−π, π] константу 0 и сравнивает её с π/2
  (0x5154CF) — ветка со вторым смещением (0x8631E0) недостижима, всегда `atan + 0x8631DC`.
- `CCam::Init` выполняется до чтения up камеры, поэтому стартовый up после Init — (0, 0, 1).
- `KeepTrackOfTheSpeed`: статики заводятся битами 0xB6FF8C при первом вызове (в gta-reversed
  этого нет); для beta и FOV первый вызов берёт текущее значение, не записывая статик заранее.
- `StoreValuesDuringInterPol` в фазе инерции получает `m_vecTargetWhenInterPol`, а не
  локальную точку взгляда.
- 0xB70044 (доля StopMoving для AIMWEAPON) в exe только читается: это 0.
- Времена — беззнаковые 32 бита; значения ≥ 2³¹ переводятся во float через `fild` + 2³².

## Не перенесено

Из `CCamera::StartTransition`: копирование `m_vecFixedMode*` и `m_bLookingAtVector` в камеру,
ссылки на сущность цели (`CleanUpOldReference`/`RegisterReference`) — у порта нет этих полей
камеры. Режимы, которых нет в порте (первое лицо, SYPHON, FIXED, BEHINDBOAT, PED_DEAD_BABY…),
в `StartTransition` перенесены и сверены оракулом, но хост их не вызывает. `m_fTransitionBeta`
/ `m_bUseTransitionBeta` выдаются наружу, но камера машины их не читает (в порте камера машины —
отдельный объект со своим углом) — хост пишет об этом в лог один раз. Пешей камере они не нужны:
в exe `m_bUseTransitionBeta` (0xB6F05F) читают только `CCam::RotCamIfInFrontCar` (камера машины) и
`CCam::Process_FollowPedWithMouse`, которая в 1.0 US недостижима (`follow-camera.ru.md`); переход
53 → 4 его не ставит (см. «Выход из прицела» ниже).
`m_bTransitionJUSTStarted` ставится, никто из перенесённого кода его не читает.

Из `CCamera::Process` перенесён только участок 0x52B8A8..0x52C5EA. Не перенесено: начало
(`UpdateTargetEntity`, `CamControl`, `ProcessVectorMoveLinear/TrackLinear`, `ProcessFOVLerp`,
затемнения, widescreen), `ProcessShake` (0x52BA2B), near clip скрипта (0x52B98B), ветка
`m_bMoveCamToAvoidGeom` (0x52C426), «пьяное» покачивание (0x52C5EA..0x52C735), сборка матрицы
камеры, тряска `m_fCamShakeForce`, motion blur, `CDraw::SetFOV`, `CalculateDerivedValues`
(кроме `m_fOrientation`), LOD-множители, средняя скорость камеры, возврат source после
LookBehind, уровень воды. Из `CamControl` — только само решение «сменился режим → переход»:
jump cut (`m_bJust_Switched` без полёта для первого лица, гаража, поезда), ожидание
`m_bWaitForInterpolToFinish` для SYPHON не перенесены. Режимы CCam 0x38..0x40 в хвосте
`CCam::Process` уходят в другой код (0x401C8E) — не перенесено.

Нулевая длительность (скриптовое время 0) в exe даёт 0/0 и чтение незаписанных слотов стека;
порт показывает собственный вид камеры.

## Выход из прицела (53 → 4), баг 46

Жалоба: после бега в прицеле и отпускания ПКМ камера уходит «в дефолтное положение» за спину CJ.
Проверено по exe и по трассе оригинала `build\traces\SaTrace-20261115-223146.txt` (главный
checkout; формат 1, без оружия) инструментом `tools/trace_aim_release.py <трасса> [--steps]`:
для каждого 53 → 4 он печатает курс собственного front камеры (`cam_f*`), показанного вида
(`view_f*`) и педа (`m_fCurrentRotation`) — последний шаг прицела, первый шаг следования, +350 мс.

Что делает exe (код):

- `StartTransition(FOLLOWPED)` из AIMWEAPON: 350 мс, 0.1/0.9, `CCam::Init` с сохранением
  горизонтального угла; `m_fTransitionBeta`/`m_bUseTransitionBeta` не ставятся (ветки только для
  выхода из гаража и из CAM_ON_A_STRING). Переноса угла прицела в камеру следования нет.
- `CCam::Init` ставит `m_bResetStatics`; первый кадр `Process_FollowPed_SA` (0x5231B5..0x5231CA)
  ставит `Beta = atan2(−forward.x, forward.y) − π/2` по **матрице** педа (с `m_bCamDirectlyInFront`
  ещё +π), то есть собственная камера сразу за спиной CJ, куда бы ни смотрел прицел. Видно это
  только через полёт: показанный вид 350 мс летит от вида прицела к новому.
- Порт делает то же (`FollowCameraFollowPed.cpp`, сброс; оракулы follow/aim camera и transition).
  Новая проверка `AimReleaseChecks` в `follow_camera_behavior`: после 53 → 4 beta = курс педа − π/2,
  а не угол прицела; поломка «сброс не трогает beta» ловится (2 из 2 проверок).

Что показывает трасса оригинала: 34 выхода из прицела. На последнем шаге прицела front камеры
отличается от курса педа на 5.3° (max 5.4°: сам вид прицела смещён от линии педа); на первом шаге
следования front камеры = курс педа (|разница| ≤ 0.5°, в одном случае 2.8° — пед ещё доворачивал,
а камера берёт матрицу, не `m_fCurrentRotation`), скачок собственного front 4.9° в среднем,
5.35° max; показанный вид за 350 мс сдвигается на те же ~5°. **Ни в одном из 34 случаев пед не
смотрел в сторону от прицела в момент отпускания** — с оружием в прицеле пед всегда повёрнут к
камере (11 365 шагов режима 53 с разницей 5.3°). Шаги 6692..8438 — режим 53 с бегом, где пед
бежит по стику независимо от камеры (видимо, оружие «с руки» или кулаки), но отпускание и там
произошло после того, как пед повернулся к камере (8437..8440).

Порт на тех же отрезках (`tools\run_trace_replay.ps1`, пакет `build\package-play` главного
checkout, `-SaWeapons=24:200 -SaWeaponSlot=2 -SaStat=71:999`; оружие в трассе не записано):
8300..8700 — front следования = курс педа −0.4°, скачок 5.6°; 18450..18800 — 0.0°, 5.3°;
31650..32000 — 0.0°, 5.3°. Поведение то же, что у оригинала.

Вывод: оригинал **ставит камеру за спину CJ**; в трассе это не заметно, потому что CJ в прицеле
смотрит туда же, куда прицел. Заметный разворот возможен, только если в момент отпускания CJ
повёрнут не к прицелу (оружие «с руки» на бегу вбок, кулаки); по коду exe камера и тогда уйдёт за
спину, но кадра или трассы оригинала с таким отпусканием нет. Чтобы закрыть баг: трасса формата 2
(есть оружие) — пистолет, прицел, бег вбок, отпустить ПКМ на бегу; затем
`tools/trace_aim_release.py`. Код камеры по этой жалобе не менялся.

## Отклонения

- Камера машины в хосте — отдельный `FollowCamera`, создаётся заново при посадке (как было до
  этой ветки); в exe это та же `Cams[0]` без `CCam::Init`, с `m_fTransitionBeta`. Полёт
  вида 750 мс при посадке и 1350 мс при выходе перенесён, начальный угол камеры машины — нет.
- Мышь между шагами: см. `cameraWeight` выше (в exe нет отрисовки между шагами симуляции).

## Проверка

- `camera_transition_behavior` (без exe): таблица длительностей для 4 ↔ 53 ↔ 18, полёт из
  вида «за спиной» в вид прицеливания (старт в старой точке, без скачков, приход в новую,
  конец по времени), минимум 1.3 м, прямая видимость, вид из транспорта вбок, `CCam::Init`.
- `camera_transition_executable_comparison` (`-DSA_CAMERA_TRANSITION_EXE=<gta_sa.exe>`):
  Unicorn исполняет оригинальный код. **Целый вызов `CCamera::Process` не изолирован** (вокруг
  — CamControl, затемнения, тряска, RenderWare); исполняется диапазон адресов
  0x52B8A8..0x52C5EA на подготовленном кадре стека, `CCam::Process` внутри — заглушка,
  записывающая вид камеры из случая. `StartTransition` и `CCam::Init` вызываются целиком,
  хвост `CCam::Process` — диапазоном 0x527D0D..0x527DB4. Заглушки: `CamStairsForPlayer`,
  `ProcessLineOfSight` (аргументы сверяются), near clip, ссылки сущностей, `FindPlayerVehicle`,
  `CIdleCam::Reset`. 7356 стартов (все пары режимов 0..65 и 3000 дополнительных), 6000
  случайных кадров смешивания, 2000 кадров скорости, 300 `CCam::Init`, 60 последовательностей
  (ходьба → смена режима → полёт, в том числе смена во время полёта): 23 818 строк,
  **все поля состояния и выходы совпали побитово**.
- Покрытие условных переходов (`--coverage`): 237 из 262. Не достигнуты: недостижимый цикл с
  константой 0 (0x5154E3..0x515530), ненулевая ссылка на сущность цели, near clip скрипта,
  тряска, `m_bMoveCamToAvoidGeom`, отрицательная доля точки взгляда, NaN-ветки нулевой
  длительности, повторные итерации завёртывания угла поворота; ещё семь «не достигнуты» —
  переходы на адрес остановки эмуляции (блок по этому адресу не исполняется).
- Намеренные поломки (`tools/mutation_check.py tests/data/camera_transition_mutations.json`,
  утилита добавлена в этой ветке): **21 из 21 поймана** — длительности 400/350/600 мс,
  порядок округления в ease, граница фаз `<=`, показ `FOVWhenInterPol`, 1.3 м, up после
  `CCam::Init`, `m_bJust_Switched` в скорости, двойная нормализация up, конец перехода на 1 мс
  раньше, зона лестниц, времена ≥ 2³¹, ограничение доли точки взгляда, `CCam::Init`, обе
  границы `WrapAngle` (ровно π и −π; для них в оракул добавлены направленные случаи — первый
  прогон границу π не различал), смещение transition beta, вид из транспорта, порядок
  смешивания up, угол режимов первого лица.
- Ядро и тест собраны в отдельном каталоге `build/camera-transition` (`/W4 /WX`, Release x64):
  штатный `build/headless` сейчас не переконфигурируется — `tools/prepare_clock_oracle.py`
  падает на изменившейся ревизии gta-reversed (`SA_GTA_REVERSED_ROOT` указывает на ежедневно
  обновляемый `_refs/gta-reversed`); к этой ветке это не относится.
- Сборка Unreal (`SaUnreal Win64 Development`) — компиляция.

## Не проверено

Запуск в игре (вид полёта, ощущение мыши во время перехода, посадка/выход из машины с
полётом, сценарий `camera-transition`), сравнение кадров с оригиналом, полный `ctest`, упаковка.
Реальное x87-железо (Unicorn считает `fcos`/`fsin`/`fpatan` через double хоста, как и в
остальных оракулах камеры). Прямая видимость в хосте идёт по миру коллизий порта (здания и
объекты; педов и машин в запросе нет и в exe).

## Задержка прицела (баг 130)

`CHud::DrawCrossHairs` не рисует перекрестие свободного прицеливания, пока активная камера в режиме
53 ещё летит к виду прицела: `TheCamera.m_bTransitionState` (0xB6F080) проверяется в 0x58E1D2. Хост
не передавал это поле в HUD — перекрестие появлялось сразу. Теперь `FSaInterface::FPlayer::
CameraTransition` = `CamTransition.State().transitionState`; задержка равна длительности перехода
4 → 53 (строка лога `Camera transition: 4 -> 53 at …, N ms`; без окна с `-SaCameraAimToggle=2000` — 400 мс). Серию кадров оригинала снять не
удалось: сцена `aim` плагина съёмки не подгружает анимации пистолета (CJ в T-позе, камера остаётся
в режиме 4) — это нужно доделать в `tools/frame-capture`, чтобы сверить задержку покадрово.

## Углы камеры при смене режима (баг 21, остаток)

В exe пешая и машинная камеры — один `CCam` (`TheCamera.Cams[0]`). `CCamera::StartTransition`
(0x515603) при переходе `MODE_FOLLOWPED` ↔ `MODE_CAM_ON_A_STRING` меняет только `m_nMode`, без
`CCam::Init`: углы, их скорости, FOV, история цели и `m_bResetStatics` переходят в следующий
режим, и `Process_FollowPed_SA` после машины продолжает с угла машинной камеры (сброса за спину
нет). Обычная смена режима в `CCamera::CamControl` (0x52AEC8..0x52B106) идёт через
`StartTransition`; jump cut (0x52AF2B, камера далеко от цели) — отдельная ветка, не перенесена.

В порте у пешехода `PedCamera`, у машины своя `FSaVehicleSession::Camera`, и после выхода
пешая камера продолжала со своих углов до посадки — «возврат в стандартное положение». Теперь
`sa::CarryOverCam` (`CameraTransition.h`) копирует поля `CCam` и общие глобалы
(`gCameraDirection`, `gCurCamColVars`, `gCurDistForCam`, 0xB700DC, 0xB6EC6C, запросы
directly behind/in front, +0x971) в камеру нового режима: хост вызывает его перед
`BeginCameraMode` при выходе (из 18 или 16 машины в пешую) и при посадке (из 4 или 53 в
машинную; из 53 затем всё равно `CCam::Init`). Зумы и статики каждого `Process_*` остаются
своими. Лог: `Camera: the ped camera takes over the vehicle camera`.

Прицел → пешая камера (53 → 4) в exe — `CCam::Init` и сброс: `Process_FollowPed_SA` ставит beta
за спину педа (0x5231B5, по матрице педа, которую камера прицела повернула к своему углу) и
alpha к наклону земли. Порт делает то же (`AimReleaseChecks`), здесь не менялось.

Проверено: `follow_camera_behavior` (`CarryOverChecks`): StartTransition 18↔4 без Init; после
переноса пешая камера смотрит туда, куда машинная (yaw, история), FOV возвращается к 70 по 1°;
зумы, статики `Process_FollowPed_SA` и приседание не трогаются. Порча `CarryOverCam` (beta,
alpha, resetStatics, история 0, FOV, gCurDistForCam): 6 из 6 поймано. Не проверено: сборка
Unreal, игра; кадр оригинала при выходе из машины не снимался. Не перенесено: зум машины
(`m_nCarZoom`) и статики `Process_FollowCar_SA` по-прежнему сбрасываются при каждой посадке
(`Session.Camera = sa::FollowCamera()`), в exe они общие.

## Баг 253: выход из прицела с оружием «целится рукой»

Запись оригинала (`tools/record_original_script.ps1`, сценарий
`tools/trace-scripts/sawnoff-aim-release.txt`, трассы в `build/original-frames/253/` основного
чекаута): обрезы (навык hitman), прицел ПКМ, бег вбок со стрельбой, отпускание ПКМ стоя и на бегу,
стрельба без прицела на бегу. За 19 с угол камеры не изменился ни разу (бета −π/2, вид смотрит на
север), хотя корпус CJ после прицела смотрел на восток (курс −90°), а с мышью камера следования не
поворачивает за бегущим педом и в порте.

Почему: `CCamera::CamControl` при запросе MODE_FOLLOWPED, пока камера в MODE_AIMWEAPON
(0x52AAF3), если текущее оружие (с навыком) «целится рукой» (0x5E88E0) и пед не присел, при
`m_bUseMouse3rdPerson` ставит `m_bJustCameOutOfGarage` (0x52ABBF; сброс в начале каждого
`CamControl`, 0x527FD6). Это подтверждено в игре: журнал сценария показывает флаг 1 ровно в кадре
отпускания ПКМ. С флагом `StartTransition` берёт угол из вида прицела, а сброс
`Process_FollowPed_SA` не ставит камеру за спину (0x52319F). Порт флаг не ставил, и после прицела
камера улетала за корпус — «возврат в стандартное положение». Теперь хост ставит его тем же
условием (`bCameraJustCameOutOfGarage`, `SaBootstrapGameMode.cpp`). Не перенесено:
`m_fTransitionBeta` перехода (журнал об этом пишет один раз); ветка без мыши (BL: «срезать переход»,
0x52AB9D..0x52ABAB) — у порта мышь всегда.
