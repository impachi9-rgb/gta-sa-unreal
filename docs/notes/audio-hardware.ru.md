# Аудиожелезо: CAEAudioHardware и каналы

Ядро: `Source/SaGameCore/Private/AudioHardware.cpp`, `Public/AudioHardware.h`. Кода gta-reversed в
файлах нет (ADR 0142): то, что считает, написано по exe и сверено с ним; остальное — обёртка
устройства, её поведение описано ниже по инструкциям exe.

## Что считает (под оракулом)

| Функция exe | Адрес | В порту |
| --- | --- | --- |
| CAEAudioHardware::AllocateChannels | 0x5B9340 | `AudioChannelTable::Allocate` |
| SetChannelVolume / SetChannelFlags / SetChannelFrequencyScalingFactor | 0x4D8870 / 0x4D9500 / 0x4D8960 | `AudioChannelTable::Set*` |
| GetChannelPlayTimes | 0x4D8820 | `AudioChannelTable::GetPlayTimes` |
| PlaySound (после загрузчика банков) | 0x4D86B0 | `AudioChannelTable::PlaySound`, `StartPosition` |
| PauseAllSounds / StopSound | 0x4D95F0 / 0x4D88E0 | `PauseAll` / `Stop` |
| RescaleChannelVolumes (Service, ResumeAllSounds) | 0x4D8990 | `AudioChannelTable::Rescale` |
| Set*/Get* множителей громкости | 0x4D9530..0x4D95B0 | поля `AudioChannelTable` |
| CAEAudioUtility::ConvertFromBytesToMS / ConvertFromMSToBytes | 0x4D9EF0 / 0x4D9F40 | `AudioBytesToMs` / `AudioMsToBytes` |
| CAEAudioUtility::AudioLog10 | 0x4D9E50 | `Log10Extended` |
| частота в CAEAudioChannel::SetFrequencyScalingFactor и CAEStreamingChannel::SetFrequencyScalingFactor | 0x4D7D57, 0x4F20D1 | `AudioChannelFrequency` |

Оракул: `tools/prepare_audio_hardware_oracle.py` (CMake `SA_AUDIO_HARDWARE_EXE`, тест
`audio_hardware_executable_comparison`, `tests/audio_hardware_comparison.cpp`). Каналы — заглушки с
виртуальными GetPlayTime/GetLength из генератора; Play, Stop, SetFrequencyScalingFactor и
CAEAudioChannel::SetVolume записываются; pow (SSE2-путь), floor и AudioLog10 exe работают как есть.
8 000 преобразований, 3 000 частот каналов и 40 последовательностей по 400 вызовов на одном
объекте, включая «сцены», где громкость и флаги задаются всем каналам сразу. Итог: 58 649 из
58 649 совпадают.

### Что exe делает не так, как прежний порт (наследство upstream)

- **GetChannelPlayTimes заполняет на одно значение меньше**, чем слотов у ручки: счётчик в exe —
  `число − 1` (0x4D8836). Время последнего канала ручки менеджер звуков не получает никогда.
  Upstream и прежний порт заполняли все. Сейчас — как exe; влияние на `AudioSoundManager`
  (последний канал его ручки) должна оценить сессия аудиоядра.
- PlaySound записывает флаги воспроизведения в флаги канала (0x4D87F3) — прежний порт этого не
  делал, и ducking видел устаревшие флаги.
- Частота буфера — 16 бит: 48 кГц ×2 звучит на 30 464 Гц. Прежний порт держал 32 бита.
- Суммы громкостей: pow оставляет binary64, сумма неприглушаемых каналов прибавляет неокруглённое
  значение; дБ = AudioLog10 (на x87) × 20 с одним округлением.
- Процент старта — `floor(pos × 0.01 × длина)`, а не деление на 100; длина статического канала —
  16 бит со знаком.
- Преобразования байты↔мс: `rate × channels × 0.002` и одно округление деления/умножения на x87.

## Обёртка устройства (по поведению exe)

Без оракула — это DirectSound и потоки, а не арифметика. Что порт воспроизводит:

- **Статический канал** (CAEStaticChannel 0x4F0BD0..0x4F10D0): буфер звука, петля начинается с
  `loopOffset`; интро кладётся в конец буфера из целых петель (не меньше 24 000 байт), позиция
  старта переводится в байты; громкость меняется плавно, если разница больше 60 дБ (порог
  0x858B34), иначе сразу. Частота 0 — пауза с затуханием.
- **Плавные затухания** (CAESmoothFadeThread): −2 — вход за 28 мс, −1 — выход за 30 мс; порт
  ведёт их в микшере по амплитуде.
- **Потоковый канал** (CAEStreamingChannel 0x4F1870..0x4F2550): кольцо 2 × 0x60000 байт, слот
  доливается, когда курсор ушёл в другой слот; состояния −7..−1 как в exe, Stopping останавливает
  буфер после шести проходов; время воспроизведения пересчитывается не чаще раза в секунду.
- **Поток треков** (CAEStreamThread 0x4F1230..0x4F1680): цикл 5 мс + 100 мс, смещение старта по
  модулю длины трека, следующий трек того же темпа подхватывается без паузы.
- **Загрузчик банков** (CAEMP3BankLoader 0x4DFE30..0x4E08F0): 50 запросов, 45 слотов, чтение
  завершается на следующем Service.
- **Микшер** — замена DirectSound: линейная интерполяция, панорама по азимуту (постоянная
  мощность), EQ баса — два пиковых биквада RBJ с параметрами DSFXParamEq из 0x8CBA70; частота 0
  играет с исходной (DSBFREQUENCY_ORIGINAL).

## Отличия

- Буферы, панорама, EQ и затухания — программные, а не DirectSound; их отклонения от железа не
  измерены.
- Таблица EQ баса (6 полос по 3 float, 0x8CBA70) записана в коде литералами — это таблица данных
  exe (для сессии «таблицы exe», ADR 0134).

## Что проверено, что нет

Проверено: ядро собрано; `audio_hardware_comparison`, все тесты `audio*`/`radio*` и сравнения
аудио с exe (29 тестов) проходят. Не проверено: сборка Unreal, звук в игре, сценарии со звуком
(`radio`, `traffic-sounds`, `gun-reload`, `cutscene-audio`, `carjack-sounds`, `collision-sounds`,
`bicycle-sounds`, `wasted-fall-sounds`, `engine-damage-sound`, `jetpack-sound-nozzles`).
