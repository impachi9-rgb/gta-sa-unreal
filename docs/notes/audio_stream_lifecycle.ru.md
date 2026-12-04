# Управление CAEStreamThread (issue #165)

Первым прочитан gtasa-pc-matching, `ac29aa596db878bc989dfff109052c0ed3f5845b`,
`src/Game/Audio/AEStreamThread.cpp/.h` (GPL-3.0). Дополнительно gta-reversed,
`7beed6d04dc4a113dcce06e096c1d432882896de`, `source/game_sa/Audio/AEStreamThread.cpp`.
Проверены инструкции пользовательского GTA SA 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

Перенесены десять функций: `0x4F11E0` destructor, `0x4F11F0` Start,
`0x4F1200` Pause, `0x4F1210` Resume, `0x4F1220` WaitForExit,
`0x4F1550` GetTrackLengthMs, `0x4F1560` GetActiveTrackID,
`0x4F1570` GetPlayingTrackID, `0x4F1580` StopTrack, `0x4F1590` Stop.

Start публикует active=1 до ResumeThread; Pause/Resume не меняют флаги.
Wait передаёт INFINITE (uint32 max). StopTrack ставит stopRequested=1.
Stop сначала очищает active, затем при initialized!=0 и ненулевом loader
уничтожает и освобождает loader, и только после этого очищает initialized.
Указатель loader остаётся stale, как в EXE; повторный Stop не освобождает его
снова. gta-reversed использует exchange(initialized,false) перед delete,
что отличается от порядка EXE и не перенесено. Stop не закрывает handle.
Destructor удаляет только critical section. Три getter сохраняют полные int32.

AudioStreamLifecycle — явное состояние, а не x86 layout и не RAII owner.
Хост владеет ресурсами и вызывает DestroyAudioStream ровно один раз, пока
mutex ещё жив. Сервисы синхронны, не бросают исключений и не меняют состояние.
Вызывающий код синхронизирует доступ к этому обычному, не atomic, состоянию.
ReleaseLoader включает destructor и deallocation хостового ресурса.
Используются существующие схемы resource services/handles ADR 0202/0220;
нового ADR нет. Ядро не включает Windows headers и не создаёт потоки.

Oracle создан tools/new_oracle.py, использует ExeOracle и OracleFixture:
tools/prepare_audio_stream_lifecycle_oracle.py и
tests/audio_stream_lifecycle_comparison.cpp. 1024 последовательности вызовов,
снимки состояния в момент каждого сервиса, полные signed ID/длины,
non-boolean bytes, null/non-null loader, повторный Stop и stale handle.
Подменены только Windows Suspend/Resume/Wait/DeleteCriticalSection и free
`0x8214BD`. Оригинальный loader destructor `0x4E0940` выполняется; его поля
обнулены, поэтому внутренние открытые файлы и буферы loader не проверяются.
Thread scheduler, реальная синхронизация, декодирование и аудиовывод не
проверены. Игровые файлы и fixtures не входят в Git.

Oracle: 1024 случая, 0 расхождений. Четыре компилируемые ошибки пойманы:
active публикуется после Resume — 768 расхождений; initialized очищается
до delete — 384; повторный Stop снова освобождает loader — 1536;
timeout 0 вместо INFINITE — 1024. После восстановления — 0 расхождений.

Полная Release headless-сборка и DLL-interface check прошли. Финальный
ctest: 380 тестов, 372 passed, 0 failed, 8 skipped, 127,18 с. Пропущены
timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx:
нет требуемых игровых данных quick path. Python 3.13.14, Unicorn 2.1.4,
Capstone 5.0.7, MSVC 19.44, CMake 4.5.1.

AudioHardware уже используется через SaAudio.h. Новые helpers пока не
вызываются production: предполагаемый потребитель — жизненный цикл worker
в SaAudio/AudioHardware при подключении асинхронного streaming backend.
Это дополнение ядра, не завершённая игровая механика. Unreal не собирался;
игра, звук и производительность не проверялись.
