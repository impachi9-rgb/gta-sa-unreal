# Ближняя плоскость и коллизия камеры у машин и поездов (bug 12)

Сессия `train-camera-collision` (2026-11-24). Порт по дизассемблеру gta_sa.exe 1.0 US (sha256
`237dcd1b…e059`); имена — gta-reversed (только карта).

Файлы: `Source/SaGameCore/Public/CameraNearClip.h`, `Private/CameraNearClip.cpp`; правки в
`FollowCamera.h/.cpp`, `FollowCameraFollowCar.cpp`, `FollowCameraLook.cpp`,
`FollowCameraFollowPed.cpp`, `FollowCameraAimWeapon.cpp`, `CameraCollision.h/.cpp`; хост —
`SaBootstrapVehicle.cpp`, `SaVehicleSession.h`. Тесты: `tests/camera_near_clip_behavior.cpp`,
`tests/camera_near_clip_comparison.cpp` + `tools/prepare_camera_near_clip_oracle.py`
(CMake `SA_CAMERA_NEAR_CLIP_EXE`).

## Что перенесено

| Функция | Адрес | Примечание |
| --- | --- | --- |
| `CCamera::ImproveNearClip` | 0x516B20 | целиком, кроме `CCollision::CheckPeds` (0x4154A0, упакованный код; педов в мире камеры нет) |
| `CCamera::CalculateGroundHeight` | 0x514B80 | по `CollisionWorld::ProcessVerticalLine` (здания + болванки), кэш 20 м, порог модели 120 м |
| `CCamera::GetRoughDistanceToGround` | 0x516B00 | `source.z − CalculateGroundHeight(0)` внутри ImproveNearClip |
| `CCamera::CameraVehicleModeSpecialCases` | 0x50CDE0 | флаги `bCamCollideWith*` по скорости, буксируемая машина в `m_pExtraEntity` |
| `CCamera::CameraPedAimModeSpecialCases` (флаги) и запись флагов в 0x5244B4 / 0x520D89 | 0x50CDA0 | `PedModeSpecialCases` |
| `CCamera::CameraColDetAndReact`, ветка машины | 0x5201F5..0x5203EE, 0x52046E, 0x520649 | см. ниже |
| `MODE_BEHINDCAR` (3) поезда в `CCam::LookBehind` / `LookRight` | 0x5206A7, 0x5207C1, 0x520E59, 0x520F17 | как у машины, 15.5 / 9 м (исправлено 2026-11-30, ADR 0132) |

Что нашлось в exe (и чего не было в порте):

- **Режим поезда** (исправлено 2026-11-30, ADR 0132; в ded63d1 здесь была ошибка: номер режима
  1 и «вид не меняется»). `CCamera::CamControl` 0x528148 даёт поезду (`+0x590 == 6`)
  `MODE_BEHINDCAR` — это **3** (`1` — `MODE_TOPDOWN`). `CCam::Process` отправляет 3 и 18 в один
  обработчик (таблица 0x527F4C → 0x527997, `Process_FollowCar_SA`; сама функция режим не
  читает). `LookBehind` и `LookRight` признают машинными режимы 18, 22 и 3, так что у поезда
  взгляд назад и вбок работает как у машины, с `CameraColDetAndReact`; отличаются только
  дистанции: назад 15.5 м (0x5207C1) вместо `m_fCaMaxDistance`, вбок 9 м (0x520F17). Порт:
  `FollowCarInputs::mode`, хост ставит поезду 3; `LookBehindVehicle` / `LookRightVehicle`
  получают режим.
- **Радиус сферы у не-автомобилей.** В `CameraColDetAndReact` ограничение «высота цели над нижней
  сферой» действует только для `+0x594 == 0` (автомобиль). Поезд (`+0x590 = +0x594 = 6`,
  конструктор 0x6F607A), мотоцикл, лодка, вертолёт, самолёт, монстр-трак получают предел
  «половина самой короткой стороны бокса модели». Порт брал автомобильную ветку для всех.
  Наблюдаемо это только в рядах с `radiusMax > 0.65`: у рядов машинной камеры 10..14 максимум
  0.65, и радиус там всегда 0.65 (минимум любой сферы), так что **на туннель поезда эта ветка не
  влияет**. `FollowCarVehicle::vehicleSubType` (+0x594); хост теперь даёт правильные `+0x590`
  (вертолёт и самолёт — 0, поезд — 6) и `+0x594`.
- **Мотоцикл.** При `+0x590 == 9` (мотоцикл и BMX) `minDistance` конуса 0.05 (0x8CCE0C) вместо
  ряда таблицы, и после конуса, если `gCurDistForCam < 0.5`, ближняя плоскость 0.05 (0x52066F).
- **Флаги конуса по скорости.** `CameraVehicleModeSpecialCases`: при `|v|² > 0.2²` конус
  машинной камеры проходит сквозь объекты и педов (`bCamCollideWithObjects/Peds = 0`,
  `relVelCamCollisionVehiclesSqr = 1`), иначе всё включено и 0.01. Здания не трогаются. Камеры
  педа включают флаги снова. Перед этим машинные камеры обнуляют `m_nExtraEntitiesCount`.
- **Ближняя плоскость.** `CCamera::Process` ставит 0.3 (0x52B899); `CameraColDetAndReact` — свою
  (0.05 при малой доле); `ImproveNearClip`: камера дальше 10 м от цели поднимает плоскость до
  `1.0 · gCurDistForCam`; вертолёт/самолёт выше 10 м над землёй — до `min(5 · gCurDistForCam,
  0.1 · |source − target|)`, вертолёт при `gCurDistForCam ≤ 0.3` — 0.1; стоящий пед — плоскость
  перед ближайшей из 12 сфер его hit-модели (голова — с запасом в ещё один радиус), ограничена
  `sin(90° − FOV/2) · 0xB6EC6C`, `[0.02, 0.3]`, усечена до сантиметров; плывущий у поверхности —
  0.1; на парашюте или джетпаке выше 10 м — `min(0.3 · |source − target|, 2 · gCurDistForCam)`.

Состояние: статики `CalculateGroundHeight` (0xB70028..0xB70040) — `CameraGroundHeightState`
у хоста (`FSaVehicleSession::CameraGround`); `bCamCollideWithPeds` (0x8A5B17) и 0x8A5B18 —
поля `CameraCollision`.

## Хост

`StepVehicleCamera` даёт машинной камере `FollowCamera::nearClipEnvironment` (земля —
`CalculateGroundHeight` по `Collision` у позиции прошлого вида) и рисует её ближнюю плоскость
(`CameraCurrent.NearClip`) и в третьем лице, как exe; раньше там оставалась плоскость Unreal.
Камера педа окружения не получает: её ближняя плоскость в третьем лице по-прежнему Unreal (из-за
головы CJ, см. `SaBootstrapGameMode.cpp`). `ImproveNearClip` педа в ядре перенесён и проверен
оракулом, но хосту для него нужна hit-модель CJ (`SaPedBoneHitModel`) и уровень воды — не
подключено. Прицепов в мире камеры нет: `towedEntity = −1`.

## Bug 12 (камера поезда в стене туннеля)

Исправления причины нет. Что проверено в ядре: поезд в прямом туннеле из боксов
(`camera_near_clip_behavior`, `TunnelChecks`) — без мира камера выходит за стены/крышу, с
`CameraCollision` 120 кадров подряд остаётся внутри. Проба `train_tunnel_probe` с режимом
`MODE_BEHINDCAR` и подтипом 6 даёт то же, что раньше (23,5 → 3,7 м). Отличия порта от exe,
найденные здесь и влияющие на поезд: ближняя плоскость (теперь как в exe, ≥ 0.3 и до 1 м).
Вывод этой сессии про взгляд назад/вбок («в exe вид не меняется и камера не защищена») был
неверным — см. «Режим поезда» выше и `docs/notes/trains.ru.md`, пятый разбор.

## Сверка (Unicorn)

`tools/prepare_camera_near_clip_oracle.py` → `tests/camera_near_clip_comparison.cpp`: 3000
случаев `ImproveNearClip` (машина любого подтипа, пед стоящий/плывущий/на парашюте/джетпаке,
никто), 3000 `CameraColDetAndReact` с машиной в `pIgnoreEntity` (тип и подтип случайные, ряды
0..19, попадание конуса и доля случайные; ~1000 со совпавшими source и target пропускаются — exe
читает там неинициализированную переменную), 1000 `CameraVehicleModeSpecialCases`. Итог: 6005
сравнений, 0 расхождений. Мутации порта пойманы 8 из 8: автомобильная ветка для всех (1779),
без `minDistance` мотоцикла (231), нижний предел 0.02 после `sideReach` (3), без запаса головы
(36), `<=` в пороге скорости (346), без 0.1 вертолёта (113), 0.11 вместо 0.1 у самолёта (35),
округление вместо усечения сантиметров (39). Оракул `follow_camera` (пешая камера) после правок —
0 расхождений.

Дополнение 2026-11-30 (ADR 0132): 1000 случаев `look` — `CCam::LookBehind` (0x520690) и
`CCam::LookRight` (0x520E40) exe в режимах 3 и 18, поезд (подтип 6) и машина, с
`CameraVehicleModeSpecialCases` и `CameraColDetAndReact` как оригинальный код (конус — заглушка,
`ImproveNearClip` — заглушка, считающая вызов). Сравниваются source, front, up, флаги
`m_bLookingBehind/Left/Right`, `gCurDistForCam`, ближняя плоскость, аргументы каста, вызов
`ImproveNearClip`. Первый прогон нашёл 14 расхождений в последнем бите у `LookRight` (её раньше
оракулом не сверяли): угол брался через `std::atan2`, а exe зовёт `CGeneral::GetATanOfXY`
(0x53CC70, октанты и float-константы); теперь `car_ai_detail::GetATanOfXYWide`. Тот же помощник
теперь даёт и курс в `ProcessFirstPersonVehicle` — это оракулом не сверено. Итог: 7005
сравнений, 0 расхождений. Мутации пойманы 6 из 6: 15.5 → `m_fCaMaxDistance` (534), 9 →
`m_fCaMaxDistance` (1137), 9 → 9.5 (1137), `atan2` вместо `GetATanOfXY` (14), без
`ImproveNearClip` у взгляда назад (337), подъём 0.1 → 0.2 у взгляда вбок (519).

## Не перенесено / не проверено

- `CCollision::CheckPeds` (0x4154A0) в конце `ImproveNearClip`; `CameraGenericModeSpecialCases`
  (предмет в руках — забота хоста через `extraEntitiesToIgnore`; машинные камеры его теперь
  очищают, как exe); у `CameraPedAimModeSpecialCases` — сущность, к которой прикреплён пед.
- `CalculateGroundHeight` оракулом не сверен (в оракуле `ImproveNearClip` он отвечает из кэша);
  проверен поведенческим тестом.
- Сборка Unreal, игра, кадр оригинала не делались.
