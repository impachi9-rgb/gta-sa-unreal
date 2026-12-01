# Водители и пассажиры трафика

Ветка `codex/traffic-drivers`, основа `main` на `141f2d9`. Проверено 2026-11-13.
Эталон: gta_sa.exe 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
gta-reversed `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` использован как карта
имён и структур; решения сверены с дизассемблером и инструкциями exe в Unicorn.

## Что перенесено

| Адрес | Участок |
| --- | --- |
| `0x430050`, вызов `0x431ED1` | GenerateOneRandomCar: обычная машина вызывает создание экипажа с rating, minimum=0, male=false, criminal=false, limit=99 |
| `0x4217C0` | SetUpDriverAndPassengersForVehicle: водитель, вероятность пассажиров, исключения, удаление повторов и выбор вооружения банды |
| `0x6D1A50`, `0x6D1AA0` | SetUpDriver / SetUpPassenger, в том числе запрет переднего пассажира такси и Stretch |
| `0x613260` | ChooseCivilianOccupationForVehicle: зона, полный 16-битный IDE mask, пол, references, повторы |
| `0x613A00` | AddPedInCar: специальные модели/типы, банды, fallback MALE01, criminal, целевая дверь |
| `0x611900`, `0x6117F0` | FindSpecificDriverModelForCar / LoadSpecificDriverModelsForCar |
| `0x407D50` | GetDefaultCabDriverModel: постоянный selector и streaming state |
| `0x64F190` | ComputeTargetDoorToEnterAsPassenger для обычных машин/автобусов |
| `0x4C89B0` | GetMaximumNumberOfPassengersFromNumberOfDoors |
| `0x5DF910` | SetPedPositionInCar: матрица стандартного автомобиля, seat_front/seat_rear, задние места группы van=13 |
| `0x64F720`, `0x5DED10` | AddInCarAnim и StopNonPartialAnims: blend=1000, остановка непарциальных клипов |

`TrafficOccupants` хранит selector таксиста; экипаж и PRNG передаются явно.
Выбор использует уже перенесённые PopCycle, TheZones и PopulationGroups. IDE loader
теперь сохраняет весь carsCanDriveMask. Модели получают ссылки после каждого
создания; удаление отклонённого пассажира и освобождение экипажа снимают ссылки.
Живой экипаж учитывается в лимите населения и счётчиках типов при выборе новых педов.

Хост создаёт отдельный 32-костный clump и skin для каждого педа. Блок `ped`
загружается и без игрока: общая загрузка нужна населению, а не только SpawnPed.
Клипы: водитель CAR_sit=60 / CAR_lsit=61; пассажир CAR_sitp=64 / CAR_sitplo=65.
Сиденья берутся из GLB модели, без универсального смещения для всех машин.
На отрисовке локальная матрица места умножается на интерполированный кузов,
поэтому поворот/крен/тангаж следуют за машиной. Удаление ASaVehicle немедленно
уничтожает принадлежащих ей актёров, освобождение записи трафика удаляет clump
и ссылки. Недоступная cooked-модель/анимация сообщает ошибку; скрытой подмены
позы или модели на стороне Unreal нет.

## Расхождения с gta-reversed

- `0x613260`: exe делает пять проходов references=0..4; последний принимает
  любое число ссылок. Upstream использует k<4, делая ветку k==4 недостижимой.
  Exe проверяет mustBeMale, включая theme-cheat; upstream параметр не использует.
- `0x613A00`: FindSpecificDriver вызывается также для пассажира; результат
  отбрасывается, но RNG (например Freeway) расходуется. Upstream вызывает его
  только для водителя. Exe сохраняет явно выбранный ped type медика/пожарного/
  банды, когда отрицательная модель заменяется на 7; upstream заново берёт тип
  из метаданных модели. Аргументы полицейского конструктора тоже сохранены
  отдельно от конечной модели: enforcer=2, city=0, army=5, FBI=4, bike=1.
- `0x64F720`: для водителя лодки SitInBoat=1 означает CAR_sit=60, а 0 означает
  DRIVE_BOAT=81; в upstream условие инвертировано. Эта ветка проверена в ядре,
  но трафик лодок здесь не подключён.

## Граница переноса и непроверенное

Это перенос выбора и начальной посадки, **не полный конструктор CPed и не
полный GenerateOneRandomCar**. В Unicorn AddPed (`0x612710`) заменён фабрикой,
которая создаёт только записи модели/типа и references; SetPedInCarDirect
(`0x650280`) заменён прикреплением к месту. В частности, побочные вызовы rand()
полного конструктора CPed не воспроизведены: совпадение следующего PRNG проверено
при этой явно определённой границе фабрики, а не во всём оригинальном игровом кадре.
Полицейский constructor model lookup в фабрике оракула — адаптер, не исполнение
полного CCopPed. GiveDelayedWeapon записывает выбор armed; настоящий инвентарь,
оружие в руках, acquaintance, radio, IK руля/педалей, боппинг и задачи CarDrive,
состояние PEDSTATE_DRIVING и посадка/выход через двери не реализованы этим патчем.
Хост оставляет педа в начальной сидячей позе на всё время жизни машины.

Специальная полицейская генерация (`0x41C070`, ratings 13/24) не портирована:
экипажи специальных машин проверены как запрос ядра, но в текущем хосте подключён
обычный автомобильный трафик. Не подключены экипажи велосипедов/мотоциклов, лодок,
комбайна и их динамические seat transforms. В ядре проверены выбор ride/boat
animation и вместимость этих классов, что не означает их проверку в игре.
GetMaximumPassengers и PedPositionInCar требуют корректных метаданных модели;
защитное ограничение вместимости 0..8 и selector 0..5 — граница безопасного API
для некорректного входа, а не новое поведение оригинала на допустимых данных.

Стриминг и CPed pool заменены существующими сервисами хоста. Специальные модели
запрашиваются при загрузке автомобиля; метаданные различают requested и resident,
как нужно для кэша таксиста. Рисование может начаться позже выбора, когда готов
cooked mesh. Fallback 7 в выборе взят из exe; если и его ресурса нет, ошибка
логируется, место остаётся невидимым до готовности ресурса. Выгрузка специальных
моделей по RemoveSpecificDriverModelsForCar не реализована (хост сохраняет кеш).

## Проверка

- `cmake --build build/headless --config Release --parallel 3`: успешно.
- `ctest --test-dir build/headless -C Release --output-on-failure --parallel 3`:
  **108/108**, включая `traffic_occupants_behavior` и
  `traffic_drivers_executable_comparison`. Все прежние опции SA_* сохранены
  из headless-конфигурации main; старые оракулы тоже прогнаны.
- Новый оракул исполняет оригинальные crew/selection/seat/animation/capacity
  функции, в том числе Hoodlum-переходы. 1200 civilian selections, 1000 экипажей
  (включая автобусы), 300 полных матриц посадки с креном/тангажом и van,
  48 комбинаций анимации, 200 вместимостей, 300 special driver requests.
  Проверены модели, типы, аргументы фабрики, места/двери, armed, selector и следующий
  rand(). Компоненты матриц совпадают побитово. Сцены синтетические; fixture,
  identity с хешами exe/upstream/fixture и версия Unicorn остаются в build/.
- Мутации: 15/15 обнаружены. Искажались reference pass, male filter, class mask,
  duplicate pass/cleanup, special driver, taxi cache, Freeway requests, вероятность
  пассажира/оружия, запрет места такси, mirror/van offset, вместимость и anim id.
  Базовый вариант прошёл. Сборки мутантов — только из копий исходников в build/.
- Build.bat **SaUnreal Win64 Development**, UE 5.8: успешно; BelowNormal,
  MaxParallelActions=3. Редактор не собирался.
- Два запуска WorldStream по 30 игровых секунд, DX11 1280×720,
  `-RenderOffscreen -SaBootstrapCapture -SaCaptureBurst=3`, exit=0.
  Снимки открыты и проверены: водители Taxi/Securicar, водитель и передний
  пассажир в обычной машине. Ошибок подсистемы экипажей в этих запусках нет.
  Это визуальная/функциональная проверка, не замер производительности.
- Дополнительный 30-секундный smoke с `-SaPed=cj`: exit=0, базовый блок ped
  содержит 294 клипа, одновременно создаются водители. Проверена инициализация
  общего менеджера анимаций с игроком; прохождение миссий этим запуском не проверялось.
- Дополнительный запрос Unicorn подтвердил door=11 для водителя с tandemSeats:
  оригинальный SetUpDriver передаёт seatNumber=0 в расчёт пассажирской двери.
  В ядре это закреплено отдельным поведенческим ожиданием.

Локальные артефакты (не коммитятся):
`build/traffic-drivers-analysis/{build-all,ctest-all,ue-final}.log`,
`build/traffic-drivers-analysis/traffic-{drivers,passengers}-final.log`,
`build/package-traffic/Windows/SaUnreal/Saved/Screenshots/traffic-drivers-final.png`,
`build/package-traffic/Windows/SaUnreal/Saved/Screenshots/traffic-passengers-final.png`.
Сборка использует новую SaUnreal.exe и ранее cooked Content/Engine основной
копии через локальные junction, без recook или записи в них/эталонную установку.

Воспроизведение оракула: добавить при cmake configure
`-DSA_TRAFFIC_DRIVERS_EXE=<gta_sa.exe>`; необязательный
`-DSA_GTA_REVERSED_ROOT=<checkout>` включает проверку ревизии и хешей карты имён.
Оракул можно получить отдельно через `tools/prepare_traffic_drivers_oracle.py`.
Для снимка: staged SaUnreal.exe `/Game/Maps/WorldStream -RenderOffscreen
-SaNoScripts -SaNoAudio -nosound -SaContentRoot=<content> -SaClock=12:00
-SaCamera=1430,-1610,18 -SaLookAt=1450,-1610,13 -SaBootstrapSmokeSeconds=30
-SaBootstrapCapture -SaCaptureBurst=3 -SaCaptureName=traffic-drivers-final
-SaTrafficCrewCamera -d3d11 -ResX=1280 -ResY=720 -windowed -unattended`.
`-SaTrafficPassengerCamera` выбирает машину с уже созданным передним пассажиром;
оба диагностических флага меняют только камеру, не состав/вероятность экипажа.
