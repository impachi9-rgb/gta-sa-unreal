# Звук заноса и повреждённого двигателя (баги 119, 125)

Ветка `agent/vehicle-bugs-98`. Источник истины — gta_sa.exe 1.0 US (MCP `sa-exe`);
gta-reversed — карта имён. Продолжение `audio.ru.md` и `collision-audio.ru.md`.

## Что было не так

`CAEVehicleAudioEntity::ProcessVehicle` (0x501E10) вызывает для машины, мотоцикла и велосипеда
ещё несколько функций, кроме двигателя. В порте их не было вовсе (`port_status 0x501E10`:
`NOT CITED`):

- **119.** `ProcessEngineDamage` (0x4FAE20) — «больной» двигатель. Без неё повреждённая машина
  звучала как целая.
- **125.** `ProcessVehicleSkidding` (0x4F8F10) — петля заноса шин. Для велосипеда
  (`VEHICLE_SOUND_BICYCLE`) это единственный звук колёс кроме качения/трещотки; без неё
  торможение юзом и занос были беззвучны. Ей нужен `UpdateGasPedalAudio` (0x4F5EB0).

## Как в exe

- `UpdateGasPedalAudio` (0x4F5EB0): `m_GasPedalAudioRevs` (`CAutomobile` +0x964, `CBike` +0x808)
  тянется к |`m_fGasPedal`|, вверх не больше 0.09 (0x8CBC24), вниз не больше 0.07 (0x8CBC28) за
  вызов. Читает его только звук; в порте поле живёт в `AudioVehicleEntity`.
- `ProcessEngineDamage` (0x4FAE20): здоровье < 390 — обе петли, 390..650 — только первая,
  тонущая машина — только вторая. Вторая петля только у `VEHICLE_SOUND_CAR` и только с
  `bEngineOn`. `m_bSoundsStopped` гасит обе. Доля скорости `|v / maxVelocity|`, не больше 1;
  без трансмиссии 0.
  - петля 9: банк 0x8F (оружие) в слоте 5, звук 0x1C, скорость 0.9..1.1, громкость −24..−21,
    затухание 1;
  - петля 10: банк 0x8A (общие звуки машин) в слоте 19, звук 2, скорость 0.9..1.2,
    громкость −24..−18, затухание 2.5; тонущая: громкость −6, скорость ×0.7.
  - Диапазоны `max − min` считают статические инициализаторы 0x84D230..0x84D29C
    (0xB6BAA0..0xB6BAAC).
- `UpdateGenericVehicleSound` (0x4FAD40): первая инструкция в образе — переход на заплатку
  0x401F7E (`movsx eax, word [esp+4]`) и назад. Новый звук, только если банк уже в слоте;
  иначе громкость и скорость держимого. К громкости прибавляется
  `m_fGeneralVehicleSoundVolume`.
- `ProcessVehicleSkidding` (0x4F8F10): машина (4 колеса, `m_nNumContactWheels` +0x960, состояния
  +0x968, счётчики колёс +0x7F4) или байк (2 колеса, +0x804, +0x80C, +0x730 — у байка это
  счётчики линий 0 и 1, обе переднего колеса; так в exe). Другие типы выходят до
  `PlaySkidSound`. Колесо в состоянии 0 или без касания не считается; занос передних колёс
  (0 и 2) считается, только пока заносит заднее. Ведущее колесо — `GetVehicleDriveWheelSkidValue`
  (0x4F5F30), ведомое — `GetVehicleNonDriveWheelSkidValue` (0x4F6000; у велосипеда ×0.2). Неизвестный
  тип привода прибавляет прошлое значение (переменная не сбрасывается).
  - Звук: велосипед — 0, −12 дБ, скорость 0.25·s + 0.9; трава — 6, −12, 0.2·s + 0.9; гравий,
    песок, вода — 8, −9, 0.2·s + 0.9; иначе 0x18, 0, 0.125·s + 0.8 (мотоцикл ×1.2); самолёт и
    вертолёт +12 дБ.
  - Громкость `0xB6B9E0 + смещение + 20·log10(s / колёс)`; 0xB6B9E0 нигде не пишется (0). Ниже
    −100 или при s/колёс ≤ 1e−5 — звук −1.
- `PlaySkidSound` (0x4F8360): `CAETwinLoopSoundEntity` (слот 19, звук и звук+1, 200..1000 мс),
  затухание 2.5; смена звука останавливает петлю.

## Порт

- Ядро: `AudioVehicleSkid.h/.cpp` — `AudioUpdateGasPedalRevs`, `AudioPlanEngineDamage`,
  `AudioDriveWheelSkidValue`, `AudioNonDriveWheelSkidValue`, `AudioPlanVehicleSkid`.
  `AudioVehicleEntity::Service` вызывает их в порядке `ProcessVehicle`; занос машины и
  мотоцикла на рельсах (`STATUS_SIMPLE`) пропускается, велосипеда — нет. Гудок в порте
  обрабатывается до заноса (в exe после) — звуки разные, порядок на них не влияет.
- `CTimer::ms_fTimeStep != 0` порт берёт как «не пауза» (`AudioClock::paused`).
- Хост (`SaAudio.cpp`, `FillSkidAndDamage`): тип машины, педаль газа, здоровье, колёса, тип
  привода и звуковой класс поверхности контакта (`SurfaceInfos::IsAudio*`).
  Лог: `Audio: damaged engine loop 9|10 ...`, `Audio: skid loop sound N ...` (по одному разу).
- `UpdateGasPedalAudio` в exe вызывается раз в кадр звука; в порте — раз в шаг звука машины
  (`Service`), как и остальной звук двигателя.

## Проверка

`tools/prepare_vehicle_skid_audio_oracle.py` (Unicorn, PC=24, исходный код exe):
3000 случаев `UpdateGasPedalAudio`, 6000 `ProcessEngineDamage` (с записью вызовов
`UpdateGenericVehicleSound` и остановок звуков 9/10, проверкой `SetFlags(4, 0)` перед
`StopSound`), 12000 `ProcessVehicleSkidding` (машина, байк, прочие типы; `PlaySkidSound`
перехвачен). Тест `vehicle_skid_audio_executable_comparison` (`SA_VEHICLE_SKID_AUDIO_EXE`):
21000 случаев побитно. Мутации: 7 из 7 неэквивалентных пойманы (восьмая оказалась
эквивалентной).

Сценарии `engine-damage-sound`, `bicycle-skid` добавлены, за кадром не запускались.
Не проверено на слух.

## Не перенесено

`ProcessVehicleRoadNoise` (0x4F8B00), `ProcessVehicleFlatTyre` (0x4F8940), `ProcessReverseGear`,
`ProcessRainOnVehicle`, `ProcessNitro`, `ProcessMovingParts` — по-прежнему нет.
