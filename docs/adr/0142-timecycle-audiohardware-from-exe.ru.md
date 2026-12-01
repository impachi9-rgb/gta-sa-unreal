# ADR 0142: TimeCycle и вычисляющая часть AudioHardware переписаны по exe под оракулами

- **Статус:** предложено
- **Дата:** 2026-12-01
- **Группа:** совпадает с exe

## Контекст

`TimeCycle.*` и `AudioHardware.*` были адаптированы из gta-reversed (без лицензии; пункт 5
`docs/notes/gta-reversed-provenance.ru.md`, этап 1 `docs/plan-public-launch.ru.md`). TimeCycle
проверялся только сравнением с самим upstream (`timecycle_upstream_comparison`), у AudioHardware
оракула не было; `upstream_similarity.py` находил общие с тем же классом прогоны до 98 и 128
токенов.

## Решение

- **TimeCycle**: Initialise, CColourSet, AddOne, FindTimeCycleBox, CalcColoursForPoint, Update,
  FindFarClipForCoors, Start/StopExtraColour, SetConstantParametersForPostFX, а также
  DayNightBalance и серый под горизонтом переписаны по инструкциям exe. Новый оракул
  `tools/prepare_timecycle_exe_oracle.py` + `tests/timecycle_exe_comparison.cpp`;
  `timecycle_upstream_comparison` и `tools/prepare_timecycle_oracle.py` удалены.
- **AudioHardware**: то, что считает (таблица каналов, RescaleChannelVolumes, PlaySound до
  канала, GetChannelPlayTimes, преобразования байты↔мс, частота канала), вынесено в
  `AudioChannelTable` и функции `AudioBytesToMs`/`AudioMsToBytes`/`AudioChannelFrequency`, написано по exe,
  оракул `tools/prepare_audio_hardware_oracle.py` + `tests/audio_hardware_comparison.cpp`.
  Обёртка устройства (буферы, затухания, потоки) описана по поведению exe
  (`docs/notes/audio-hardware.ru.md`); места, где её текст повторял upstream (EQ баса, Service
  потокового канала), переписаны.
- Плашки Plugin-SDK и разделы THIRD_PARTY_NOTICES для этих файлов сняты.
- `tools/upstream_similarity.py --runs N` печатает все общие прогоны, а не только самый длинный.

Что exe делает не так, как прежний порт (наследство upstream), теперь как в exe:

- TimeCycle: «пропуск 255» у каналов зоны доп. цвета в exe никогда не срабатывает (сравнение
  расширенного байта с −1); дальность зоны смешивается с меньшей из двух всегда; константы
  ×0.01, ×1/3, ×1/300, ×0.001, ×1/120 вместо делений; порядок суммы в расстоянии до зоны;
  серый под горизонтом — целый байт до смешивания. На стоковом timecyc.dat «пропуск 255» ни на
  что не влиял (ни один такой канал погод 21/22 не равен 255).
- AudioHardware: GetChannelPlayTimes заполняет на одно время меньше, чем слотов; PlaySound
  ставит флаги канала; частота канала — 16 бит; неприглушаемая сумма прибавляет binary64 из pow;
  дБ = AudioLog10 × 20 с одним округлением.

## Отвергнутые варианты

- Оставить сравнение с upstream — доказывает совпадение с gta-reversed, не с exe, и не видело
  расхождений выше.
- Оракул для потоков, DirectSound и плавных затуханий — это не арифметика, а устройство: порт
  заменяет его микшером; поведение описано, а не сверено.

## Измеренный результат

- `timecycle_exe_comparison`: 23 412 из 23 412 случаев (60 последовательностей). Кадры оригинала
  (`timecycle_frames_comparison`, журнал dawn-colours): 22 кадра, 792 значения, 0 расхождений.
- `audio_hardware_comparison`: 58 649 из 58 649.
- Все тесты audio*/radio* и сравнения аудио с exe (29) проходят.
- `upstream_similarity.py`: TimeCycle — самый длинный общий прогон 32 токена (было 99);
  AudioHardware.cpp — 43 (было 128), AudioHardware.h — 39 с тем же классом.
- `public_audit.py --tree`: эти файлы больше не third-party.
- Намеренные поломки, TimeCycle: поймано 14 из 18 (порядок суммы в расстоянии, «пропуск 255»,
  сила ÷100, высокая камера ÷300, серый не байтом, доп. цвет ÷120, освещённость ÷100, туннель без
  `keepSky`, край карты ÷1000, дальность только ближе, HighLightMinIntensity в 16 битах, dirMult без
  байта, ограничение неба до 16 бит, ограничение LOD). Не пойманы: z-допуск ÷3 (на границе вес
  зоны ≈ 0), смог при весе 0 и ничья в ярчайшем канале (эквивалентны), strtof вместо strtod
  (sscanf в оракуле эмулирован, двойное округление случайно не встречается).
- Намеренные поломки, AudioHardware: поймано 14 из 17 (все времена в GetChannelPlayTimes, сумма
  с округлённым gain, log во float, спад 1.0 дБ, флаг медленного спада, процент ÷100, беззнаковый
  остаток, флаги не ставятся, нет предела масштаба, байты/мс во float, тишина при любом
  отрицательном времени, длина 32 бита, сравнение позиции без знака, частота с насыщением). Не
  пойманы: ничья доли и усечённой громкости (эквивалентны), двойное округление деления
  (случайно не встречается), `<=` вместо `<` для −0 (компилятор даёт ту же minss).

## Как вернуть поведение exe / выключить

Это и есть поведение exe. SilentPatch-исправление timecyc.dat остаётся опцией `Load(...,
silentPatch)`, как раньше.

## Где код

- Файлы: `Source/SaGameCore/Private/TimeCycle.cpp`, `Public/TimeCycle.h`,
  `Source/SaGameCore/Private/AudioHardware.cpp`, `Public/AudioHardware.h`,
  `tools/prepare_timecycle_exe_oracle.py`, `tools/prepare_audio_hardware_oracle.py`,
  `tests/timecycle_exe_comparison.cpp`, `tests/audio_hardware_comparison.cpp`,
  `tools/upstream_similarity.py`
- Заметки: `docs/notes/timecycle.ru.md`, `docs/notes/audio-hardware.ru.md`
