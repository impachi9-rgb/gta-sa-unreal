# INTRO1: машины скрипта (баги 238, 242, 243, 246)

Ветка `claude/amazing-shtern-8ff018`. Источник — gta_sa.exe 1.0 US (`sa-exe`), gta-reversed — карта
имён. Скрипт миссии разобран `tools/scm_decode.py --mission 11`.

## Что делает скрипт с Voodoo балласов (машина 51)

- 0x03177A: CREATE_CAR 412 на холме (1038.5, −954.9, 41.5), CHANGE_CAR_COLOUR 22/22, водитель 50 и
  пассажир 52; 0x031C5D: START_PLAYBACK_RECORDED_CAR 201 (проезд со стрельбой в катсцене).
- 0x0324D0: STOP_PLAYBACK, затем машину опускают на 50 м и FREEZE_CAR_POSITION… (прячут).
- 0x032AE2: SET_CAR_COORDINATES (1079.15, −1084.73, 25.43), разморозка, TASK_CAR_MISSION 29 за
  велосипедом CJ.
- 0x032C9E..0x032D10: когда машина дальше 50 м от CJ и не на экране — GET_CLOSEST_CAR_NODE к точке
  40 м позади CJ, SET_CAR_COORDINATES туда, TURN_CAR_TO_FACE_COORD, SET_CAR_FORWARD_SPEED 20.

В пакете 64e1f609 (сценарий `intro1-ballas-escort`, лог): машина ставилась так, что её основание
было на высоте узла пути без укладки на дорогу, разворот был заглушкой, скорость — заглушкой; по
логу она через шаг оказывалась на z 36..51 (выталкивание из земли — «вылезает из-под земли,
переворачивается и взлетает»). CHANGE_CAR_COLOUR был пустым — цвет из carcols, не фиолетовый.

## Перенесено

| Команда / функция | Адрес | Что |
|---|---|---|
| CHANGE_CAR_COLOUR | case 0x47EA97 | +0x434/+0x435 байтами; хост `ASaVehicle::SetPaint` перекрашивает материалы и освещённые секции |
| SET_CAR_FORWARD_SPEED | case 0x48B900 | moveSpeed = forward · (speed · 1/60); вертолёт — скорость винта 0.22 |
| FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION | case 0x48DC3F | вкл.: физфлаги \|= 0x2004 и (для миссии) m_bIsStaticWaitingForCollision — у хоста `ScriptCarsWaitingForCollision`; выкл.: флаги сняты, m_nFakePhysics = 0 |
| TURN_CAR_TO_FACE_COORD | case 0x4844B8 | GetATanOfXY(pos − точка) + π/2, минус 2π выше 2π, SetHeading |
| SET_CAR_COORDINATES → CCarCtrl::SetCoordsOfScriptCar | 0x4342A0 | z ≤ −100 — земля; + расстояние от центра масс до основания; Teleport без сброса поворота |
| CAutomobile::Teleport, ResetSuspension | 0x6A9CA0, 0x6A2AE0 | скорости 0; сжатие 1, m_fWheelCounts, m_fWheelRotation, m_wheelState 0 |
| CAutomobile::PlaceOnRoadProperly | 0x6AF420 | лучи ±5 м по зданиям у точек lines[0].start.y впереди и −lines[3].start.y сзади, ближняя земля, высоты над дорогой, матрица от зада к переду, центр = (перед·задняя_длина + зад·передняя_длина)·(1/длина) |
| SET_PLAYER_CONTROL выкл. → CPlayerInfo::MakePlayerSafe | case 0x47D3C8, 0x56E870 | бит 0x20 CPad::DisablePlayerControls (+0x10E); вместе с битом 0x100 входа/выхода хост пишет его в пад пешехода и пад машины; CBike::ProcessControlInputs (0x6BE954, уже в ядре) при нём жмёт тормоз и ручник и держит скорость не выше 0.28 — CJ на чекпоинте останавливается (баг 246) |

Где exe расходится с gta-reversed: в PlaceOnRoadProperly, когда нижний луч попал, но не ближе
верхнего, exe всё равно ставит точку на высоту верхнего попадания (gta-reversed её не меняет);
центр exe умножает на 1/длина, а не делит.

## Не перенесено (в логе один раз)

- CBike::PlaceOnRoadProperly (0x6BEEB0) и CBike::ResetSuspension (0x6B6740): велосипед после
  SET_CAR_COORDINATES стоит на заданной высоте с прежним поворотом, скорости обнулены.
- CTheScripts::ClearSpaceForMissionEntity и CCarCtrl::JoinCarWithRoadAccordingToMission после
  SET_CAR_COORDINATES; +0x3BB CAutoPilot не обнуляется.
- PlaceOnRoadProperly: m_pEntityWeAreOn, флаги туннеля, освещение m_FrontCollPoly/m_RearCollPoly
  (+0x544/+0x570; ядро возвращает их хосту, хост не хранит), m_planeCreationHeading самолёта.
- Остальное MakePlayerSafe (полиция, огонь, взрывы, снаряды, задачи педа) — как было.

## Проверки

- `script_car_commands_behavior` (ядро, без exe): скорость, винт, заморозка/разморозка, Teleport,
  PlaceOnRoadProperly на наклонной дороге / без земли / с крышей ближе дороги, разворот к точке.
  Оракула в Unicorn для этих функций нет (они читают CWorld и CColModel машины) — сверены по
  дизассемблеру.
- Unreal `SaUnreal Win64 Development` собран (08f10fe9); пакет ветки `build\package-branch2`;
  сценарии `intro1-scene`, `intro1-gang-drive`, `intro1-ballas-escort` прошли. По логу
  `intro1-ballas-escort`: Voodoo после SET_CAR_COORDINATES стоит центром на 0.8–0.95 м над узлом
  (раньше выталкивалась из земли до z 36..51), TASK_CAR_MISSION 29 переходит в 65 и едет погоней
  (лога «не перенесено» нет), затем снова по дороге на z 23.7. Story pilot переносит CJ
  телепортами, поэтому скрипт часто переставляет машину за CJ (53 раза) — в обычной игре так не
  будет. Цвет, торможение на чекпоинте (246) и объезд у BMX глазами не проверены (кадров нет).
