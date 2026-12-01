# Звук (P8): SFX, потоки, радио

Ветка `agent/audio`. Ядро — `Source/SaGameCore` (`Audio*.h/.cpp`), хост — `Source/SaUnreal`
(`SaAudio.h/.cpp`). Эталон — gta_sa.exe 1.0 US (SHA-256 `237dcd1b…0e059`), карта — gta-reversed
`afbc26d7` (хэши файлов в `THIRD_PARTY_NOTICES.md`).

## Что читается из установки игрока

Только чтение, ничего не копируется в репозиторий. Конвертер Resource System звук не
обрабатывает (`docs/format.md` и `content/` про аудио ничего не содержат), поэтому порт читает
исходные файлы через `sa::AudioFileSystem` (`StdAudioFileSystem`: `<GameDir>/AUDIO/...`).

- `AUDIO\CONFIG`: `BankLkup.dat` (12 байт на банк), `BankSlot.dat` (int16 + 0x12D4 на слот, смещения
  пересчитываются, как `CalculateBankSlotsInfosOffsets` 0x4DFBA0), `PakFiles.dat` (52 байта),
  `StrmPaks.dat` (16 байт), `TrakLkup.dat` (12 байт), `EventVol.dat` (45401 байт).
- `AUDIO\SFX\*`: заголовок банка 0x12C4 байта (int16 число звуков + 400 записей по 12 байт), затем
  16-битный моно PCM.
- `AUDIO\STREAMS\*`: на трек — `tTrackInfo` (0x1F84 байта, 1000 «битов»), затем Ogg Vorbis. Всё
  зашифровано XOR 16-байтовым ключом `CAEStreamTransformer` (0x4F1750) по абсолютной позиции в файле.
  Декодер — stb_vorbis v1.22 (исполняемый файл использует libvorbisfile; последние биты PCM могут
  отличаться, длины и позиции — по тем же granule).

Проверка «по известным контрольным суммам»: после расшифровки каждая страница Ogg проходит свой
CRC-32 (`CountValidOggPages`), а длина декодированного PCM равна длине по granule. Для эталонной
сборки: треки 66 (ADVERTS), 135 (AMBIENCE), 175 (BEATS), 626 (CUTSCENE), 1360 (NJ) — 239, 28, 863,
277, 41 страниц, все CRC верны. FNV-1a PCM stb_vorbis для регрессии печатает `audio_behavior`.

Особенность эталонной сборки: `StrmPaks.dat` переназначен (лёгкий модпак) — пакеты большинства
станций пустые (0 байт), их записи указывают на `NJ`/`CH`. Целиком годен пакет 13 (`NJ` = CSR 103.9,
треки 1360..1489); у остальных станций декодируется только первый трек. В исполняемом файле такой
трек тоже не откроется (ov_open вернёт ошибку) — порт ведёт себя так же: декодер не создаётся,
`CAEStreamThread` переходит к следующему.

## Что портировано

| Система | Адреса | Файл |
| --- | --- | --- |
| CAEAudioHardware: 48 каналов (без аппаратных 3D-буферов так делает exe), AllocateChannels, PlaySound, RescaleChannelVolumes, Pause/Resume, Service | 0x4D83E0..0x5B9340 | AudioHardware.cpp |
| CAEStaticChannel на программном буфере: раскладка интро+петли, позиция в мс буфера, плавные фейды 28/30 мс | 0x4F0BD0..0x4F10D0 | AudioHardware.cpp |
| CAEStreamingChannel: кольцо 2×0x60000 байт, коды состояния −1..−7, UpdatePlayTime, переключение на следующий декодер, басовый EQ (два ParamEq) | 0x4F1870..0x4F2550 | AudioHardware.cpp |
| CAEStreamThread: PlayTrack/Service, курсор `start % length`, цикл 5+100 мс | 0x4F1230..0x4F1680 | AudioHardware.cpp |
| CAEMP3BankLoader: 50 запросов, банк/один звук, одно чтение CdStream за Service | 0x4DFE30..0x4E08F0 | AudioHardware.cpp |
| CAESound, CAESoundManager (300 виртуальных звуков, приоритет громкости/PlayPhysically) | 0x4EF1A0..0x4F0000 | AudioSoundManager.cpp |
| CAEAudioEnvironment: Доплер, затухание по таблице 0x8AC270, «направленный микрофон», позиция относительно камеры | 0x4D7E40..0x4D8340 | AudioSoundManager.cpp |
| CAEAudioUtility: случайные числа на rand() CRT, вероятность, log10 | 0x4D9C10..0x4D9E50 | AudioSoundManager.cpp |
| CAEFrontendAudioEntity: меню, подборы, перенастройка радио (twin loop), щелчки радио, загрузочная мелодия | 0x4DD4A0 | AudioEntities.cpp |
| CAETwinLoopSoundEntity | 0x4F28A0..0x4F2E90 | AudioEntities.cpp |
| CAEPedAudioEntity: шаги по поверхностям surfaud.dat, приземление | 0x4E13A0, 0x4E18E0 | AudioEntities.cpp |
| CPed::PlayFootSteps (момент шага, громкость/скорость по типу движения) | 0x5E57F0 | AudioEntities.cpp |
| CAEWeaponAudioEntity: выстрелы огнестрела (PlayGunSounds), хвосты | 0x504F80, 0x503CE0 | AudioEntities.cpp |
| CAEVehicleAudioEntity: двигатель машин и мотоциклов — дамми (ID/CRZ) и игрока (AC/CRZ/ID/спин), звук запуска, слоты дамми-банков, радио при посадке | 0x4F5700..0x501E10 | AudioVehicle.cpp |
| CAERadioTrackManager: старт/стоп, очередь (идент/реклама/DJ/интро/трек/аутро), выбор с историей, DJ по погоде/времени/району, переключение станций, пауза, громкость | 0x4E7F80..0x4EB9A0 | AudioRadio.cpp |
| CAudioEngine: Initialise/Service/InitialisePostLoading | 0x5B9C60, 0x507750 | AudioEngine.cpp |
| CMenuManager: звуки навигации, выбора, назад, ошибки, теста громкости | MenuManager_Input | FrontendMenu.cpp |
| CAEPedSpeechAudioEntity для CJ и голосов боли: слоты речи, память фраз, времена повтора, настроение CJ, громкости контекстов, загрузка и запуск | 0x4E3520..0x4E69E0, 0x5B98C0 | AudioSpeech.cpp |
| CAEWeatherAudioEntity: городской шум и ветер, две петли дождя с каплями, гром | 0x5052B0..0x506800, 0x5B9A70 | AudioWeather.cpp |
| CAEAudioUtility::GetPiecewiseLinear | 0x4D9D90 | AudioWeather.cpp |
| CPad::NextStationJustUp / LastStationJustUp (переключение станций) | 0x5405B0, 0x5405E0 | PlayerControl.cpp |

## Где порт следует exe, а не gta-reversed

- `CAEStreamingChannel::FillBuffer` (0x4F1F17): после заполнения сохраняется время воспроизведения
  декодера (vtable +0xC, `GetStreamPlayTimeMs`), а не длина.
- `CAEStreamThread::Service` (0x4F145E): курсор ставится в `startOffset % length`, а не
  `nextTrackId % length`.
- `CAEMP3BankLoader::LoadSoundBank` (0x4E0670): дубликатом считается запрос с тем же банком и
  слотом (звук не сравнивается); диапазоны проверяются через `>`; завершённые запросы обнуляют
  банк/слот/звук (0x4DFF11), поэтому повторная загрузка не блокируется.
- `UpdateVirtualChannels`/`GetSoundBuffer` (0x4E04CA): размер последнего звука — по
  `BankLkup.NumBytes`, остальных — до смещения следующего (без `% 400`).
- `CAEFrontendAudioEntity::AddAudioEvent` сверён по таблице переходов 0x4DECA0: флаги 0x151B/0x111B,
  пары звуков слева/справа, скорость записывается после `Initialise`; перенастройка — twin loop
  звуков 2/1 банка FRONTEND_GAME, 200..650 мс, флаги 0x14B (0x15B в паузе).
- `CPed::PlayFootSteps`: левый шаг на `total/15`, правый на `total/2 + total/15`, присед +0.2 с;
  −18 дБ/0.8 присед, бег −6/1.1, спринт 0/1.2, иначе −12/0.9, «крадущийся» −6 дБ и −0.1.
- `CAERadioTrackManager`: QueueUpTracksForStation, Choose*Index, ChooseDJBanterIndex(FromList),
  StopRadio и CheckForTrackConcatenation портированы из дизассемблера (в upstream не разобраны).
  Условие «солнечного» DJ (часы ≥ 8 и < 6) в exe никогда не выполняется — так и оставлено.
- `CAEPedSpeechAudioEntity::GetVoiceForMood` (0x4E4760): голос = `2·настроение + rand(0..1)`, т. е.
  при выпавшей 1 — второй голос настроения (upstream меняет пару местами).
- `GetSoundAndBankIDs` (0x4E5920): до 20 попыток от случайного начала, первый звук не из памяти
  фраз, иначе самый давний; затем сдвиг памяти на 150 записей. Для игрока (0x4E67A8) сначала
  проверяется время повтора контекста, потом выбирается звук; upstream делает наоборот и тратит
  `rand()` даже на отказ.
- `GetSpeechContextVolumeOffset` (0x4E4AE0): натуга/выдох = `(t + 1)·0.5·(X + 18) − 18`, где
  `t = clamp((жир − мышцы)·0.001, −1, 1)`, `X` — float по 0xB61C14, который код в файле exe не
  пишет (видимо, защищённый код); в порте — его нулевая инициализация, т. е. −18..0 дБ (upstream:
  −18..−36). Так же задержка речи прибавляет int по 0xB61C10 (в порте 0). Не проверено на живом
  процессе.
- `CAEPedSpeechAudioEntity::StaticInitialise` (0x5B98C0) тратит 2×360 `rand()` (Reset и ещё раз
  в цикле); порт так же.
- `CAEWeatherAudioEntity` (0x5052F0, 0x505A00, 0x506800): позиции звуков (±0.906, ±0.423, 0)
  (upstream: z = 0.423); второй городской шум и правый ветер стартуют с 50 %; гром — звуки 4 и 1
  банка EXPLOSIONS, «прямой» гром ограничен 0 дБ; средний участок огибающей грома работает только
  при громкости > 0 (upstream наоборот). Дождь от 0 до 0.2 даёт цель log10(0) = −∞: петли тихнут,
  но не останавливаются (останов только при цели ровно −100). Частота ветра снижается не к цели,
  а к 1.0.
- Таблица `CAEAudioUtility::GetRandomNumberInRange<int>`: `(rand() & 0xFFFF) * 2^-15 * (max-min+1)`
  с отбрасыванием дробной части; `<float>` и `ResolveProbability` — через `1/32767` (0x858C7C).
- Менеджер звуков переписан по инструкциям exe (2026-12-01), оракул
  `tools/prepare_sound_manager_oracle.py` + `tests/sound_manager_comparison.cpp` (11 тыс. случаев,
  сравнение бит в бит). Прежний порт расходился с exe в 1768 случаях; исправлено:
  - `GetDistanceAttenuation` (0x4D7F20): индекс `floor(d · 10)`, а не `floor(d / 0.1)`;
  - `GetDirectionalMikeAttenuation` (0x4D7F60): пороги 0.707 (0x8AC258), а не 1/√2; формула
    `(0.707 − f) / (0.707 + 0.707) · −6`; нормализация умножением на `1/len` (CVector::Normalise);
  - суммы квадратов и скалярные произведения в порядке FADD exe: расстояние до камеры
    (SetPosition, CalculateVolume) — z, y, x; ось «вправо» в `GetPositionRelativeToCamera` — y, z, x;
  - `CalculateVolume` (0x4EFA10): `((микрофон + расстояние) + громкость) − headroom`;
  - `GetRandomNumberInRange<float>` и `ResolveProbability` — во float (x87 PC=24), не в double;
    `AudioLog10` для NaN даёт −5, как exe (FCOMP ставит C0);
  - `UpdatePlayTime` (0x4EF2E0, 0x4F01F0): `_ftol(прогресс · скорость + playTime)` одной суммой x87;
    старт в процентах — `· 0.01` (0x858C58), а не `/ 100`;
  - `Service` (0x4F0000): звук завершается при `frameDelay == 0` и `playTime == −1` (а не по
    `hardwareAware`); сначала `UpdateParameters` у всех звуков, потом `CalculateVolume` у всех;
    NaN громкости не считается «тише»; `frameDelay` уменьшается как знаковый байт;
  - `NewVPSLEntry` (0x4EF7A0): разброс скорости только при `0 < variance < speed` (NaN — нет).
  Отклонения: при отрицательной или NaN дистанции exe читает вне таблицы 0x8AC270 — порт отдаёт
  −100 дБ; деление на длину 0 в `UpdatePlayTime` (в exe — исключение) даёт начало петли. Без оракула
  остаются `Service` целиком (порядок каналов и вызовы железа сверены только по дизассемблеру) и
  `Cancel*`/`AreSounds*` (тривиальные циклы). Событие в `AreSoundsOfThisEvent*`/`Cancel*` exe
  сравнивает как int16 со знаком; в порте int32 (все события < 32768).
- Выстрел огнестрела (`WeaponFire` 0x504F80 → `PlayGunSounds` 0x503CE0) вынесен в
  `AudioPlanGunShot` и сверен оракулом `tools/prepare_gun_audio_oracle.py` +
  `tests/gun_audio_comparison.cpp` (804 выстрела, 5096 звуков, бит в бит). Прежний порт расходился с exe:
  доплер всех звуков 1.0 (было 0); затухание сухого щелчка `0.66` (было 2/3); порядок звуков —
  оба «у ушей», затем оба у стрелка (было лево-лево, право-право); границы 5 и 12 м как
  `5·(1/k)` и `(1/k)·12`; кроссфейд с константой 0x862E14 = 0.29290003 (не ближайший float к 0.2929)
  и 0.7071 (не 1/√2), логарифм в расширенной точности; расстояние до камеры суммируется z, y, x, а
  у хвоста — x, y, z (CVector::Magnitude); громкость хвоста считается от громкости события (не от
  поправленной −3 дБ/кроссфейдом) и ограничена сверху 0 дБ.
- `CAETwinLoopSoundEntity::PlayTwinLoopSound` (0x4F2CB0) не трогает флаг «в работе»: прежний порт
  ставил его. Оракула у twin loop нет (поведение сверено по дизассемблеру).

## Явные отклонения (до отдельной работы)

- DirectSound заменён программным микшером. Панорама — равномощная по азимуту (внутренности
  программного 3D-панорамирования DirectSound не документированы); ресемплинг линейный; фейды
  `CAESmoothFadeThread` линейны по амплитуде (формула upstream с `log2` не сходится к цели).
  EAX в современных Windows нет (`m_n3dEffectsQueryResult = 2`), реверберации нет и в exe.
- Басовый EQ — два пиковых биквада RBJ с параметрами пресетов 0x8CBA70 вместо DirectX ParamEq.
- Трек потока читается и расшифровывается целиком в память (exe читает его по частям через IStream).
- `TrackRadioStation` (0x4EAC30, продолжение станции «как будто она играла») не портирован:
  станция всегда стартует с новых треков со случайной позиции. `CheckForMissionStatsChanges` и
  выбор ток-шоу ждут статистику (`CStats` в порте нет) — используется набор шоу новой игры.
  Пользовательские треки (MP3), реклама для них, утки радио от миссионного звука и ambience-треки
  не портированы.
- В `CAEVehicleAudioEntity` портированы двигатель машин/мотоциклов, звук запуска, гудок и сирена
  (гудок трафика — `docs/notes/traffic-audio.ru.md`); занос, шум дороги, нитро, лодки, самолёты,
  вертолёты, поезда — нет.
  `CCullZones::DoExtraAirResistanceForPlayer` пока считается ложным.
- Оружие: только огнестрел (22..34, детонатор); миниган, огнемёт, баллончик, бензопила — нет.
- Слоты дамми-двигателей, дамми-двигатель трафика и гудки ИИ сверены с exe оракулом:
  `docs/notes/traffic-audio.ru.md`.
- Речь: игрок, голоса боли и (с ветки peds-appear, `docs/notes/ped-appear.ru.md`) обычные пешеходы,
  спецслужбы, банды и GFD. Разговоры (Request*Conversation, CPedToPlayerConversations), спецпеды,
  скриптовая речь, лицевая анимация (CTaskComplexFacial) и проверка «говорящий без головы» не
  портированы. Настроение CJ читает статистику и розыск из
  `AudioCjMoodInputs`; в хосте значения новой игры (CStats::Init: всё 0), настроение CR.
  Места вызова `CPed::Say` — раздел «Реплики в событиях (баг 115)».
- Городской шум: усиление от проезжающих объектов требует `CWorld::ProcessLineOfSight`
  (0x505D36), не подключено: всегда ветка «нет попадания» (громкость к уровню события, скорость 1).
- Интерьеров в хосте нет: `CGame::currArea` = 0. Брызги и след плавания (ProcessEffects
  CTaskSimpleSwim), шум дороги и занос, столкновения, полицейский сканер и
  скриптовый звук не портированы. Оружие: хост на main не стреляет, вызов
  `engine.Weapons().WeaponFire` ждёт ветку оружия.

## Интерфейсы для других веток

- Транспорт (agent5): `sa::AudioVehicleEntity` на машину: `Initialise(engine, modelId)`, каждый
  кадр `Service(AudioVehicleState)` (скорость, передачи cTransmission, педали, флаги), `Terminate()`
  при удалении. Возвращает `bAudioChangingGear`. Посадка/высадка игрока и радио машины — внутри.
- Оружие (agent1): `engine.Weapons().WeaponFire(weaponType, AudioPhysical* shooter)`; стрелок должен
  жить, пока играют звуки, или вызвать `engine.Sounds().ForgetPhysical(shooter)` при удалении.
- Пешеходы: `sa::AudioPedEntity` + `AudioPedSource`; момент шага — `sa::AudioPlayFootSteps`.
  Речь: `sa::AudioPedSpeechEntity::Initialise(engine, AudioSpeechSource*, audio_ped_type::kPlayer,
  -1, false)`, `Say(context)` — это `CPed::Say`. Задачи педа отдают контекст в
  `PedJumpContext::said` (натуга лазания 0x162/0x163, вдох при плавании 0x164, крик при падении
  0x166), события приземления в `PedJumpContext::pedAudioEvent` (58/59); урон в `PedDamage.said`.
- Погода: `engine.Weather().Thunder(inputs)` при `WeatherEvents::thunder`, затем
  `engine.Weather().Service(inputs)` — конец `CWeather::Update`.
- Катсцены (agent3): потоковый канал занят радио; `AudioHardware::PlayTrack/StartTrackPlayback/
  StopTrack/GetTrackPlayTime` — тот же путь, что у `CAECutsceneTrackManager` (менеджер пока не
  портирован).
- Миссии (agent2): `AudioSoundManager::PlaySound` с банками SCRIPT через `AudioHardware::LoadSound`.

## Хост (Unreal)

`USaAudioOutput` (наследник `USynthComponent`, модуль AudioMixer) на потоке рендера звука вызывает
`AudioEngine::Mix` с частотой устройства (48 кГц), стерео float, с клиппингом как у первичного
буфера. `FSaAudio` раз в кадр после `CTimer::Update` передаёт часы, камеру (матрица как у
`TheCamera`: right направлен влево), игрока, громкости SFX/радио из `gta_sa.set` (`MenuSettings`, в
том числе при движении ползунков меню), шаги игрока после обновления анимации и события меню.

После слияния `agent/fixed-step`: `CAudioEngine::Service` (`FSaAudio::Tick`) вызывается в конце
каждого шага 30 Гц (`SimulationStep`), а пока открыто меню паузы — на каждом тике интерфейса
(шагов нет, таймер на паузе; звуки меню и перенастройка радио в паузе работают). Сущности (шаги,
речь, машина, погода) обслуживаются внутри шага, камера — камера шага. Воспроизведение и
микширование идут в реальном времени на потоке звука; запись WAV и лог (`FSaAudio::Pump`) — раз
в кадр Unreal по реальному времени.

Радио: кнопки станции — Insert / 4 / колесо вверх (следующая) и Delete / R / колесо вниз
(предыдущая), раскладка ПК по умолчанию; это DPadUp/DPadDown пада машины, `CPad::NextStationJustUp`
срабатывает на отпускании. `-SaRadioNextAt=s[,s…]` нажимает «следующую станцию» на один шаг в эти
секунды (для прогонов без окна).

Параметры: `-SaGameDir=` (по умолчанию — папка над `-SaContentRoot=`), `-SaNoAudio`,
`-SaRadioVolume=`, `-SaSfxVolume=` (0..64, только в памяти), `-SaAudioLog` (раз в секунду: RMS/пик дБFS, звуки, режим и трек радио, время Service и доля
ядра на микширование, громкость дождя; отдельными строками речь CJ и гром), `-SaRadio=<станция>` (пока машин нет — игрок считается сидящим в
гражданской машине с этой станцией).

## Проверки

Headless: `audio_behavior` (форматы, XOR, CRC Ogg, декодирование), `audio_engine_behavior`
(синтетическая установка: тайминг загрузчика банков, пары звуков меню, жёсткая панорама, петля с
интро, затухание по расстоянию, громкость 0; на данных игрока: банки, InitialisePostLoading, радио
CSR доходит до RADIO_PLAYING и звучит, Infernus игрока доходит до PLAYER_AC_FULL и меняет передачи,
дамми Infernus работает на холостых). `ctest` с `-DSA_AUDIO_GAME_DIR=<папка игры>` — все 45 тестов.

В игре (пакет `build/package-audio`: собранный пакет main с заменённым `SaUnreal.exe` ветки, SHA-256
`e172dd40…fcb3e7`; CJ идёт, `-SaRadio=8`): радио RADIO_PLAYING, трек 1441 (CSR), следующий 1446,
шаги появляются и исчезают, Service ≈ 0.008 мс/кадр, микширование ≈ 0.06–0.13 % ядра. В
`gta_sa.set` игрока SFX 28/64, радио 0/64 — радио молчит, как и в exe; общий уровень −45 дБFS
(шаги, «пробуждение усилителя»). С `-SaRadioVolume=64`: −19 дБFS RMS, пики −6 дБFS.
Сравнение на слух с оригиналом и интерактивная проверка звуков меню с клавиатуры не проводились
(доступ computer-use к окнам ранее отклонён; запуск оригинала не нужен для этих проверок).

## Состояние 2026-11-10 (продолжение)

- Готово: двигатель/гудок/сирена машины main (Greenwood) в игре, запись `-SaAudioWav=` для прогонов
  `-RenderOffscreen -nosound`, треки катсцен и битов (`AudioCutsceneTrackManager`),
  `TrackRadioStation` (0x4EAC30) портирован; позиция декодера считается самим декодером.
- Не проверено до конца: смещение возобновлённой станции (тест проверяет возобновление того же
  трека; стартовое смещение первого трека близко к нулю).

## Состояние 2026-11-10 (после слияния fixed-step)

- Main слит; сервис звука на шаге 30 Гц (см. «Хост»).
- Речь CJ: боль при уроне (0x158/0x159, утопление 0x165), крик при долгом падении (0x166),
  натуга при лазании (0x162/0x163), вдох после ныряния (0x164); приземление и падение
  (AE_PED_LAND_ON_FEET_AFTER_FALL / COLLAPSE). Погода: городской шум, ветер, дождь, гром.
  Переключение станций в машине.
- Тесты: `audio_speech_behavior` (настроение, громкости; на данных игрока: банк PAIN_A Карла,
  загрузка → воспроизведение → освобождение слота, время повтора, 20 разных звуков подряд,
  прерывание крика болью, реплика CJ из SPC_PA голосом CR, тишина дальше 40 м),
  `audio_weather_behavior` (кусочно-линейная функция; петли шума и ветра, дождь от −50 дБ до уровня
  события, остановка в помещении, четыре звука грома), `audio_engine_behavior` дополнен
  переключением CSR → K-JAH → CSR. `ctest` с `SA_AUDIO_GAME_DIR`: 51/51 (оракулы других областей в
  этом дереве не настроены).
- В игре без окна (`build/package-audio`, exe ветки): падение с 60 м — крик 0x166 (PAIN_A,
  звук 66), RMS −38 → −19.6 дБFS; падение с 7 м — боль 0x159 (звук 101), урон 100 → 95; езда на
  Greenwood в дождь (погода 8) с `-SaRadioNextAt=7,14`: Radio Los Santos (6) → Radio X (7) → CSR (8),
  CSR играет (пакеты 6 и 7 в эталонной сборке пустые, трек не открывается, как в exe); дождь
  −47.5 → −13.2 дБ; первый гром только запрашивает банк взрывов (как exe), второй — четыре звука.
  Радио 64/64 + дождь + гром в конце записи клиппируются (349 отсчётов), как первичный буфер.
- Осталось: речь других пешеходов и разговоры, LOS городского шума, брызги плавания, шум дороги и
  занос, столкновения, сканер, авиация/лодки/поезда, статистика для настроения и DJ,
  сверка на слух с оригиналом.

## Реплики в событиях (баг 115)

Сущность речи (`AddSayEvent`, таблица контекстов, `GetSoundAndBankIDs`, банки голосов, времена
повтора) была перенесена раньше; не хватало мест вызова `CPed::Say` (всего их в exe ~200, список —
`sa-exe xrefs_to 0x5EFFE0`). Подключено:

| Место в exe | Кто говорит, контекст | Где |
| --- | --- | --- |
| `CPlayerPed::Compute3rdPersonMouseTarget` 0x60B96D | CJ, PULL_GUN (0xB0) при прицеливании мышью в педа | `SaBootstrapMouseTarget.cpp` |
| `CWeapon::Fire` 0x74281A | CJ, SHOOT (0xB6, задержка 200 мс) при выстреле в цель-педа | `PedWeaponAudio` |
| `CTaskSimpleFight` (AI) | пешеход, FIGHT (0x59) | `SaBootstrapPedCombat.cpp` |
| `CAutomobile::PlayCarHorn` 0x6A37EE/0x6A3812 | водитель трафика, BLOCKED (0x16) | `SaBootstrapTraffic.cpp` |
| `CAutomobile::VehicleDamage` 0x6A8254 | водитель (CJ или трафик), CRASH_CAR/BIKE/GENERIC с вероятностью 0.66 | `CarDamage.cpp`, `VehicleDriverSay` |
| `CBike::VehicleDamage` 0x6B9145 | ездок, CRASH_BIKE (0x42) | `SaVehicleDamage.cpp` |
| `CTaskSimpleCarSlowDragPedOut::ProcessPed` 0x64E0EA (0x6497A0, 0x6497F0) | жертва JACKED_CAR/GENERIC или CJ JACKING_CAR_FEM/MALE/BIKE/GENERIC; одна `rand()` решает, кто первый, второй — если первому отказано | `SlowDragPedOutSpeech`, `SayCarJackLines` |
| `CEventHandler::ComputeDraggedOutCarResponse` 0x4BCF0C/0x4BD3EF | вытащенный, JACKED_ON_STREET (0x78) | `SaBootstrapCarJack.cpp` |

- `CAEVehicleAudioEntity::GetVehicleTypeForAudio` (0x4F4F00): 0 машина, 1 мотоцикл, 2 прочее по
  `typeForName` настроек звука модели (знаковый байт); теперь подаётся в `CarDamageWorld`
  (раньше всегда 0).
- Пассажиры и водители трафика получают `CAEPedSpeechAudioEntity` при появлении в машине
  (`StepTrafficCrew`, голос модели по очереди `IncrementVoice`) и теряют при удалении экипажа;
  вытащенный из машины пед сохраняет голос (`FSaAudio::MovePedSpeech`).
- Оракул: `prepare_ped_speech_oracle.py` дополнен случаями `V` (0x4F4F00, все 256 значений) и `D`
  (кусок 0x64E0EA..0x64E141 с настоящими 0x6497A0, 0x6497F0, 0x4E4150; `CPed::Say` подменён записью
  и отказом по маске), 856 случаев. Мутации: 5 из 5 пойманы (порог `rand`, пол жертвы, тип 38,
  запасной говорящий, контекст жертвы).

Не перенесено (каждое — отдельная работа): приветствия и разговоры CJ с пешеходами
(`CPedToPlayerConversations::Update` 0x43B0F0, `Request*Conversation`), брань банд
(`CTaskComplexGangLeader::DoGangAbuseSpeech` 0x65E860, `CTaskGangHasslePed`), реплики группы CJ
(`CPlayerPed::ProcessControl` 0x60F7E4.., `MakeThisPedJoinOurGroup`), «темно» CJ (0x60F896, нужно
освещение педа), реплики в машине (`CTaskSimpleCarDrive::ProcessPed` 0x644568..), смерть
(`CTaskComplexDie::SayDeathSample`), удар (`CTaskSimpleBeHit` 0x620AC9), полиция, медики, проститутки,
болтовня `CTaskComplexChat`. Реплика CJ PULL_GUN при захвате цели геймпадом
(`ProcessPlayerWeapon` 0x686B56) не подключена: в хосте нет захвата цели. SHOOT срабатывает только
с целью-сущностью у `CWeapon::Fire`; свободный прицел хоста передаёт её пустой, как прицел мышью в
exe (не сверено с кадром оригинала). Столкновение машины с машиной даёт реплику, только когда запись
столкновения знает водителя другой машины; хост пока её не заполняет (`InitDamageWorld`), поэтому
CRASH_CAR от столкновений с трафиком ещё не звучит.

Проверено: заголовочная сборка, `ped_speech_behavior`, `ped_speech_executable_comparison`,
`audio_speech_behavior`, `car_damage_behavior`. Не проверено: сборка Unreal, игра.

## Угон, двери, взрывы (баг 24)

Звуки вытаскивания из машины, дверей машины и взрыва — `docs/notes/audio-jack-explosion.ru.md`.

## Стоимость звука на игровом потоке (баг 275, 2026-11-24)

Вопрос пользователя: рендерится ли звук в своём потоке (его ASI `sa-audio-runtime`, ревизия `482fe43`,
выносит рендер эффектов SA на рабочий поток; прочитан только README, код не заимствован).

- Как устроено в порте: смешивание и рендер каналов уже идут не на игровом потоке — их тянет
  аудиопоток Unreal (`USaAudioOutput : USynthComponent`), то есть то, ради чего сделан ASI, у порта
  есть изначально. На игровом потоке, как в exe, остаются `CAudioEngine::Service` и обновление
  сущностей (машины, педы, оружие, столкновения) раз в кадр 30 FPS и передача микса (`Pump`).
- Замер: `-SaProfileSystems` получил строку `audio` (scope в `FSaAudio::Tick/Pump/Vehicle/TrafficVehicle/
  UpdatePedAudio/PedSpeechState/PlayerWeaponAudio` и `StepCollisionAudio`). Скрипт
  `tools\profile_audio.ps1` (пакет ветки, звук включён, 60 с, прогрев 12 с, 60 Гц):

  | случай | кадр p50 | audio mean / p99 | для сравнения: peds / traffic mean |
  |---|---|---|---|
  | трафик в центре (4–6 машин, 11 педов) | 3.54 мс | 0.006 / 0.048 мс | 0.270 / 0.109 мс |
  | стрельба М4 по прохожим (до 12 машин, гудки, 822 выстрела в логе) | 3.82 мс | 0.009 / 0.082 мс | 0.332 / 0.190 мс |
  | война банд на Гроув (15 педов) | 3.27 мс | 0.003 / 0.028 мс | 0.260 / 0.006 мс |

- Вывод: звук стоит ≤0.01 мс в среднем (<0.3 % кадра), p99 ≤0.08 мс. Перенос подготовки (выбор
  голосов, декодирование, 3D-математика) на рабочий поток с точкой синхронизации не делался: выигрыш
  меньше стоимости синхронизации и риска разойтись с порядком обработки exe.
- Не проверено: самые плотные сцены (взрывы с пожаром, погоня с сиренами); перерасход на аудиопотоке
  Unreal эта строка не показывает (он не на игровом потоке).

## Баг 295: слушатель при кинокамере

Вопрос был: где exe держит слушателя при кинокамере (вид с вертолёта, `MODE_DW_HELI_CHASE` 56).
Ответ по exe: всегда у камеры. `CAEAudioEnvironment::GetPositionRelativeToCamera` (0x4D80B0)
берёт матрицу `TheCamera` и режим `Cams[ActiveCam].m_nMode` (0xB6F1A8):

- режимы 7 (`MODE_SNIPER`), 8 (`MODE_ROCKETLAUNCHER`), 16 (`MODE_1STPERSON`) — слушатель на 2 м
  позади камеры (0x8AC26C);
- все остальные, кинокамеры тоже, — у камеры со сдвигом вперёд на
  `clamp(|камера − игрок| − 0.5, 0, 0.5)` (0x8AC268, 0x8AC264); до игрока слушатель не переносится.

Других мест выбора слушателя нет: `CAESoundManager::Service` (0x4F0000) читает режим камеры только
для замедления (`MODE_CAMERA` 46 без него, 0x4F0706, как и `CAESound::GetSlowMoFrequencyScalingFactor`
0x4EF440). Значит, с вертолётной кинокамерой (27–55 м над машиной, 25–50 м вбок) мировые звуки в exe
тоже ослаблены расстоянием (таблица `GetDistanceAttenuation`: 50 м при rollOff 1 — около −55 дБ),
а фронтальные (городской шум, ветер, дождь, радио) звучат как обычно.

В порте слушатель уже стоял у камеры (`StepCameraPosition`), но хост не передавал режим камеры и
`m_bJust_Switched`: снайпер/РПГ/вид от первого лица (и режим 6 кинокамеры — `MODE_1STPERSON`)
слушали из камеры, а не с 2 м позади; на каждом монтажном переходе кинокамеры доплер считал скачок
камеры скоростью (до ±10 % высоты). Теперь `sa::SetAudioListenerCameraMode` (ядро) ставит флаги по
режиму, хост передаёт `ActiveCameraMode` и `bCameraJustSwitched` (из `PushCameraPose`; у кинокамеры —
склейка `TakeControl(JUMP_CUT)`). Тест: `audio_engine_behavior` (режимы −1..69, сдвиги 0.5/2 м).

Не проверено: на слух в игре и против записи звука оригинала (инструмента записи звука оригинала нет;
нужен — захват WASAPI loopback окна оригинала в `capture_original.ps1`). Если в оригинале при
вертолётной камере окружение слышно, а по коду выше этого быть не может, искать в громкостях
сущностей (дамми-двигатели трафика, речь), а не в слушателе.

## Переписано по exe для публичного репозитория (2026-12-01, ADR 0141)

Аудиоядро было адаптировано из gta-reversed (лицензии нет). `AudioDecoder`, `AudioData`,
`AudioEngine` и `AudioWeather` переписаны по инструкциям exe; `tools/upstream_similarity.py --runs 30`
не находит в них прогонов длиннее 32 токенов против файлов того же класса. Что exe делает иначе,
чем делал порт (унаследовано от upstream):

- `CAEVorbisDecoder::Initialise` (0x5024D0) не проверяет число каналов и при отказе от
  пользовательского трека короче 7 с сбрасывает флаг готовности (upstream оставлял его). `SetCursor`
  (0x502670) умножает на float 0.001 (не делит на 1000) и при времени за концом трека курсор не
  двигает (`ov_time_seek` возвращает OV_EINVAL; upstream-порт прижимал к последнему сэмплу).
  `FillBuffer` exe не дублирует моно: libvorbisfile отдал бы моно-байты, а канал играл бы их как
  стерео. **Отклонение:** порт всегда просит у stb_vorbis стерео (моно раскладывается на оба
  канала, >2 каналов сводятся). Для файлов игры (все стерео) разницы нет.
- `LoadSFXPakLookupFile` (0x4DFC70) при отсутствии или пустом `PakFiles.dat` возвращает false, и
  `CAEMP3BankLoader::Initialise` (0x4E08F0) падает — порт раньше это принимал. Ключ потоков строится
  из затравки, как в 0x4F1750 (`seed[i] ^ i`). `GetTrackInfo` exe принимает номер трека, равный
  размеру таблицы, а оба загрузчика — номер пакета, равный их числу (чтение за таблицей); порт такие
  отвергает.
- `CAudioEngine::InitialisePostLoading` (0x5078F0) ждёт 12 резидентных банков (порт ждал три),
  в порте ожидание ограничено 200 проходами. Вызов `CAudioEngine::Service` в её начале не повторён:
  у порта нет входов кадра в этот момент.
- `CAEWeatherAudioEntity` под новым оракулом `weather_audio` (`tools/prepare_weather_audio_oracle.py`,
  `tests/weather_audio_comparison.cpp`, `SA_WEATHER_AUDIO_EXE`): Service, UpdateParameters и
  AddAudioEvent exe в Unicorn, 400 последовательностей по 40 шагов, 16 000 из 16 000 бит в бит.
  Найдено оракулом: цель дождя — 20·log10 без ограничения `AudioLog10` (−∞ при дожде ≤ 0.2, а не
  −100 + громкость события); ограничения высоты камеры и ветра пропускают NaN; `pow` при PC=24
  даёт float; сложения/умножения с FILD беззнакового (с +2^32) и сумма с результатом pow
  округляются один раз; `GetRandomNumberInRange<float>` (0x4D9C50) и `ResolveProbability`
  (0x4D9C80) округляют каждый шаг до float (порт считал в double — исправлено в
  `AudioSoundManager.cpp`). Связь с остальным звуком — интерфейс `AudioWeatherServices`.
  Не портировано: усиление городского шума от проезжающих машин (нужен `CWorld::ProcessLineOfSight`,
  0x505D36) — всегда ветка «нет попадания».
- Намеренные поломки: `weather_audio` поймал 4 из 6 (шаг дождя, перенос капли 11→2, NaN высоты,
  граница подъёма грома); не поймал перестановку `21·(вкл·сила)` (математически то же: вкл ∈ {0, 1})
  и `clap > 0` вместо `>= 0` (громкость грома ровно 0 в случаях не встречается).
  `audio_behavior` на данных игрока: 2 из 3 (ключ без `^ i`, начало Ogg); сдвиг поля частоты в
  заголовке банка не замечен (проверяется только «частота > 0»).
