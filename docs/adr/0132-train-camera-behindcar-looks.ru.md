# ADR 0132: камера поезда — MODE_BEHINDCAR (3), взгляд назад и вбок как у машины (баг 12)

- **Статус:** предложено
- **Дата:** 2026-11-30
- **Группа:** совпадает с exe

## Контекст

Баг 12: камера локомотива уходит в стену туннеля. В ded63d1 порт дал поезду режим `1` с
подписью `MODE_BEHINDCAR` и решил, что `CCam::LookBehind` / `LookRight` в этом режиме вида не
меняют: в туннеле при взгляде назад или вбок камера оставалась там, куда её поставил
`Process_FollowCar_SA` при прошлом взгляде вперёд, без каста от стен.

По exe это неверно:

- `CCamera::CamControl` 0x528148: при `+0x590 == 6` (EDI = 6 с 0x5280B2) режим `3`
  (`MODE_BEHINDCAR` по `eCamMode`; `1` — это `MODE_TOPDOWN`).
- `CCam::Process` 0x52797D: таблица 0x527F4C отправляет режимы 3 и 18 в один обработчик
  (0x527997, `Process_FollowCar_SA`); режим 1 ушёл бы в `default` (0x527C5D).
- `CCam::LookBehind` 0x52069B..0x5206AB и `CCam::LookRight` 0x520E4C..0x520E5D считают машинными
  режимы 18, 22 и 3. В режиме 3 взгляд назад ставит камеру на 15.5 м (0x5207C1) вместо
  `m_fCaMaxDistance`, взгляд вбок — на 9 м (0x520F17); оба делают
  `CameraVehicleModeSpecialCases` и `CameraColDetAndReact` с локомотивом в `pIgnoreEntity`.

## Решение

Хост даёт поезду `sa::cam_mode::BehindCar` (3). `FollowCamera::FinishCarFrame` больше не
пропускает взгляды: `LookBehindVehicle` / `LookRightVehicle` получают режим и берут 15.5 / 9 м
вне режима 18. Переход камеры при посадке в поезд и выходе из него по-прежнему идёт как для
режима 18 (ветка `MODE_BEHINDCAR` в `StartTransition` не перенесена; хост пишет это в лог один
раз).

Инструмент: `-SaCameraWallCheck` — каждый кадр машинной камеры луч
`CollisionWorld::ProcessLineOfSight` от машины к нарисованной камере (машина игнорируется); в лог
каждые 300 кадров — сколько кадров камера была за стеной, из них при взгляде назад/вбок, и
насколько глубоко. Это проверка, а не код exe. Сценарий `train-tunnel-camera` ведёт поезд по
туннелю пути 0 (185 м), смотрит назад, влево и вправо и требует ноль кадров за стеной.

## Отвергнутые варианты

- Оставить режим 1 и ветку «вид не меняется» — противоречит дизассемблеру (см. выше) и оставляет
  камеру в туннеле без каста.
- Сразу перенести переход камеры для режима 3 — меняет вход/выход из поезда и перенос камеры
  (баг 21), к туннелю не относится; отдельная работа.

## Измеренный результат

Дополнение 2026-12-01: первый прогон сценария `train-tunnel-camera` дал кадры камеры за потолком
тоннеля (1–7 см) и при взгляде вперёд: доля каста упирается в `minDistance` ряда 11 (0.1), ниже
которой `CameraConeCastVsWorldCollision` (0x41B000) не ищет. Это поведение exe, поэтому сценарий
больше не требует 0 кадров за стеной (`docs/notes/trains.ru.md`).

Оракул `tools/prepare_camera_near_clip_oracle.py`: 1000 новых случаев `look` (LookBehind /
LookRight exe в режимах 3 и 18, машина и поезд); всего 7005 сравнений, 0 расхождений после замены
`std::atan2` на `GetATanOfXY` (0x53CC70) в `LookRight`; мутации пойманы 6 из 6
(`docs/notes/camera-near-clip.ru.md`). Поведенческий тест `camera_near_clip_behavior`
(`TunnelLookChecks`): поезд в туннеле из боксов в режиме 3 смотрит назад, влево и вправо —
камера внутри; без мира вбок она за стеной. Unreal не собирался, игра и сценарий не
запускались.

## Как вернуть поведение exe / выключить

Это и есть поведение exe; прежнего (режим 1) опцией не вернуть.

## Где код

- Файлы: `Source/SaGameCore/Private/FollowCameraFollowCar.cpp`, `FollowCameraLook.cpp`,
  `Public/FollowCamera.h`; хост `Source/SaUnreal/Private/SaBootstrapVehicle.cpp`
  (`CheckVehicleCameraWall`), `SaBootstrapCameraTransition.cpp`; оракул
  `tools/prepare_camera_near_clip_oracle.py`, `tests/camera_near_clip_comparison.cpp`; сценарий
  `train-tunnel-camera` в `tools/scenarios.json`.
- Заметки: `docs/notes/camera-near-clip.ru.md`, `docs/notes/trains.ru.md`.
