# Катсцены: CCutsceneMgr и камера FlyBy (ветка agent/cutscenes)

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`); gta-reversed `afbc26d7…`
— карта имён, адресов и структур. Ядро работает в осях GTA. Контент — сконвертированные
файлы игрока (Resource System, format.md 9.3 и 12), только чтение.

## Что перенесено

| Часть | Функции exe | Файл |
| --- | --- | --- |
| Разбор `.cut` | `LoadCutSceneFile` (встроен в `LoadCutsceneData_preload` 0x5B05A0), `CFileLoader::LoadLine` 0x536FE0 | `CutsceneFiles.cpp` `ParseCutsceneFile` |
| Разбор `.dat` | `CCamera::LoadPathSplines` 0x5B24D0 (в gta-reversed не перенесена) | `CutsceneFiles.cpp` `LoadPathSplines` |
| Камера | `CCam::Process_FlyBy` 0x5B25F0, сплайн точки 0x5B2090, скалярный сплайн 0x5B2330 (все три — только по дизассемблеру), `TakeControlWithSpline` 0x50CAE0, `FinishCutscene` 0x514950, `CrossProduct` 0x59C730, `CVector::Normalise` 0x59C910 | `CutsceneCamera.cpp` |
| Менеджер | `Initialise` 0x4D5A20, `AppendToNextCutscene` 0x4D5DB0, `LoadCutsceneData`/`_overlay`/`_preload`/`_loading`/`_postload` (0x4D5E80, 0x5B13F0, 0x5B05A0, 0x5B11C0, 0x5AFBC0), `SetCutsceneAnim` 0x5B0390, `SetupCutsceneToStart` 0x5B14D0, `StartCutscene` 0x5B1460, `Update_overlay` 0x5B1720, `SkipCutscene` 0x5B1700, `FinishCutscene` 0x5B04D0, `HasCutsceneFinished` 0x5B0570, `GetCutsceneTimeInMilleseconds` 0x5B0550, `DeleteCutsceneData_overlay` 0x5AFD60, `FindCutsceneAudioTrackId` 0x5AFA50 | `CutsceneMgr.cpp`, `CutsceneFiles.cpp` |
| Объект катсцены | `CCutsceneObject` ctor 0x5B19D0, `SetModelIndex` 0x5B1B20 (корень с 3D-извлечением скорости), `ProcessControl` 0x5B1B90 | `CutsceneMgr.cpp` |
| Клипы катсцены | ветка ANPK `CAnimManager::LoadAnimFile` 0x4D47F0 (0x4D4D17: `ftol(r·4096)`, `ftol(t·1024)`, `ftol(time·60 + 0.5)`) | `CutsceneFiles.cpp` `BuildCutsceneHierarchy` |
| Субтитры | `CMessages::AddMessageJump`/`Process`, `CHud::DrawSubtitles` 0x58C250 (по дизассемблеру) | `CutsceneMgr.cpp`, `CutsceneUi.cpp` |
| Рамки и затемнение | `ProcessWideScreenOn` 0x50B890 (30 %), `GetScreenRect` 0x50AB50, `DrawBordersForWideScreen` 0x514860, `CCamera::Fade` / `ProcessFade` 0x50B5D0, `CDraw::CalculateAspectRatio` 0x6FF420 (5:4 при рамках) | `CutsceneUi.cpp`, `CutsceneMgr.cpp`, хост |
| Тексты миссий | `CText::LoadMissionText` (таблица из TABL), `CText::Get` (сначала MAIN) | `GxtText.cpp` |

Порядок кадра как в `CGame::Process`: `CCutsceneMgr::Update` → объекты в `CWorld::Process`
(`UpdateAnim`, затем `ProcessControl`) → `TheCamera.Process` (FlyBy) → `ProcessFade`.
`CutsceneManager::Frame` делает это для катсцены.

## Камера FlyBy по exe

- Массивы `.dat`: [0] FOV, [1] крен (градусы) — по 4 float на ключ (время, значение,
  входной и выходной контрольные); [2] позиция и [3] точка взгляда — по 10 float (время,
  точка, входная и выходная контрольные точки). Элемент 0 — число ключей. Время ключа
  `0.0f` с суффиксом `f` читается `atof` как 0.
- Таймер камеры `+0x90` растёт на `ms_fTimeStepNonClipped·0.02·1000` (нешаговое время),
  первый кадр ставит 0 и `m_nFinishTime = ftol(последнее время позиции·1000)`.
- Время для сплайнов — `float((uint32)ftol(таймер))`.
- Поиск ключа не имеет границы: exe читает за концом массива, если другой сплайн короче
  позиции. Порт останавливается на последнем ключе (в поставляемых файлах все сплайны
  кончаются одновременно, расхождения нет). Сгенерированные проверочные файлы
  тоже кончаются одновременно.
- Отрезок короче 32 мс — склейка: индекс уходит на следующий ключ; доля `u` в точечном
  сплайне делится на длину **прежнего** отрезка (числитель при этом отрицателен, `u`
  обрезается до 0, поэтому это неотличимо).
- Bezier, если выходная контрольная точка прошлого ключа не равна его значению, иначе
  линейная интерпролация; точки + `m_vecCutSceneOffset`.
- Крен: `up = (cos a, 0, sin a)`, `a = r·0.0174533 + π/2`; затем `front` нормируется,
  `up = front × (up × front)`, нормируется. FOV — горизонтальный, как `CDraw::SetFOV`.
- `StartCutscene` копирует смещение камере **до** `SetupCutsceneToStart`, которое
  поднимает смещение объектов на 1 м: камера идёт без этого метра, объекты с ним.

## Расхождения с gta-reversed (следую exe)

- `GetCutsceneTimeInMilleseconds` 0x5B0550: `ftol(timer·1000)`; gta-reversed приводит к
  целому до умножения (целые секунды).
- 0x5B1011: дописанные скриптом объекты копируются из `ms_cAppend*[i]`; gta-reversed
  берёт индекс назначения.
- Нашёл в 0x5B11C0: прикрепление (`attach`) передаёт педа обоими аргументами
  `AttachObjectToBone` — объект «прикрепляется» к кости самого себя (так и в
  gta-reversed). Влияет только на откладывание `ProcessControl`, итог тот же.

## Проверки

- `tests/cutscene_behavior.cpp` (CTest `cutscene_behavior`): `.cut`, `.dat`, камера на
  синтетических сплайнах (линейный, склейка, Bezier, конец, Finish), сообщения, таблица
  миссии GXT, урезание ключей клипа, полный цикл менеджера (смещение +1 м, старт по
  первому ключу корня, движение корня, субтитр и его время, затемнение за секунду до
  конца, пропуск, удаление).
- Сверка с exe: `tools/prepare_cutscene_oracle.py` выполняет в Unicorn исходные
  `LoadPathSplines` и `Process_FlyBy` (x87 PC=24) на `.dat` игрока (intro1a, intro1b,
  intro2a, sweet1a, riot_1a, truth_1) и на трёх сгенерированных файлах с Bezier и
  склейками; шаги времени случайные (0.2…3). 21 059 кадров камеры и все массивы
  `LoadPathSplines` совпадают побитно. CMake: `-DSA_CUTSCENE_EXE=… -DSA_CUTSCENE_DATA=…`
  добавляет тест `cutscene_executable_comparison`. Мутации: условие поиска ключа (`>` →
  `>=`) и порядок умножений скалярного Bezier ловятся; две мутации ветки склейки
  неотличимы (см. выше).
- `cutscene_behavior`: флаг склейки камеры (ровно одна на синтетическом отрезке 10 мс),
  клампы без скина (привязка по имени узла, последовательность с тегом кости не
  привязывается, кадр без ключей держит `FramePos`).
- `cutscene_content` (CTest при `SA_CUTSCENE_DATA`): все 148 катсцен контента игрока —
  `.cut` и `.dat` разбираются, у всех 952 объектов есть модель, у каждой катсцены с
  объектами — `anims/<name>.glb`, камера FlyBy на шаге 30 Гц доходит до конца без
  NaN (271 742 шага, 1306 склеек).
- Итог сборки: ctest 59/59 (с `cutscene_executable_comparison` — 21 059 кадров камеры
  побитно, и `cutscene_content`); игровая цель `SaUnreal Win64 Development` собирается.
- В игре (offscreen, `build/package-cutscene`, 1280×720): `-SaCutscene=all
  -SaCutsceneSkipAt=1500` — 148 катсцен загружены (все модели, клипы), запущены,
  пропущены и удалены без предупреждений; снимки на 1 с у каждой. Просмотрены intro1a,
  sweet1a, ryder1a, prolog3 (машины, наручники, деньги, оружие), strp4b2, sweet7a,
  ryder2a, bhill3c, smoke2b, cesar1a: персонажи, машины, субтитры, рамки и камера
  правильные. Катсцены в интерьерах (intro1a, grove1a, final2a…) идут на фоне неба
  extra colour: интерьеров нет в скуканном уровне (P7). Сравнения кадров с оригиналом
  нет (оригинал не запускался); `M_GtaPedVertex` в пакете не скукан — свет объектов
  рисует запасной `M_GtaPed`.
- Не сверены с exe: разбор `.cut` (по gta-reversed с проверкой 0x5B1011 и 0x5B0550),
  `ProcessFade` (по gta-reversed), `AddMessageJump`/`Process` сообщений (по gta-reversed).

## Не перенесено (хост или позже)

- Сжатые колбэки узлов (`CalcDeltasCompressed` 0x4D0350 переворачивает кватернион ключа
  на месте при отрицательном скалярном произведении и берёт угол без переворота):
  порт разворачивает 16-битные ключи в float и применяет `RemoveQuaternionFlips`.
  Загрузчик Resource System уже кладёт ключи в одну полусферу, отличие — только для
  ключей из `storedValues`. Время ключей: exe хранит разности в 1/60 с, порт —
  разности развёрнутых значений (возможна разница в последнем бите).
- Эффекты частиц (`peffect`), скрытие объектов мира (`remove`),
  плотность педов/машин, `DisableEffectsLoading`/`DisableAllPedSpeech` на время катсцены,
  near clip 0.1, IPL по смещению, безопасность и видимость игрока, мусор, отладочные
  скрипты `AttachObjectToFrame/Parent` — состояние есть в ядре, хост их не применяет.
- В `DrawSubtitles` перенесены широкоэкранная ветка и обычная по умолчанию; позиции
  для `bUseMessageFormatting` и статистики — нет. Переключение имён зоны/машины на
  затухание (0xBAA448, 0xBAA930) — нет.

## Хост и интерфейс для VM скриптов

`FSaCutscene` (`Source/SaUnreal/Public/SaCutscene.h`): `LoadCutscene`, `StartCutscene`,
`HasLoaded`, `HasFinished`, `WasSkipped`, `TimeInMilliseconds`, `Clear`,
`AppendToNextCutscene` — соответствуют опкодам 0x02E4, 0x02E7, 0x06B9, 0x02E9, 0x056A,
0x02E8, 0x02EA, 0x08F0. Игровой режим отдаёт его через `ASaBootstrapGameMode::Cutscene()`;
`LOAD_MISSION_TEXT` — `FSaInterface::LoadMissionText`.

Объекты — процедурные меши с CPU-скиннингом `S = IBM·G` и повершинным светом педа;
`csplay` — скелет `objects/default/csplay.glb` (61 кость с лицевыми) и тело
`RebuildCutscenePlayer` из одежды новой игры.

### Модели без скина (машины, предметы)

171 из 317 моделей `cutscene/models` — клампы без скина (машины, оружие, наручники,
деньги…). Раньше хост их не загружал («unreadable inverse bind matrices»), и катсцены
шли без них. Теперь по exe:

- ядро: `AnimBlendClump::InitNonSkinned` = `RpAnimBlendClumpInitNonSkinned` (кадры под
  кадром клампа в порядке обхода, `FramePos` = перенос матрицы кадра, теги
  `BONE_UNKNOWN`) + `RpAnimBlendClumpInit` (корень извлекает скорость, у катсцены — 3D);
  привязка клипа — `RpAnimBlendClumpFindFrameFromHashKey`, ветка без скина (0x4D6340):
  ключ CKeyGen имени узла; последовательность с тегом кости не привязывается ни к чему
  (`RpAnimBlendClumpFindBone` сравнивает теги `BONE_UNKNOWN`). Хост сообщает
  `CutsceneModelFrames` — кости скина или узлы кадров.
- Обновление кадров без скина (`FrameUpdateCallBackNonSkinned*`) пишет в матрицу кадра
  то же, что скиновые колбэки в ключ RpHAnim: при одном клипе на объект (так играют
  катсцены) поза совпадает; различие — только в сложении нескольких смешанных вращений
  (знак кватерниона), поэтому порт использует общий `AnimBlendClump::Update`. Кадр без
  ключей получает единичное вращение и `FramePos`, как в exe (нулевая сумма
  кватернионов нормируется в единичный).
- хост: кадры — узлы glb с `extras.gtasa.boneId` (так конвертер помечает кадры RW),
  атомики — дочерние узлы с мешем: вершины с весом 1 на свой кадр, обратная bind-матрица
  единичная. Треугольные полосы (`mode 5`, `rpGEOMETRYTRISTRIP`; 1301 из 2344 примитивов
  моделей катсцен) разворачиваются в треугольники по правилу glTF, вырожденные
  отбрасываются; примитивы одной геометрии делят вершины.
- Конвейер машин (`SetupCarPipeAtomicsForClump`: envmap, specular) не перенесён:
  машины катсцен рисуются как педы — текстура × цвет материала × свет.

### Свет объектов катсцены и extra colour

- `CCutsceneObject::SetupLighting` (0x553F40) → `CRenderer::SetupLightingForEntity`:
  множитель `(GetLightingFromCol(true)·0.95 + 0.05)·точечные` с яркостью контакта 0.5 —
  её ставит конструктор (0x5B19D0), а объект катсцены не сталкивается и её не меняет.
  Раньше хост светил объекты светом CJ (его яркость контакта с землёй на улице).
- Без скуканного `M_GtaPedVertex` (пакет `build/package-cutscene` старый) объекты рисует
  `M_GtaPed` по параметрам `PedAmbient/PedDirectional/PedLightAt` коллекции: пока катсцена
  обрабатывается (игрок скрыт), туда пишется свет объектов катсцены; цвет материала —
  `BaseColorFactor`, как у машины.
- `extracol` из `.cut`: `LoadCutsceneData_preload` (0x5B05A0) сохраняет
  `m_ExtraColour`/`m_bExtraColourOn`, разбор файла вызывает `StartExtraColour(n − 1,
  false)` или `StopExtraColour(false)`; `DeleteCutsceneData_overlay` возвращает
  сохранённое (`StartExtraColour(m_PrevExtraColour, false)` — exe сохраняет только час,
  без погоды extra colour; так и в порте). Ядро `TimeCycle` дало для этого
  `ExtraColour()`/`ExtraColourOn()`.

## Фиксированный шаг 30 Гц

Катсцена идёт в шаге симуляции (`docs/notes/fixed-step.ru.md`):

- `SimulationStep`: `TakeStepInput` → `StepCutscene` (первым, как `CCutsceneMgr::Update`
  в `CGame::Process`) → педы, машина → `StepCamera`, только если камера FlyBy не
  активна (`CCamera::Process` в `MODE_FLYBY` идёт внутри `CutsceneManager::Frame`).
  Таймер катсцены, сплайн камеры (`ms_fTimeStepNonClipped` шага = 50/30) и затемнение
  видят ровно 30 FPS оригинала.
- Кнопка пропуска (`IsCutsceneSkipButtonBeingPressed` 0x4D5D10) читает клавиши шага:
  пробел или ЛКМ держатся, Enter нажат в этом шаге и не был в прошлом (`JustDown`).
- Пока катсцена обрабатывается, клавиши и мышь шага обнуляются для игрока: скрипты
  выключают управление игроком вокруг `LOAD_CUTSCENE … CLEAR_CUTSCENE`
  (`SET_PLAYER_CONTROL`), до VM скриптов это делает хост.
- Камера мира (`UpdateWorldParameters`: таймцикл, погода, cull zones) берёт позицию
  камеры FlyBy этого шага.
- Отрисовка (`FSaCutscene::Draw(Alpha)` из `DrawFrame`): локальные позы кадров — slerp/lerp
  между двумя последними шагами, позиции объектов и камера (source, front, up, FOV) —
  lerp. Рендер-списки строятся по нарисованной камере.
- Склейки камеры: шаг, перешедший отрезок сплайна не длиннее 32 мс (поиск ключа прошёл
  такой ключ или вычислитель сплайна сам перескочил его, `index += 10`/`+= 4`), или
  первый шаг сплайна ставит `FlyByCamera::cut` (поле порта, не exe). Такой шаг рисуется
  без смешивания — камера и все объекты встают в позу шага (иначе кадр между шагами
  показывал бы промежуточную точку между двумя планами).
- Субтитры, рамки и затемнение — состояние шага; интерфейс рисует его каждый кадр.

Запуск: `-SaCutscene=intro1a` (с `-SaContentRoot=`; `-SaCutscene=a,b` — по очереди,
`-SaCutscene=all` — все папки `cutscene/`), `-SaMissionText=INTRO1`
(по умолчанию имя без последней буквы), `-SaCutsceneShots=ms,ms` (снимки в
`Saved/Screenshots/<SaCaptureName>_<name>_<ms>.png`), `-SaCutsceneSkipAt=ms`,
`-SaCutsceneExit`. Пропуск: пробел, левая кнопка мыши, Enter.

## Звуковая дорожка

Трек катсцены идёт через `sa::AudioEngine` (`AudioCutsceneTrackManager`, фоновый потоковый
канал радио). Вызовы делает ядро `CutsceneManager` (хуки `CutsceneManager::Audio`, хост
`SaBootstrapCutsceneAudio.cpp`) в тех же местах, что exe, — и для кат-сцен скриптов, и для
`-SaCutscene=`. Подробности, оракул и найденная ошибка ширины времени потока —
`docs/notes/cutscene-audio.ru.md`.

- загрузка (`LoadCutsceneData_preload` 0x5B05A0): кроме «finale»,
  `PreloadCutsceneTrack(FindCutsceneAudioTrackId(name), true)` — движок обслуживает поток,
  пока трек не готов. Поэтому звук запускается до первой катсцены (`StartAudio` перед
  `StartCutscenePlayer`);
- старт (ветка STARTING `Update_overlay`, 0x5B1799): `DisableEffectsLoading`,
  `DisableAllPedSpeech`, `PlayPreloadedCutsceneTrack` в том же шаге, где `SetupCutsceneToStart`;
- пропуск (0x5B195F) только завершает катсцену (`FinishCutscene`); трек останавливает
  `DeleteCutsceneData_overlay` (0x5AFD60): `StopCutsceneTrack(true)` с ожиданием, затем
  `EnableEffectsLoading`, `EnableAllPedSpeech`;
- `CAudioEngine::Service` (0x507840): пока `ms_running`, фейдер потоковых каналов 0 —
  звуки мира с флагом stream молчат; канал трека помечен `IsNotStream` и слышен.

Часы катсцены звук не читают: `ms_cutsceneTimerS += ms_fTimeStepNonClipped·0.02`
(0x5B17B8), а `CTimer::Update` (0x561B10) не вызывает аудио — проверено по дизассемблеру.
Трек и таймер идут параллельно по реальному времени, как в exe; на шаге 30 Гц таймер
катсцены — время шагов, поток — время устройства (при длинных кадрах хоста предел
5 шагов за кадр может их развести; в exe так же разводит клип CTimer 300 мс).

Не перенесено: затухание звука вместе с камерой (`effectsFader`/`musicFader` из
`CCamera::ProcessFade`).

Проверка (offscreen, `-SaAudioWav=`): INTRO1A — трек 703 загружен (статус 2), до 19 с в
записи ровный фон дорожки около −43 дБFS, с 19.5 с (первый субтитр INT1a17 — 19 580 мс)
речь до −33 дБFS, далее всплески у субтитров; пропуск на 25 с и `CLEAR_CUTSCENE` —
статус трека 0, после этого в записи только постоянный звук мира −44.9 дБFS. Сравнения
с записью оригинала нет.

## Общий фейд TheCamera (баг 211, он же 203)

В exe у `TheCamera` один фейд (`CCamera::Fade`, `CCamera::ProcessFade`), и его делят
катсцены (`CCutsceneMgr::Update` в конце ролика запускает фейд в чёрное) и скрипты
(`DO_FADE`). У ядра раньше была своя копия `CameraFade` внутри `CutsceneMgr`. В конце
или при пропуске первого ролика эта копия оставалась на 255. Скриптовый `DO_FADE`
возвращал к картинке другой фейдер (`PlayerDeath().Fader`), и следующий ролик
(intro1a после пролога) шёл в чёрном до конца миссии.

Теперь хост передаёт менеджеру общий фейдер: `CutsceneMgr::SetCameraFade`,
`FSaCutscene::SetCameraFade(&PlayerDeath().Fader)`. С общим фейдером менеджер его не
обрабатывает: `ProcessFade` один раз за шаг вызывает его владелец в `StepGameLogic`.
Без общего фейдера (ядро в тестах) поведение прежнее.

Тестовый драйвер `-SaCutscene` (очередь без скриптов) после ролика сам делает то, что
сделал бы скрипт: `DO_FADE 0` к картинке.

Проверено:
- `tests/cutscene_behavior.cpp`, `TestSharedCameraFade`: два ролика подряд на общем
  фейдере, после `DO_FADE` к картинке он на 0. Намеренный возврат к `fade_.Start` тест
  ловит (1 из 1).
- Запуск вне экрана INTRO: снимки prolog3 (второй ролик подряд) с картинкой,
  `alpha` 0.04–0.24.

Не проверено: сам intro1a. `-SaLaunchMission=3` не запустил INTRO1, пока шла миссия
INTRO.

### Баг 203: intro1a (фото матери) в сюжете, 2026-12-02

Ролик с фото — intro1a: `offset 2496.73 -1691.67 1013.76`, интерьер дома CJ (область 3),
объекты `csframe` (рамка с фото), `csmomchair`, `csbat`, `extracol 12`. `CCutsceneMgr` сам
`CGame::currArea` (0xB72914) не пишет (среди ссылок на него нет функций менеджера): область
ставит скрипт INTRO1 (`SET_AREA_VISIBLE 3` перед `LOAD_CUTSCENE`), порт это делает.

Прежние сценарии intro1a не показывали в сюжете: `intro1-scene` пропускает ролики на 3 с,
`cutscene-interior` играет его без скриптов с `-SaArea=3`. Новый сценарий
`intro1a-story-photo` (visual): пролог и intro1a без пропуска, `-SaLaunchMission=11@180000`,
снимки ролика на 3, 15 (CJ берёт фото) и 40 с. В строке снимка ролика теперь есть
`Cutscene <name> shot screen: fade value N (steady|fading), area A, D drawn entities`;
сценарий требует на intro1a `fade value 0 (steady), area 3` и ненулевое число сущностей.

Запуск вне экрана на пакете main (14:16, до этой строки лога): кадры intro1a на 3, 15 и 40 с
с картинкой — прихожая, CJ с рамкой у окна, фото в рамке видно. Значит, причину 203 убрал
общий фейдер (211); в этой ветке исправлять нечего. Строку `shot screen` тот пакет не пишет
(сценарий на нём не прошёл только по ней); с ней сценарий проверяется после сборки пакета.
