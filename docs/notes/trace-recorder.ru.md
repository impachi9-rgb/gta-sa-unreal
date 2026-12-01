# Трасса шагов: сравнение порта с оригиналом (trace recorder)

Оракулы на Unicorn доказывают отдельные функции, но не поведение игры целиком (камера, физика
машины, движение педа). Трасса закрывает этот пробел: оригинал под известным вводом пишет
состояние каждого шага игры, порт пишет те же величины, скрипт сравнивает их по шагам.

Первая трасса оригинала записана 2026-11-15 (формат 1, 37749 шагов); что по ней найдено —
`docs/notes/trace-parity.ru.md`. Формат 2 (оружие, флаги игрока, анимация, чувствительность
мыши, углы и память камеры) собран, но в игре ещё не записывался.

Файлы:

- `tools/trace-recorder/TraceRecorder.cpp`, `build.ps1` — ASI-плагин для `gta_sa.exe` 1.0 US;
- `Source/SaUnreal/Private/SaBootstrapTrace.cpp` — `-SaTrace=`, `-SaTraceInput=`, `-SaTraceStart=`;
- `tools/trace_compare.py` — сравнение; `tools/trace_compare_check.py` — его проверка;
- `tools/trace_aim_release.py` — курс камеры, показанного вида и педа у каждого выхода из
  прицела (53 → 4): последний шаг прицела, первый шаг следования, +350 мс (баг 46);
- `tools/trace_summary.py` — что в трассе: режимы камеры, кнопки, оружие (формат 2) и
  множитель мыши, которым пользовалась камера следования;
- `tests/trace_follow_camera.cpp` (цель CMake `trace_follow_camera`) — камера следования
  трассы через ядро, без игры;
- `tools/run_trace_replay.ps1` — воспроизведение трассы в игре вне экрана;
- `tools/build-game.ps1` — сборка цели `SaUnreal Win64 Development` этого checkout без окна.

## Формат (версии 1 и 2)

Текст UTF-8. Строки с `#` — заголовок:

```
# sa-trace 2                  (1 у первых трасс)
# source original            (у порта: "# source port 30 Hz[, replayed input]")
# fields step frame time_ms ...
```

Дальше одна запись на шаг игры: значения через пробел в порядке строки `# fields`: 74 в
версии 1, 108 в версии 2 (первые 74 те же). Целые пишутся десятичными; float — `%.9g` (9 значащих цифр: при чтении получается
тот же float32 бит в бит). NaN пишется как печатает CRT (`nan`, `-nan(ind)`). Если педа или
машины нет, их поля — нули (у `veh_model` −1), число полей не меняется. Читатель обязан
находить столбцы по именам из `# fields`.

| Поля | Тип | Что это |
| --- | --- | --- |
| `step` | int | номер записи с начала записи, с 0; по нему трассы выравниваются |
| `frame` | int | `CTimer::m_FrameCounter` |
| `time_ms` | int | `CTimer::m_snTimeInMilliseconds` |
| `step_ms` | int | `m_snTimeInMilliseconds − m_snPreviousTimeInMilliseconds` — мс этого шага |
| `time_step` | float | `CTimer::ms_fTimeStep` |
| `pad_lx pad_ly pad_rx pad_ry pad_l1 pad_l2 pad_r1 pad_r2 pad_up pad_down pad_left pad_right pad_start pad_select pad_square pad_triangle pad_cross pad_circle pad_l3 pad_r3 pad_chat pad_walk pad_mouselook pad_radioskip` | 24 × int16 | `CPad::GetPad(0)->NewState` (`CControllerState`, 0x30 байт) в порядке памяти — состояние, с которым прошёл шаг |
| `mouse_x mouse_y` | float | `CPad::NewMouseControllerState` X и Y (отсчёты DirectInput за кадр; Y уже с инверсией из меню) |
| `ped` | int | 1, если пед игрока есть |
| `ped_x ped_y ped_z` | float | позиция педа (матрица `CPlaceable`) |
| `ped_heading` | float | `CPed::m_fCurrentRotation`, радианы |
| `ped_vx ped_vy ped_vz` | float | `CPhysical::m_vecMoveSpeed` (за 1/50 с) |
| `ped_move_state` | int | `CPed::m_nMoveState` |
| `ped_in_vehicle` | int | флаг `bInVehicle` |
| `veh_model` | int | модель машины, в которой игрок (`bInVehicle` и `m_pVehicle`), иначе −1 |
| `veh_x veh_y veh_z` | float | позиция машины |
| `veh_rx..rz veh_fx..fz veh_ux..uz` | float | оси матрицы: right, forward, up |
| `veh_vx..vz veh_wx..wz` | float | `m_vecMoveSpeed`, `m_vecTurnSpeed` |
| `cam_mode` | int | `TheCamera.Cams[ActiveCam].m_nMode` |
| `cam_x cam_y cam_z` | float | `m_vecSource` этой камеры |
| `cam_fx cam_fy cam_fz` | float | `m_vecFront` |
| `cam_fov` | float | `m_fFOV` |
| `view_x..z view_fx..fz` | float | итоговый вид кадра: позиция и forward матрицы `TheCamera` (+0x974), которую `CCamera::CopyCameraMatrixToRWCam` отдаёт RenderWare — после полёта между режимами и тряски |

Версия 2 добавляет в конец записи:

| Поля | Тип | Что это |
| --- | --- | --- |
| `weapon_type weapon_slot weapon_state weapon_clip weapon_ammo` | int | `m_aWeapons[m_nSelectedWepSlot]`: тип, слот, `m_nState`, патроны в обойме и всего |
| `weapon_timer` | int | `m_nTimeForNextShot − m_snTimeInMilliseconds`, мс (отрицательный — время прошло) |
| `ped_duck` | int | `bIsDucking` |
| `ped_free_aim` | int | `CPlayerPedData::m_bFreeAiming` |
| `ped_target` | int | 1, если `m_pPlayerTargettedPed` не пуст (у порта всегда 0: захвата цели нет) |
| `ped_health` | float | `m_fHealth` |
| `ped_aim_heading` | float | `m_fAimingRotation` |
| `ped_anim ped_anim_group ped_anim_time ped_anim_blend` | int, int, float, float | связь анимации клампа с наибольшим весом: id, группа, `m_fCurrentTime`, вес (−1 и нули без связей) |
| `mouse_accel_h mouse_accel_v` | float | `CCamera::m_fMouseAccelHorzntl`, `m_fMouseAccelVertical` |
| `cam_alpha cam_alpha_speed cam_beta cam_beta_speed cam_dist` | float | `Cams[ActiveCam]`: Alpha, её скорость, Beta, её скорость, `m_fDistance` |
| `cam_zoom cam_zoom_smoothed` | int, float | `CCamera::m_nPedZoom`, `m_fPedZoomSmoothed` |
| `cam_col_dist` | float | `gCurDistForCam`: долю дистанции, оставленную коллизией камеры |
| `cam_transition` | int | `CCamera::m_bTransitionState` |
| `cam_h0x cam_h0y cam_h0z cam_h1x cam_h1y cam_h1z` | float | `m_avecTargetHistoryPos[0]` и `[1]` активной камеры |
| `cam_last_dist cam_duck` | float | статик 0xB6EC50 (прошлая желаемая дистанция) и `m_fDuckCamMotionFactor` |

С этими полями порт продолжает камеру следования с любого шага так же, как оригинал
(`FollowCamera::RestoreFollowPed`, тест бит в бит), а оружие и мышь не угадываются.
`tools/trace_compare.py` знает целые и угловые поля версии 2.

`view_*` и поля мыши добавлены сверх постановки: камера следования читает мышь, без неё
порт нельзя вести тем же вводом; а на экране виден `view_*`, а не собственный вид `CCam`.

## Плагин для оригинала

Собирается `tools\trace-recorder\build.ps1` (MSVC x86, статический CRT, только Windows SDK) в
`build\trace-recorder\TraceRecorder.asi`. В папку игры скрипт ничего не кладёт.

Точка записи: `Game::Idle` (0x53E920) вызывает `CGame::Process` (0x53BEE0) из 0x53E981 — это
единственная ссылка на функцию. Плагин переписывает операнд этого `call` на свою функцию,
которая сначала вызывает прежнюю цель (если вызов уже перенаправил другой плагин — его
функцию), затем опрашивает клавишу и пишет запись. То есть запись — состояние после
`CGame::Process`, а `NewState` — то, что `CPad::UpdatePads` выставил в начале этого же
`CGame::Process`. Перед установкой сверяются 11 байт по 0x53E977
(`mov dword ptr [0xC3F0D0], 0` и `E8`); не совпали — плагин ничего не трогает и пишет
причину в лог.

Кадры на паузе (`m_UserPause` или `m_CodePause`) не пишутся: `CGame::Process` в них мир,
камеру и скрипты не обрабатывает.

Адреса и смещения (все прочитаны из exe; в скобках функция, по которой видно):

| Что | Адрес / смещение |
| --- | --- |
| `m_snTimeInMilliseconds`, `m_snPreviousTimeInMilliseconds` | 0xB7CB84, 0xB7CB78 (`CTimer::Update` 0x561B10) |
| `ms_fTimeStep`, `m_FrameCounter`, `m_UserPause`, `m_CodePause` | 0xB7CB5C, 0xB7CB4C, 0xB7CB49, 0xB7CB48 (`CTimer::UpdateVariables` 0x5618D0, `CTimer::Update`) |
| pad 0, `NewState` | 0xB73458 + 0 (`CPad::UpdatePads` 0x541DD0, `CPad::Update` 0x541C40) |
| `NewMouseControllerState`, X, Y | 0xB73418, +0xC, +0x10 (`CPad::UpdateMouse` 0x53F3C0) |
| `CWorld::Players`, размер, `PlayerInFocus` | 0xB7CD98, 0x190, 0xB7CD74 (`CWorld::FindPlayerPed` 0x56E210) |
| матрица `CPlaceable`; right, forward, up, позиция | +0x14; +0x00, +0x10, +0x20, +0x30 (`CWorld::FindPlayerCoors` 0x56E010, `FindPlayerHeading` 0x56E450) |
| `m_nModelIndex` | +0x22 (`CEntity::SetModelIndexNoCreate` 0x533700) |
| `m_vecMoveSpeed`, `m_vecTurnSpeed` | +0x44 (`CWorld::FindPlayerSpeed` 0x56E090), +0x50 (`CPhysical::ApplyTurnSpeed` 0x542E20) |
| флаги педа, `bInVehicle`, `m_pVehicle` | +0x46C, бит 0x100, +0x58C (`CWorld::FindPlayerVehicle` 0x56E0D0) |
| `m_nMoveState`, `m_fCurrentRotation` | +0x534 (`CPed::SetMoveState` 0x5DEC00), +0x558 (`CPed::CalculateNewOrientation` 0x5E52E0) |
| `TheCamera`; `ActiveCam`; `Cams`; размер `CCam` | 0xB6F028; +0x59; +0x174; 0x238 (`CCamera::GetLookDirection` 0x50AE90, `Find3rdPersonCamTargetVector` 0x514970) |
| `CCam`: `m_nMode`, `m_fFOV`, `m_vecFront`, `m_vecSource` | +0xC, +0xB4, +0x190, +0x19C (те же функции) |
| матрица вида `TheCamera` | +0x974 (`CCamera::CopyCameraMatrixToRWCam` 0x50AFA0) |
| v2: `m_aWeapons`, размер слота, `m_nSelectedWepSlot`, `m_pPlayerData` | +0x5A0, 0x1C, +0x718, +0x480 (`CPed::SetCurrentWeapon` 0x5E61F0) |
| v2: `CWeapon`: тип, `m_nState`, обойма, всего, `m_nTimeForNextShot` | +0, +4, +8, +0xC, +0x10 (`CWeapon::Initialise` 0x73B4A0, `Reload` 0x73AEB0, `Update` 0x73DB40) |
| v2: `bIsDucking`; `m_bFreeAiming` | бит 0x4000000 флагов +0x46C (`CWeapon::Update`); бит 8 флагов `CPlayerPedData` +0x34 |
| v2: `m_pPlayerTargettedPed`, `m_fHealth`, `m_fAimingRotation` | +0x79C (`CPlayerPed::Clear3rdPersonMouseTarget` 0x609ED0), +0x540, +0x55C |
| v2: анимации клампа | кламп — `CEntity` +0x18; указатель на данные по смещению плагина из 0xB5F878; в данных — первая ссылка, ссылка ведёт к следующей, связь начинается на 4 байта раньше ссылки (`RpAnimBlendClumpGetFirstAssociation` 0x4D15E0, `RpAnimBlendClumpGetAssociation` 0x4D6870); группа +0xE, вес +0x18, время +0x20, id +0x2C (`CAnimBlendAssociation::Init` 0x4CEEC0, `SetCurrentTime` 0x4CEA80) |
| v2: `m_fMouseAccelHorzntl`, `m_fMouseAccelVertical` | 0xB6EC1C, 0xB6EC18 (читают Process_FollowPed_SA 0x523F6F, 0x524067 и Process_AimWeapon 0x52229E; пишет только меню, `CheckSliderMovement` 0x573440 и `SetDefaultPreferences` 0x573AE0) |
| v2: CCam Alpha, скорость, Beta, скорость, дистанция, история 0 и 1 | +0xAC, +0xB0, +0xBC, +0xC0, +0xC4, +0x1D8, +0x1E4 (Process_FollowPed_SA) |
| v2: `m_nPedZoom`, `m_fPedZoomSmoothed`, `m_bTransitionState` | `TheCamera` +0xC8, +0xD4, +0x58 (`CCamera::CamControl`, `CCamera::Process`) |
| v2: `gCurDistForCam`, прошлая дистанция, `m_fDuckCamMotionFactor` | 0x8CCB84, 0xB6EC50, 0xB6FC7C (`CameraColDetAndReact` 0x520190, Process_FollowPed_SA, `HandleCameraMotionForDucking` 0x50CFA0) |

### Как координатору записать трассу оригинала

Делается вместе с пользователем; сессия-исполнитель игру не запускала и в её папку ничего
не клала.

1. `powershell -ExecutionPolicy Bypass -File tools\trace-recorder\build.ps1`.
2. Скопировать `build\trace-recorder\TraceRecorder.asi` в корень сборки, рядом с
   `gta_sa.exe`: `%SA_REFERENCE_DIR%\TraceRecorder.asi` (там же лежат `CLEO.asi`,
   `modloader.asi`).
3. Запустить игру, загрузить сохранение или начать игру, встать в исходную точку.
4. **F9** — запись началась (системный звук), ещё раз **F9** — остановилась (другой
   звук). Клавиша читается только когда окно игры активно. Другую клавишу задаёт
   `TraceRecorder.ini` рядом с `.asi`: секция `[TraceRecorder]`, `Key=<код виртуальной
   клавиши>` (120 = F9).
5. Каждая запись — новый файл рядом с `gta_sa.exe`:
   `%SA_REFERENCE_DIR%\SaTrace-ГГГГММДД-ЧЧММСС.txt`. Рядом с `.asi` ведётся
   `TraceRecorder.log`: установка хука, начало и конец каждой записи с числом шагов.
6. После записи убрать `.asi`, `.log`, `.ini` и трассы из папки игры.

Чтобы шаги оригинала были шагами 30 Гц, ограничитель кадров в игре должен быть включён.
Реальные `step_ms` и `time_step` попадают в трассу, и порт под `-SaTraceInput=` берёт их.

### Запись по сценарию (без человека)

`tools/record_original_script.ps1 -Script <файл> -Out <папка>` ставит плагин в чистый оригинал
(`%SA_ORIGINAL_DIR%`) с `ScriptFile=` в `TraceRecorder.ini`, запускает игру (окно без
рамки — только когда пользователь не играет; `CheatMenu.asi` на время → `.off`), ждёт `Script done.`
в журнале, закрывает игру, переносит трассу и журнал в `-Out` и убирает плагин. Сценарий —
строки `slot N`, `at x y z курс`, `weapon тип модель патроны`, `stat id значение`, `settle мс`,
`length мс`, `press от до поле значение` (поля трассы `pad_*`, `mouse_x`, `mouse_y`; время — мс игры от
начала записи). Плагин грузит слот из главного меню (`CMenuManager::ProcessFileActions`, экран 13),
ставит игрока, оружие, навык, камеру за спину, и после `CPad::UpdatePads` (вызов 0x53BEE6)
подставляет кнопки и мышь (мышь — 0, если её не задали). В журнал пишутся 40 кадров после каждой
смены режима камеры (`watch …`: `m_bResetStatics`, бета, `m_bJustCameOutOfGarage`, курс матрицы).
Пример: `tools/trace-scripts/sawnoff-aim-release.txt` (баг 253).

## Сторона порта

- `-SaTrace=<файл>` — запись в конце каждого шага симуляции (`SimulationStep`), тот же формат.
- `-SaTraceInput=<файл>` — шаги получают из трассы `step_ms` и `time_step`
  (`GameTimer::UpdateFixed`), состояние pad и мышь вместо настоящих клавиатуры и мыши: строка
  k трассы — k-й шаг. Столбцы ищутся по именам. Когда строки кончились, порт закрывает
  `-SaTrace` (в нём столько же записей) и выходит, как `-SaVehicleReplay`.
- `-SaTraceStart=<шагов>` — запись и воспроизведение начинаются после стольких шагов (дать
  миру подгрузиться); пока мир грузится, пед стоит в точке стартовой строки.
- `-SaTraceFrom=<шаг>` (по умолчанию 0) и `-SaTraceTo=<шаг>`: состояние после шага From —
  старт, строки From+1..To ведут шаги. Записи порта при воспроизведении несут номера шагов
  этих строк, так что `trace_compare.py оригинал порт --steps <From+1>..<To>` сравнивает
  без сдвига.
- Старт из строки (`TraceApplyStart` в `SaBootstrapTrace.cpp`): позиция, курс, скорость и
  `m_fAimingRotation` педа; в версии 2 ещё здоровье, оружие (`GiveWeapon` с записанными
  патронами, слот делается текущим, обойма как записана) и чувствительность мыши обеих осей
  (вместо `gta_sa.set` и `-SaMouseUniform`). Камера следования продолжает записанную
  (`FollowCamera::RestoreFollowPed`; в версии 1 — по front, история как у стоявшей камеры).
  Не ставятся (пишется в лог): машина, приседание, состояние движения и анимации (пед
  стартует стоя), камера прицела (старт из режима 53 идёт в режиме 4).
- `-SaTraceMouseAccel=<гориз>[,<верт>]` — для трассы версии 1: чувствительность, которую
  измерил `tools/trace_summary.py`; версии 2 не нужна.

Откуда порт берёт поля: таймер — `sa::GameTimer`; пед — `PedPhysics` (`matrix.position`,
`currentRotation`, `moveSpeed`, `moveState`), `PlayerInVehicle`; машина — `Vehicle->Physics()`
(`modelId`, `matrix`, `moveSpeed`, `turnSpeed`), только пока игрок в ней; `cam_*` —
`ActiveCameraMode` и `ActiveCameraView` (вид камеры после её шага), `view_*` — вид после
`BlendCamera` (то, что получает `PushCameraPose`); pad — состояние, которое в этом шаге
ушло в `CPad::Update` (`PedPad` пешком, `Session.Pad` за рулём).

Куда подставляется записанный ввод: вместо состояния, собранного из клавиш, в `UpdatePed`
(пешком) и в `UpdateVehicle` (игрок в машине); мышь — в `StepMouseX/Y` шага; кнопка
входа/выхода из машины — `pad_triangle` (`CPad::ExitVehicleJustDown` 0x540120). Настоящие
клавиши и мышь при воспроизведении обнуляются каждый кадр.

## Чем порт пока отличается по смыслу полей

Это не ошибки сравнения, а места, где порт хранит не то же, что оригинал; на них
`trace_compare.py` покажет расхождение, пока порт не доведён:

- Клавиши, которые порт читает мимо pad, из трассы не приходят: смена оружия, кнопка
  подбора, пропуск катсцены, управление поездом. Порт пишет об этом в лог при
  `-SaTraceInput=`.
- Без `-SaTraceInput=` pad в записи порта — нули в шагах, где `CPad::Update` порта не
  вызывался (пед садится в машину или выходит). С `-SaTraceInput=` пишется строка трассы.
- Пока управление отнято (катсцена, `SET_PLAYER_CONTROL off`), порт ввод обнуляет целиком,
  а не через `DisablePlayerControls`: записанные pad и мышь в таком шаге не применяются
  (время шага берётся).
- `view_*` порта — до тряски камеры (она накладывается при отрисовке), у оригинала —
  после. Камеры катсцен и скриптов в `cam_*`/`view_*` порта не попадают; до первого шага
  камеры `cam_mode` = −1.
- `ped_x..z` в машине: у оригинала матрица педа следует за сиденьем; порт пишет
  `PedPhysics.matrix` как есть.
- Без `-SaTraceInput=` у порта `step_ms` = 33/33/34 и `time_step` = 50/30, у оригинала — как
  отработал его ограничитель кадров.

## `tools/trace_compare.py`

```
python tools/trace_compare.py original.txt port.txt
python tools/trace_compare.py a.txt b.txt --tolerance 1e-4 --field-tolerance "cam_*=1e-3" --ignore "frame,time_ms,pad_*"
```

Выравнивает по `step` (`--offset N`: шаг k первой трассы против шага k+N второй) и по каждому
полю печатает первый шаг, где разница больше допуска, оба значения там, наибольшую разницу,
её шаг и число расходящихся шагов. Допуск по умолчанию 0 — тот же float32; целые поля всегда
точные, если их явно не назвать в `--field-tolerance`. `frame` и `time_ms` по умолчанию не
сравниваются (начало отсчёта у двух запусков разное); `--ignore ""` включает и их.
`ped_heading` сравнивается как угол (±π — соседи). NaN с обеих сторон равны, с одной —
разница `inf`. Шаги, которые есть только в одной трассе, — тоже расхождение. Код выхода: 0 —
совпало, 1 — расхождение, 2 — файл не читается как трасса.

## Что проверено и что нет

- Плагин версии 1 записал первую трассу оригинала (координатор с пользователем). Плагин
  версии 2 собирается (`build.ps1`, `/W4 /WX`), в игру не ставился: новые смещения прочитаны
  из exe, живыми данными не проверены.
- Порт с `-SaTraceInput=` (`-SaTraceFrom/To`, старт из строки) и `-SaTrace=` в формате 2
  запускался вне экрана на трёх отрезках первой трассы; результаты —
  `docs/notes/trace-parity.ru.md`.
- `python tools/trace_compare_check.py`: 18 случаев (одинаковые; сдвиг часов; дрейф float;
  допуски; один ulp; целые поля; угол через ±π; NaN; разная длина; `--offset`; `--steps`;
  битый файл). Все проходят.
- `FollowCamera::RestoreFollowPed` — тест `follow_camera_behavior` (`RestoreChecks`).

Старт из строки трассы сделан (выше). Не ставятся машина, время суток, анимации и
состояние движения педа, камера прицела: для них нужен перенос состояния задач и анимаций
или запись обоих запусков от одного сохранения.

### Как записать трассу версии 2

`tools\trace-recorder\build.ps1` собирает плагин версии 2; ставится он так же, как выше.
Чтобы трасса была трассой оригинала, а не модов, на время записи в
`%SA_REFERENCE_DIR%\scripts` должны быть выключены (переименованы в `.off`)
плагины, которые меняют мышь, камеру и шаг времени: `TweakerAimSens.asi`,
`HighFpsFixes.asi`, `HighPollingRateFix.asi`; лучше — запускать игру без SA-MP, CLEO и
MoonLoader. Ограничитель кадров в меню включить. Что именно записать —
`docs/notes/trace-parity.ru.md`.
