# Звуки угона, дверей машины и взрыва (баг 24)

Источник — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), Ghidra-анализ (`sa-exe`) и дизассемблер; gta-reversed —
только карта имён. Код gta-reversed не переносился.

## Файлы

- Ядро: `Source/SaGameCore/Public/AudioJackExplosion.h`, `Private/AudioJackExplosion.cpp`; правки в
  `AudioEntities.h/.cpp` (`AudioPedEntity::HandlePedJacked`, `UpdateParameters`), `AudioVehicle.h/.cpp`
  (`AudioVehicleEntity::AddAudioEvent`), `AudioEngine.h/.cpp` (`Explosion()`, загрузка банков).
- Оракул: `tools/prepare_jack_explosion_audio_oracle.py` → `tests/jack_explosion_audio_comparison.cpp`, CMake
  `SA_JACK_EXPLOSION_AUDIO_EXE` (`cmake/Audio.cmake`); порча — `tests/data/jack_explosion_audio_mutations.json`.
  Поведенческий тест — `tests/audio_jack_explosion_behavior.cpp` (с `SA_AUDIO_GAME_DIR` — на банках игрока).
- Хост: `SaAudio.h/.cpp` (`VehicleAudioEvent`, `PedAudioEvent`, `UpdatePedAudio`, `ExplosionAudio`), по одному вызову в
  `SaBootstrapCarJack.cpp`, `SaBootstrapVehicle.cpp` (`SetDoor`), `SaBootstrapExplosions.cpp` (`FWorld::Audio`).
- Сценарий `carjack-sounds` в `tools/scenarios.json`.

## Что перенесено

| Функция exe | Адрес | Что в порте |
| --- | --- | --- |
| CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateFirstSubTask | 0x648A10 | событие звука по группе анимаций машины (handling +0xDE) и двери: таблица 0x648B54 / 0x648B44 — группы 0, 13, 14, 18, 19, 22, 23, 28: дверь 10 → 0x45 (удар), дверь 8 → 0x46 (головой о панель), иначе нет; группа 1 → 0x47; группа 17 → 0x49; группы 15, 24 и 16 через дверь 8 берут другую подзадачу (0x2C0) без звука |
| CAEPedAudioEntity::AddAudioEvent | 0x4E2BB0 | события 0x45..0x49 → HandlePedJacked (таблица 0x4E2E9C) |
| CAEPedAudioEntity::HandlePedJacked | 0x4E2350 | банк оружия 143 в слоте 5 (нет — загрузить, если не играет мелодия загрузки, и ничего не звучит); затем первый звук (0x3A удар / 0x32 удар головой), звук попадания `GetRandomNumberInRange(40..43 / 36..39)`, оба с задержкой; банк шагов 0 в слоте 41 (нет — загрузить, без звука падения), звук 0 — падение позже. Задержки, мс: 0x45 — 500 и 2133; 0x46 — 933 и 2633; 0x47 — 900 и 2800 (без первого); 0x48 — 33 и 366; 0x49 — 266 и 833 (без первого). Звуки: громкость строки события EventVol.dat, затухание 2.0, скорость 0, флаги 0x84, событие и `m_ClientVariable` = время (беззнаковое 32 бита) + задержка как float |
| CAEPedAudioEntity::UpdateParameters | 0x4E1180 | события 0x3C..0x49 при позиции ≥ 0: скорость 1.0, когда время ≥ `_ftol(m_ClientVariable)` (младшие 32 бита, беззнаковое сравнение) |
| CAutomobile::OpenDoor (звук) | 0x6A6AE0 | закрытая дверь, которая сдвинулась → событие 0x4E + дверь (eDoors; 0x50 левая передняя, 0x51 правая); открытая при ratio 0 → 0x54 + дверь |
| CVehicle::ProcessOpenDoor (флаг звука) | 0x6D56C0 | OpenDoor со звуком везде, кроме CAR_open до начала тайминга (ratio 0 без звука) |
| CAEVehicleAudioEntity::AddAudioEvent (двери) | 0x4F6420 | банки 138/19, 39/2 и 27/3 все загружены, иначе ничего (загрузки не просит); звук банка VEHICLE_GEN по типу двери (таблицы 0x4F754C / 0x4F7560; неизвестный тип — как тип 2), громкость строки 0x4E (открытие) / 0x54 (закрытие), затухание 1, скорость 1, разброс 0.02 (пишется после Initialise) |
| CAEExplosionAudioEntity::StaticInitialise | 0x5B9A60 | банк 52 в слот 4 в `CAudioEngine::Initialise` (после машин, до погоды, 0x5B9DDA) |
| CAEExplosionAudioEntity::AddAudioEvent | 0x4DCBE0 | AE_EXPLOSION (0x81): банк 52/4 (нет — загрузить); индекс высоты +0x7C = (индекс + 1) % 3, высоты 1.12 / 1.0 / 0.88 (0x8AE58C); звуки 4, 3, 2 в точке взрыва (затухание 2, 4, 7.5, флаги 4, разброс 0.06); два звука 1 «перед слушателем» в (−1, 0, 0) и (1, 0, 0), флаги 0x1405, затухание 12, громкость `GetDistanceAttenuation(|отн. камеры| / 12) + громкость − 3`, `ResolveProbability(0.5)` решает, какой из двух выше на 2^(1/4). Порядок rand(): три RequestNewSound (разброс скорости), потом вероятность — сохранён |
| CAEExplosionAudioEntity::UpdateParameters | 0x4DCB90 | при позиции > 0 громкость −1 дБ за обновление, не ниже 0 |
| CAECollisionAudioEntity::InitialisePostLoading | 0x4DA050 | порт грузил только банк столкновений; теперь и банк попаданий пуль 27/3 (нужен звукам дверей) |

Хост вызывает AddExplosion ядра (`Explosion.cpp` уже звал `world.Audio(...)` в точках exe, 0x737092 / 0x737260 —
только при `m_bMakeSound` и созданной системе частиц); теперь это `FSaAudio::ExplosionAudio`.

## Хост

- Угон: в момент начала вытаскивания (там же, где лог `Car jack: pulling out ...`) — `PedAudioEvent` жертвы в месте
  двери; пока жертва в анимации CAR_jacked, её позиция обновляется (`UpdatePedAudio`). Сущность педа живёт 5 с после
  последнего обновления (звуки привязаны к педу и идут за ним).
- Двери: `SetDoor` (открытие, закрытие изнутри и снаружи, выход) — событие `CarOpenDoorAudioEvent` для сущности звука
  машины игрока (`Audio->Vehicle` её создаёт).
- Взрыв: `FWorld::Audio` в `SaBootstrapExplosions.cpp`.
- Логи (`LogSaAudio`): `Audio: ped <id> event 0x45 (jacked): 3 sounds, 0 bank loads, at ...`,
  `Audio: vehicle event 0x50 (door opens): 1 sounds.`, `Audio: explosion at ...: 5 sounds.`

## Не перенесено / отклонения

- Звуки угона мотоцикла (0x48 из `CTaskSimpleBikeJacked`, 0x64CBCA) — угона мотоциклов в порте нет.
- В `CreateFirstSubTask`: остановка радио (`PlayerAboutToExitVehicleAsDriver` / `CPed::SetRadioStation`) для
  вытаскиваемого водителя и сама подзадача 0x2C0 — это код задач, не звук; хост выбирает анимацию как раньше.
- `CAutomobile::OpenDoor`: `CEventSoundQuiet` (шум двери для пешеходов, 60 / 120), смена статуса повреждений двери,
  флаги атомиков — не портированы. Дверь в хосте — `CarDoorAngle` (угол = ratio · открытый, закрыто при 0), не
  `CDoor` из `CarDamage.h`; «закрыта» = ratio 0.
- `CAEPedAudioEntity::UpdateParameters`: ветки jetpack/ветра (+0x9C, +0xA0, +0xA4, +0x150) и громкость всплеска
  (события 0x4A, 0x4B) — в порте пед таких звуков не играет.
- Прочие события `CAEVehicleAudioEntity::AddAudioEvent` (шины, стекло, столкновения, …) не портированы —
  `AddAudioEvent` возвращает −1.
- Звук двери только у машины игрока (у машин трафика нет сущности звука, пока они не машина игрока); пассажиры,
  выходящие сами (`CAR_getout_*` в `SaBootstrapCarJack.cpp`), дверьми не управляют — и звука нет.
- Первый взрыв/угон после старта может молчать так же, как в exe, если нужный банк ещё не в слоте (exe только
  ставит загрузку).

## Проверено

- Оракул (Unicorn, сам exe; x87 PC=24): `CreateFirstSubTask` 840 случаев (группы 0..40 и 255, пять дверей, игрок /
  нет, водитель / нет), `HandlePedJacked` 1080 (события 0x45..0x49, все состояния банков и мелодии, времена около
  2^24, 2^31, 2^32), `UpdateParameters` педа 3240, двери 2016 (события 0x4E..0x59 и два вне таблицы, типы −100..100,
  все 8 сочетаний банков), взрыв 1152 (банк, индекс −1..127, громкость, 8 положений относительно камеры,
  вероятность), `UpdateParameters` взрыва 28. Всего 8356, расхождений 0. `GetDistanceAttenuation` в оракуле
  выполняется кодом exe, в порте — своим (тоже совпадает).
- Индекс высоты ниже −1 не проверяется: в exe он читает перед таблицей (недостижимо: индекс начинается с 0).
- Порча: 23 из 23 поймано. Две первоначальные поломки оказались равносильными и заменены: «группа 24 даёт звук»
  (у групп 15, 16, 24 и так нет события по таблице) и «сумма квадратов в другом порядке» (разница теряется в
  ступенчатой таблице затухания).
- `CAutomobile::OpenDoor` оракулом не сверен (RW-фреймы и события); выбор события проверен поведенческим тестом.
- `audio_jack_explosion_behavior` на банках эталонной установки: банки 52/4 и 27/3 загружены; угон через дверь 10 —
  три звука молчат до 500 мс, удар и попадание после 500 мс, падение после 2133 мс; двери Infernus — по звуку;
  взрыв — 5 звуков, передние теряют громкость. `audio_weather_behavior` и `audio_engine_behavior` проходят и после
  ранней загрузки банка взрывов.
- Сборка ядра, сборка `SaUnreal Win64 Development`.

## Не проверено

- Игра не запускалась: ни сценарий `carjack-sounds`, ни звук на слух, ни сравнение с оригиналом.
