# Записи машин (CVehicleRecording)

Ветка `agent/vehicle-recording` (от main `9ab089c`). Ядро — `Source/SaGameCore`
(`VehicleRecording.h/.cpp`, `VehicleRecordingScript.h/.cpp`), хост — `SaBootstrapVehicle.cpp`.
Эталон — gta_sa.exe 1.0 US (SHA-256 `237dcd1b…0e059`), gta-reversed `afbc26d7` — только карта
имён и адресов.

## Данные

Конвертер Resource System кладёт содержимое `carrec.img` в `content/recordings/carrecNNN.rrr`
в родном формате (в эталонной установке 426 файлов, есть 706 и 707 для INTRO). Файл — массив
`CVehicleStateEachFrame` по 0x20 байт: время (мс), скорость int16×3 (/16383.5), оси right и top
int8×3 (/127), руль, газ, тормоз int8 (exe читает их **со знаком**, `movsx`), ручник, позиция.
Порядок файлов в `carrec.img` конвертер не сохраняет; хост регистрирует их по номеру. Порядок
важен только для индексов моделей (25755 + индекс) и для «неизвестного номера» (см. ниже).

## Что портировано

| Функция | Адрес | Как проверено |
| --- | --- | --- |
| RegisterRecordingFile («carrec%d», «CARREC%d», иначе 850) | 0x459F80 (защищён) | эмуляция |
| Load: обрезка на первом позднем кадре с временем 0, затем SmoothRecording | 0x45A8F0 (защищён) | эмуляция, побайтно |
| SmoothRecording | 0x45A0F0 | дизассемблер + эмуляция |
| FindIndexWithFileNameNumber, HasRecordingFileBeenLoaded, Request/RemoveRecordingFile | 0x459FF0, 0x45A060, 0x45A020, 0x45A0A0 | эмуляция |
| StartPlaybackRecordedCar (обычный, AI, с повтором) | 0x45A980 (защищён) | эмуляция |
| StopPlaybackWithIndex / StopPlaybackRecordedCar | 0x459440, 0x45A280 | дизассемблер + эмуляция |
| Pause/Unpause, SetPlaybackSpeed, IsPlaybackGoingOnForCar, IsPlaybackPausedForCar | 0x459740, 0x459850, 0x459660, 0x4594C0, 0x4595A0 | эмуляция |
| ChangeCarPlaybackToUseAI, SetRecordingToPointClosestToCoors | 0x45A360, 0x45A1E0 | дизассемблер + эмуляция |
| RestoreInfoForMatrix/Car, InterpolateInfoForCar | 0x459960, 0x459A30, 0x459B30 | дизассемблер + эмуляция |
| SaveOrRetrieveDataForThisFrame | 0x45A610 | дизассемблер + эмуляция |
| Команды скрипта 0x05EB/0x0705/0x085E (аргументы AI/повтор), 0x05EC..0x05EE, 0x060E, 0x06FD, 0x07C0, 0x07C1, 0x0873 | обработчики 0x490FD7, 0x498E9E, 0x471496 и др. | места вызовов в exe |

Оракул `tools/prepare_vehicle_recording_oracle.py` выполняет исходные инструкции exe в Unicorn
(x87 PC=24): регистрирует и загружает шесть записей игрока (706, 707, 1, 2, 3, 13), затем
12 сценариев (обычные, с повтором, с AI, пауза/снятие паузы, смена скорости, переход на AI
посреди записи, шаги кадра 0..200 мс) — 5900 кадров. Тест `vehicle_recording_comparison`
сравнивает загруженные кадры побайтно и после каждого кадра — состояние слота (индекс, время,
скорость, флаги) и машины (матрица, скорости, педали, флаги, id записи) побитно. Все совпадают;
искажение одного бита в фикстуре тест ловит. CMake: `-DSA_VEHICLE_RECORDING_EXE=<gta_sa.exe>
-DSA_VEHICLE_RECORDING_CONTENT=<content>`.

Отдельный быстрый оракул `vehicle_recording_query_executable_comparison` проверяет уже
реализованный запрос `IsPlaybackGoingOnForCar` (0x4594C0) по задаче
[#36](https://github.com/sonochiwa/gta-sa-unreal/issues/36). Для сборки достаточно
`-DSA_VEHICLE_RECORDING_QUERY_EXE=<gta_sa.exe>`. Пять случаев используют синтетические слоты,
а тест ядра создаёт их через API записи. Проверены пустые слоты, активная запись, чужая машина
с совпадающим идентификатором, пауза в последнем слоте и остановка. Оракул поймал две
намеренные ошибки: поиск только в первом слоте и ответ по идентификатору без проверки машины.
Полный оракул кадров со сконвертированными записями в этом прогоне не запускался.

## Где exe расходится с upstream (порт следует exe)

- Шаг времени: `(time − PPPPrevious)·speed·0.25` (среднее за четыре кадра); на паузе время стоит,
  а машина каждый кадр ставится в интерполированное положение (upstream паузу в
  SaveOrRetrieve не учитывает).
- Поиск кадра назад идёт до начала буфера, а не до прежнего индекса.
- RestoreInfoForCar: байты руля/газа/тормоза знаковые; пауза обнуляет газ, тормоз, скорость и
  **снимает** ручник, руль не трогает (upstream: ручник включает, руль обнуляет); у мотоцикла
  (тип 9) сбрасываются биты 3–4 байта +0x614.
- InterpolateInfoForCar: построчно `frame·t + matrix·(1−t)` для трёх осей и позиции, без
  ортонормировки; скорость — так же.
- SmoothRecording: с кадра 2 (upstream — с 4), на месте: каждое среднее читает уже сглаженный
  предыдущий кадр; половина округляется до float (PC=24), затем `_ftol`.
- SetRecordingToPointClosestToCoors хранит смещение в байтах (upstream — номер кадра);
  расстояние `(dz²+dy²)+dx²`, выигрывает строго меньшее, начальный минимум 999999.9.
- StopPlaybackWithIndex: последняя ссылка освобождает данные записи и вызывает
  `CStreaming::RemoveModel` — запись, доигравшая до конца, выгружается
  (HAS_CAR_RECORDING_BEEN_LOADED после этого ложно).
- HasRecordingFileBeenLoaded для номера, которого нет, отвечает про файл 0 (поиск возвращает 0).
- IsPlaybackPausedForCar всегда ложно.
- StartPlaybackRecordedCar без AI: `bDisableCollisionForce` включается, `bCollidable`
  снимается и при остановке не возвращается; с AI — `m_nCarMission = 34`, позиция по ближайшему
  кадру.

## Явные отклонения

- ChangeCarPlaybackToUseAI для машины без записи в exe пишет в слот 16 (за массивами); порт
  ничего не делает.
- 16 воспроизведений одновременно: в exe поиск свободного слота не ограничен; порт не запускает
  семнадцатое.
- Обработчик 0x085F (AI + повтор) прямого вызова StartPlaybackRecordedCar в exe не найден;
  `StartPlaybackUsingAILooped` сопоставлен по имени команды, не проверен.
- Режим AI (MISSION_FOLLOW_RECORDED_PATH) только выставляет миссию и точку: ИИ машин
  (CCarCtrl/CCarAI) в порте нет, такая машина стоит.
- Хост: `ProcessControl`/столкновения машины с записью между восстановлениями не портированы —
  машина стоит в восстановленном кадре (вызывается только `PreRender`: колёса); в exe она ещё
  проезжает шаг физики. `ProcessControlCollisionCheck`, `RemoveAndAdd`, подгонка поезда к рельсам
  и `MarkSurroundingEntitiesForCollisionWithTrain` для восстановленных машин хосту возвращаются
  списком, но пока не вызываются. Стриминг: запрошенный файл читается на следующем шаге.

## Интерфейс для скриптов (agent/scm-vm)

В main ВМ скриптов ещё нет. В `agent/scm-vm` `ScriptVehicles::StartPlayback/StopPlayback/
IsPlaybackGoingOn/SetPlaybackSpeed` и `ScriptGame::Request/HasBeenLoaded/RemoveCarRecording` —
заглушки. После слияния их реализации — однострочные вызовы `sa::VehicleRecordingScript`
(хендл машины → `VehicleRecordingCar*` даёт мир скриптов): `StartPlayback` (0x05EB),
`StartPlaybackUsingAI` (0x0705), `StartPlaybackLooped` (0x085E), `StartPlaybackUsingAILooped`
(0x085F), `StopPlayback`, `PausePlayback`, `UnpausePlayback`, `IsPlaybackGoingOn`,
`SetPlaybackSpeed`, `RequestCarRecording`, `HasCarRecordingBeenLoaded`, `RemoveCarRecording`,
`CleanUpVehicle` (конец миссии). Каждой машине скрипта нужен свой `VehicleRecordingCar`
(указатель на её `VehiclePhysicsState`); `ASaBootstrapGameMode::CarRecordings` — общий
`sa::VehicleRecording`, `StepCarRecordings` обслуживает его на шаге.

## Хост

`LoadCarRecordings` регистрирует `content/recordings/carrec*.rrr`; `StepCarRecordings` в
`UpdateVehicle` перед шагом физики (порядок `CWorld::Process`, 0x5689DE): читает запрошенные
файлы, затем `SaveOrRetrieveDataForThisFrame(time, PPPPrevious)` на шаге 30 Гц.
`-SaCarRecording=<номер>[,looped][,ai]` проигрывает запись на машине сессии.

## Проверки

- `ctest`: 54/54 (с оракулом записей; оракулы других областей в этом дереве не настроены).
- Целевая игра `SaUnreal Win64 Development` собирается.
- Без окна (`build/package-audio`, exe ветки, `-SaVehicle=greenwoo -SaDrive -SaCarRecording=706
  -SaVehicleLog`): 706 загружена (115 кадров, 24 551 мс), проиграна и остановлена в
  (2300.96, −1380.95, 23.57) — позиция последних кадров записи; модель 26149 выгружена; по логу
  811 шагов, 718 с движением, 248.5 м, наибольший шаг 0.43 м (без скачков). Снимок
  `CarRec706.png`: машина на дороге у Glen Park.


## Lifecycle и перемотка (#36)

Адаптировано из `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Control/record.cpp` (GPL-3.0). Подтверждено инструкциями того же 1.0 US EXE.

| Функция | Адрес | Поведение |
| --- | --- | --- |
| ShutDown | 0x459400 → 0x156E770 | Удаляет все 475 загруженных записей и их модели; слоты не сбрасываются |
| RemoveAllRecordingsThatArentUsed | 0x45A160 → 0x15688F0 | То же, только при нулевом refCount |
| InitAtStartOfGame | 0x45A1B0 | Очистка указателей и существующий Init |
| SkipForwardInRecording | 0x459D10 | Переход по расстоянию XY, обновление времени; с AI — восстановление и collision callback |
| SkipToEndAndStopPlaybackRecordedCar | 0x45A4A0 | Последний кадр, collision callback, освобождение слота и последней ссылки |
| RenderLineSegment | 0x459F00 | Пары индексов, Transform → Draw → End при успехе; обнуление числа точек |
| Render | 0x459F70 | Пустая функция (RET) |

`IsPlaybackGoingOnForCar` (0x4594C0) уже реализован; повторной реализации нет.
`Init` (0x459390) не менялся: EXE также обнуляет указатели данных записей.
Перемотка игнорирует Z; назад нельзя перейти со второго кадра на первый; нулевая дистанция
выбирает ветку назад. Сохранено преобразование uint32 времени с PC24. Collision callback
при остановке видит ещё активный слот и recordingId, но уже снятый disable-collision-force;
его изменения флагов сохраняются. При двух ссылках остановка одной не выгружает запись.
После Shutdown нельзя продолжать проигрывание выгруженного буфера без инициализации.

Расширен существующий `--query-only`, без нового стенда: 48 сценариев с искусственными
кадрами, 648 снимков состояния и 16 пакетов линий, плюс прежние 5 запросов — 669 сравнений
без расхождений. Проверены все 16 слотов, машина, loaded/refCount всех 475 записей, удаление
моделей, состояние на collision callback. Сценарии включают AI и обычный режим, повтор,
общие ссылки, положительную/отрицательную/нулевую дистанцию, одинаковые XY, большое Z,
старший бит времени, запись 474 и повторную очистку. Линии: −1, 0, 1, 2, 3, 17, 256, 257
точек с успехом/отказом Transform. `tools/vehicle_recording_lifecycle_mutations.json`:
пойманы 5 из 5 ошибок — достижение кадра 0 назад, добавление Z, удаление используемых
записей, неснятый physical flag и рисование после неудачного Transform. Запуск — существующий
`tools/mutation_check.py` с target `vehicle_recording_comparison` и `--query-fixture`.
В телах Shutdown/RemoveUnused обход push ss/pop ss не потребовался.

Границы хоста и недопустимых входов — ADR 0212. Renderer получает число вершин и индексы;
вершины принадлежат хосту. RenderWare/GPU и настоящие столкновения не эмулируются.
Существующий класс используется `SaBootstrapVehicle.cpp`, `SaBootstrapCarMission.cpp`,
`SaScriptWorld.cpp`. Новые методы этого дополнения пока не вызываются скриптовыми
обработчиками или Unreal-хостом: это завершение portable core, не новая видимая возможность
игры. Unreal, игровые сценарии и полный content-dependent oracle записей не запускались.

Финальный прогон 2026-12-04: Release headless и проверка DLL-интерфейса собраны;
общий CTest — 343 passed, 0 failed, 8 skipped из 351 (25,50 с). Пропущены сравнения
без данных: timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx.
`public_audit.py --tree`: 0 находок.
