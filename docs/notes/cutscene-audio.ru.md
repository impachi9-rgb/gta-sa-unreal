# Звуковая дорожка кат-сцен

Баг 56: в кат-сценах нет диалогов. Причина: вызовы трека делал только отладочный путь хоста
`-SaCutscene=` (`LoadQueuedCutscene`/`StepCutscene`, коммит `cac1787`), а кат-сцены скриптов
(`LOAD_CUTSCENE` … `CLEAR_CUTSCENE` из main.scm, в том числе интро) шли мимо них. Теперь вызовы
сделаны там же, где в exe, — в `CCutsceneMgr` ядра, и общие для обоих путей.

## Адреса (gta_sa.exe 1.0 US)

| Что | Адрес | Порт |
|---|---|---|
| `CCutsceneMgr::FindCutsceneAudioTrackId`, таблица 151 запись по 8 байт | 0x5AFA50, 0x8D0AA8 | `AudioCutscene.cpp` (таблица читается из exe игрока до нулевого имени, ADR 0134) |
| `LoadCutsceneData_preload`: кроме «finale», `PreloadCutsceneTrack(id, true)` первым делом | 0x5B05E6 | `CutsceneManager::LoadCutsceneData` |
| `Update_overlay`, ветка 1 после `SetupCutsceneToStart`: `DisableEffectsLoading`, `DisableAllPedSpeech`, `PlayPreloadedCutsceneTrack` | 0x5B1799 (вызов Play) | `CutsceneManager::Update` |
| `DeleteCutsceneData_overlay`: `StopCutsceneTrack(true)`, `EnableEffectsLoading`, `EnableAllPedSpeech` | 0x5AFF75 (вызов Stop) | `CutsceneManager::DeleteCutsceneData` |
| `CAudioEngine::PreloadCutsceneTrack` (останавливает радио или трек, затем менеджер) | 0x507E30 | `AudioEngine::PreloadCutsceneTrack` |
| `CAudioEngine::PlayPreloadedCutsceneTrack` / `StopCutsceneTrack` | 0x507070 / 0x507080 | `AudioEngine` |
| `CAECutsceneTrackManager`: `Initialise`, `PlayPreloaded…`, `Stop…`, `IsActive`, `GetStatus`, `PauseTrack`, `StartTrackPlayback`, `CheckForPause`, `Service`, `PreloadCutsceneTrack` | 0x5B9630, 0x4DBE70, 0x4DBE80, 0x4DBEB0, 0x4DBEC0, 0x4DBF00, 0x4DBF10, 0x4DBF60, 0x4DBFB0, 0x4DC0E0 | `AudioCutsceneTrackManager` |
| `CAEPedSpeechAudioEntity::Disable/EnableAllPedSpeech` (флаг 0xB613E6) | 0x4E3EB0, 0x4E3EC0 | `AudioSpeechShared::allSpeechDisabled` |
| `CAudioEngine::Disable/EnableEffectsLoading` | 0x506E80, 0x506E90 | `AudioHardware` |
| `CAEStreamingChannel::GetPlayTime` (32 бита в EAX) | 0x4F19E0 | `AudioStreamingChannel::GetPlayTime` |

## Что перенесено

- Ядро: `CutsceneManager::Audio` — набор хуков (`std::function`), которые менеджер кат-сцен
  вызывает в тех местах и в том порядке, что exe; «finale» (`IsCutsceneFinale`) их не вызывает,
  кат-сцена без трека (id −1) не предзагружает, но остальное делает. Имя перед поиском обрезано
  до 7 букв, как и раньше в `LoadCutsceneData`.
- `AudioCutsceneTrackManager` теперь работает через интерфейс `AudioTrackHardware` (в движке —
  обёртка над `AudioHardware`, в тесте — запись вызовов); ожидание предзагрузки (`wait`) перенесено
  в сам менеджер, как в 0x4DC0E0: `GetTrackPlayTime` → `Service` → `CAEAudioHardware::Service`, пока
  статус не 2. Поля +0x14 (смещение старта) и +0x1C (флаги) — явные, всегда 0.
- Громкость: `StartTrackPlayback` — без басового эквалайзера, флаги канала 0x27
  (secondary | unduckable | clamp | not-stream, без `IsMusic`), −3 дБ. Значит, громкость трека —
  ползунок SFX, а не радио; фейдер потоков (0 при `ms_running`) его не глушит.
- Пропуск: как в exe, только завершает кат-сцену; трек останавливает `CLEAR_CUTSCENE` →
  `DeleteCutsceneData`.
- Часы кат-сцены трек не читают (exe: `ms_cutsceneTimerS += ms_fTimeStepNonClipped·0.02`, 0x5B17B8;
  поля `CAECutsceneTrackManager` +0x24/+0x28/+0x2C и 0x8AE588 только пишутся, никто не читает —
  проверено по ссылкам). Синхронизация — только общий старт в одном шаге.
- Хост `SaBootstrapCutsceneAudio.cpp`: хуки → `FSaAudio::Core()`, лог `LogSaCutsceneAudio`
  (предзагрузка, запрос старта, смена статуса после `Service`, остановка), `-SaCutsceneAudioSync`
  (раз в 5 с: время трека, время кат-сцены и их разность). Хуки проверяют, жив ли движок: в
  `EndPlay` звук выключается раньше, чем очищается кат-сцена.
- Из `-SaCutscene=`-пути (`LoadQueuedCutscene`, `StepCutscene`) старые вызовы убраны — теперь их
  делает ядро, иначе трек загружался бы дважды.

## Исправлено попутно

`AudioStreamingChannel::GetPlayTime` и `AudioStreamThread::GetTrackPlayTime` возвращали `int16`, а
в exe (0x4F19E0, 0x4F1530, 0x4D8F60) это полный EAX. Трек длиннее 32,767 с (интро) читался бы
отрицательным, а на 65,530 с — как −6 («остановлен»): менеджер ушёл бы в Off посреди кат-сцены,
`CLEAR_CUTSCENE` не остановил бы поток, радио сочло бы канал свободным. Обрезка до 16 бит
оставлена там, где она есть в exe: `GetChannelPlayTimes` (0x4D8820, массив `int16`) и
`RescaleChannelVolumes`.

## Не перенесено

- `CAEAmbienceTrackManager`: в `PreloadCutsceneTrack` ветка «играет эмбиент-трек →
  `StopAmbienceTrack(1)`» отсутствует (эмбиент-треков в порту нет).
- `CAEStreamThread`/`GetTrackLengthMs`/`GetPlayingTrackID`, которые `Service` вызывает и сохраняет
  в никем не читаемые поля, менеджер порта не вызывает.

## Отклонения

- Ожидание предзагрузки ограничено `kMaxWaitServices` = 1000 обслуживаниями (в движке с 5 мс
  паузой — до ~5 с); exe крутится бесконечно. Если поток не готов, хост пишет предупреждение.
- `AudioEngine::WaitForStream` (ожидание остановки радио/трека) обслуживает и трек, и радио, exe —
  только ожидаемый менеджер; оба менеджера в это время выключены, вызов ничего не меняет.

## Проверки

- Оракул `tools/prepare_cutscene_audio_oracle.py` → `tests/cutscene_audio_comparison.cpp`
  (`SA_CUTSCENE_AUDIO_EXE`): exe в Unicorn, `_stricmp` направлен в `___ascii_stricmp` (exe не
  вызывает `setlocale`, CRT в локали «C»). Таблица 151 имя, 952 поиска (каждое имя в 8 написаниях
  и чужие имена), 3004 последовательности (4 ручные + 3000 случайных), 58 791 операция — все
  вызовы `CAEAudioHardware`, статус, `GetCutsceneTrackStatus` и `IsCutsceneTrackActive` после каждой
  операции совпадают. Мутации: 5 из 5 пойманы (`<=` → `<` в `StopCutsceneTrack` — 773
  расхождения; без −7 в `WaitingStop` — 264; −2,9 дБ вместо −3 — 1117; поиск с учётом регистра —
  249; ожидание с обратным порядком вызовов — 2647).
- `cutscene_behavior`: порядок хуков для INTRO1A (трек 703), имени длиннее 7 букв, кат-сцены без
  трека и «finale».
- `audio_engine_game_data` (данные игрока): BCESAR2 → трек 626, ждущая предзагрузка до статуса 2,
  трек звучит, ждущая остановка.
- Цель Unreal `SaUnreal Win64 Development` собрана; прогон без окна — см. отчёт ветки.
- Сценарий `cutscene-audio` (баг 143) ждал трек 703 (INTRO1A), но INTRO из `main.scm` играет PROLOG1
  (706, ~20 с) и PROLOG3 (708, 80 с); 703 звучит только через `-SaCutscene=INTRO1A`. Сценарий
  проверяет 708: предзагрузка, старт, синхронизация на 66–79 с, `CLEAR_CUTSCENE` на 80 с, остановка.
- Не проверено: сравнение на слух с оригиналом; поведение при паузе меню во время кат-сцены
  (`CheckForPause` портирован и покрыт оракулом, но в игре не проверялся).
