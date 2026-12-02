# Стриминг и плавность кадра: GTA V Enhanced и GTA SA Definitive Edition как образец

Исследование, 2026-11-18, ветка `agent/streaming-reference`. Код не менялся. Пользователь просит
стриминг «как в GTA V»: ровное время кадра, большая дальность с множеством моделей, высокий FPS.
Ниже: что видно на диске у двух игр, что известно публично, что из этого подходит порту и в каком
порядке это делать.

Обозначения: **[диск]** — проверено чтением файлов установки (только чтение, ничего не запускалось
и не расшифровывалось); **[публ.]** — публичный источник (список в конце); **[вывод]** — моё
заключение, не проверенное ни измерением, ни кодом этих игр.

## 1. GTA V Enhanced (RAGE)

### Что на диске [диск]

- `C:\Program Files (x86)\Steam\steamapps\common\Grand Theft Auto V Enhanced`, 97 ГБ: базовые
  `x64a…x64w.rpf` — 34,2 ГБ; `update\update.rpf` + `update2.rpf` — 3,8 ГБ; 92 DLC-пака в
  `update\x64\dlcpacks` — 55,6 ГБ. Архивы RPF зашифрованы — не открывались.
- `GTA5_Enhanced.exe` (55,8 МБ) импортирует `DSTORAGE.dll` (`DStorageGetFactory`), рядом
  `dstorage.dll` и `dstoragecore.dll`; строка `fiDeviceDirectStorage Realtime` — отдельное
  устройство чтения на DirectStorage для потокового чтения во время игры [вывод: не только для
  экрана загрузки]. `oo2core_5_win64.dll` — Oodle.
- Строки настроек графики (ключи `settings.xml`): `GFX_LODScale`, `GFX_MaxLODScale` (в меню
  «Extended Distance Scaling»), `GFX_HDStreamingInFlight` («High Detail Streaming While Flying»),
  `GFX_HDTextureSwapsPerFrame`, `GFX_CityDensity`, `GFX_PedLODBias`, `GFX_VehicleLODBias`.
  `settings.xml` у пользователя нет (в `Documents\Rockstar Games` только DE, Launcher, Social
  Club) — реальных значений нет.
- Ключи `visualsettings.dat`: `lod.fadedist.hd`, `lod.fadedist.orphanhd`, `lod.fadedist.lod`,
  `lod.fadedist.slod1` … `slod4`, `lod_mult_slod1` … `slod4`, `reflection_slod_range_*`,
  `water_reflection_lod_range_slod1..4_*`. То есть у каждого уровня иерархии своя длина
  перехода (затухания) и свой множитель дальности, и отражения/вода рисуют упрощённые уровни.

### Как устроено (публично) [публ.]

- **Иерархия LOD в данных.** Сущности в `.ymap` образуют дерево: корень — самая грубая версия,
  ниже — всё подробнее. Уровни: `HD`, `LOD`, `SLOD1`…`SLOD4` (сверхдальние), `ORPHANHD` (HD без
  родителя). У сущности `lodDist` — её дальность; у родителя `childLodDist` — до какой дальности
  вместо него рисуются дети (`childLodDist` LOD-а = `lodDist` HD). Связь — `parentIndex` +
  `numChildren` и родительский ymap (FiveM, CodeWalker). Рендер идёт сверху вниз: ближе
  `childLodDist` — спускаемся к детям, дальше — рисуем родителя.
- **Переход — дизеринг (alpha stippling), не скачок.** Модель при смене LOD рисуется с узором
  «каждый второй пиксель», затем проход сглаживания (Courrèges, ч. 1). Длины переходов — те
  самые `lod.fadedist.*`.
- **Сверхдальний мир дёшев.** Далёкий район (Vinewood Hills, Little Seoul) — один draw call,
  ~2500 треугольников (Courrèges, ч. 2). Дальние огни — инстансированные квады 32×32; далёкая
  машина — две фары, затем модель подменяется.
- **Объём кадра (DX11, 2015).** Весь кадр — 4155 draw calls; G-buffer ~1900, каскадные тени
  ~1000, планарное отражение ~650, кубмапа окружения 6×~30 (Courrèges, ч. 1). Выбор LOD и
  отсечение — в compute-шейдере.
- **Полёт.** В полёте модели рисуются на уровень грубее, чтобы стриминг успевал; опция «High
  Detail Streaming While Flying» это отключает ценой ~4 FPS в бенчмарке (Courrèges, ч. 2; NVIDIA).
- **Extended Distance Scaling** (`MaxLODScale`) — самая дорогая опция игры: больше деталей в
  дальности и за ней; **Distance Scaling** (`LODScale`) — общая дальность; при малом значении
  сильное появление моделей (NVIDIA).
- **Стриминговые границы.** У ymap два бокса: `entitiesExtents` (что внутри) и `streamingExtents`
  (когда ymap грузить — заранее, с запасом на `lodDist`). Слишком большие `streamingExtents` у
  модов переполняют пул и выгружают куски карты (форумы модов) [публ., слабый источник].

**Вывод для порта [вывод].** Плавность GTA V — не из «рисовать всё». Она из того, что (1) каждый
уровень иерархии **заранее** загружен в своей дальности стриминга, которая больше дальности
рисования; (2) переход между уровнями растянут во времени дизерингом, а не скачком; (3) дальше
нескольких сотен метров мир — это немного больших слитых мешей (SLOD), а не тысячи мелких
моделей; (4) число draw calls (~2000 в G-buffer на DX11) — того же порядка, что у нас сейчас
(~1700 всего на p95, см. `streaming.ru.md`, «Баг 151»). Значит, наш разрыв — не в числе draw
calls как таковом, а в появлении/мелькании, в коротком горизонте и в пиках первой отрисовки.

## 2. GTA SA Definitive Edition (Unreal Engine 4)

### Что на диске [диск]

- `<Steam library>\steamapps\common\GTA San Andreas - The Definitive Edition`, 19 ГБ:
  `Gameface\Content\Paks\pakchunk0-WindowsNoEditor.pak` (19,7 ГБ) и `pakchunk1` (16 МБ).
  Pak версии 11 (UE 4.26), **индекс не зашифрован** (флаг 0), сжатие Zlib и Oodle; 297 383
  записей. Индекс прочитан парсером формата, файлы конфигурации (Zlib) извлечены во временную
  папку и удалены. Ассеты не распаковывались.
- `Gameface\Content\rageunreal\gtasa\metadata.dat` (2,2 МБ) — вне pak (`DirectoriesToAlwaysStageAsNonUFS`).
- `DefaultEngine.ini`: `[Oodle] bUseOodleForPaks=true, OodleCompressor=Kraken,
  CompressionLevel=6, CompressionBlockSizeKB=512`; `r.TextureStreaming=True`;
  `r.AllowOcclusionQueries=True`; `r.EarlyZPass=3`; `r.Mobile.AllowDitheredLODTransition=True`;
  `r.StencilForLODDither=False`; `GameDefaultMap=/Game/SanAndreas/Maps/SAWorld/SAWorld`;
  `HierarchicalLODSettings` с `BaseFlattenMaterial`.
- `Config\Windows\WindowsEngine.ini`: `s.AsyncLoadingThreadEnabled=True` (отдельный поток
  асинхронной загрузки; по умолчанию в UE4 выключен).
- `DefaultDeviceProfiles.ini`: Switch — `r.Streaming.PoolSize=800`, `r.HZBOcclusion=0`;
  группа `TEXTUREGROUP_HierarchicalLOD` 256–2048.
- `OriginalData/GTASA/stream.ini` — тот же, что у оригинала (`memory 13500`): данные SA лежат в
  pak как есть (`.ide` 59, `.ipl` 59, `.dat` 274, `.ifp` 149).
- Пользовательский `CustomSettings.ini` (комментарии разработчиков GSG) подсказывает cvar'ы:
  `gta.worldcomp.distmult=3.0`, `r.Streaming.MipBias=2`, `gta.StarveFast=1`.
- Строки `SanAndreas.exe`: класс `UGTAWorldComposition` и cvar'ы `gta.worldcomp.distmult`,
  `.fadespeed`, `.MaxHLODDist` («Max distance to draw hlod proxies»), `.lodmode` («0=default
  mode, 1=hide far hlod»), `.height_proxy_mult`, `.highwayribbons`, `.old_hlod_behavior` («Enable
  old hlod map streaming behavior»), `.disable`, `.toggle`, `.viz`; компоненты
  `SectionHLODComponent`, `QuadrantHLODComponent`, `SectionProxyComponent`, `DistantHLODProxy`,
  строка «HLOD dither pause time in seconds»; построители `GenerateDistantSectionHLODs`,
  `GenerateQuadrantHLODs`, `GenerateAllWorldComp`.
- Карта в pak: `SAWorld.umap` + 349 подуровней `Maps/SAWorld/...` (138 из них — интерьеры
  `INT/`), имена по IPL оригинала (`LAe2_…`, `SFs_…`, `countrye_…`, `vegasW_…`).
  `Maps/SAWorld/Proxies`: 12 секций (`SM_Section_LA`, `_LAHills`, `_SFse`, `_SFrest`, `_Vegas`,
  `_CountryN/N2/S/W/E1/E2`) и 18 квадрантов по группам IPL (`SM_Quad_LAe`, `_SFn`, `_VegasE`…),
  у каждого варианты `_HLOD`/`_SL`/`_HR`, свои атласы `T_Section_*_Diffuse/Normal/MRS/Emissive`;
  плюс один `MI_SAWorld_DistantImpostors` с текстурами `T_SAWorld_Distant_*` на весь мир.
- `Environment/`: 10 641 `SM_` мешей и 9 359 материалов-инстансов; 1132 ассета с «lod» в пути —
  LOD-модели SA сохранены.

### Как устроено [вывод из диска]

- Мир — UE4 World Composition, переопределённая (`UGTAWorldComposition`): подуровни по IPL
  грузятся и выгружаются по расстоянию с множителем `gta.worldcomp.distmult` (меню
  «DistanceScale»), с асинхронным потоком загрузки и Oodle Kraken в pak.
- Дальний мир — три слоя собственных HLOD: квадранты (по группе IPL), секции (12 на карту) и
  импостор всего мира; варианты `_HR`/`_SL` [вывод: высокое/сверхнизкое разрешение] выбираются по
  дистанции и `lodmode`. Переход — дизеринг с паузой («HLOD dither pause»), скорость —
  `fadespeed`. `height_proxy_mult` — дальность прокси растёт с высотой камеры (полёт).
- `highwayribbons` [вывод] — отдельные дальние ленты шоссе, чтобы дороги не пропадали вдали.
- То есть DE не полагается на `CStreaming` SA для зданий и не держит дальний мир из тысяч
  LOD-моделей: дальше IPL-уровней рисуется несколько десятков больших слитых мешей.
  Это прямой аналог SLOD GTA V, построенный из тех же данных, что у нас.

## 3. Что у нас сейчас (кратко, из `streaming.ru.md`, `frame-time.ru.md`)

- Порт `CStreaming`/`CRenderer` (ScanWorld по секторам 50 м на 300 м, LOD-связи IPL,
  big buildings), «щедрый» режим (баг 151): кольцо предзагрузки 400 м, упреждение 4 с, LOD во
  все стороны, бюджет 768 МБ (весь мир в IMG ≈ 0,87 ГБ — почти всё резидентно), дальность ×1,5.
- Хост: одна `UInstancedStaticMeshComponent` на загруженную модель, custom data 0 — альфа
  проявления, D3D11 (`DefaultGraphicsRHI_DX11`), `r.Nanite.ProjectEnabled=False`.
- Переходы, как в exe (`WorldRenderer.cpp`): альфа +16 **за кадр 30 FPS игрового времени**
  (`RendererInputs::alphaFrames`, с коммита 65e40ee). Шаг симуляции — 60 Гц (`SimHz = 60`,
  `sim-rate.ru.md`), но счётчик кадров `StepFrameCounter()` при `StepRate::scaled` считает кадры
  30 FPS, как exe; поэтому полный переход ≈0,53 с при любом FPS и любой частоте шага;
  LOD-родитель остаётся в списке, пока HD-ребёнок с альфой < 255 (`ProcessLodRenderLists`
  0x553770) — то есть кросс-фейд LOD → HD у exe есть; на краю дальности — затухание на 20 м
  (`FadingAlpha` 0x732500, у моделей дальше 150 м — на `drawDistance/15 + 10`).
- **Но альфа — у модели, а не у сущности** (`CBaseModelInfo::m_nAlpha`): 0 ставится только при
  загрузке модели. Сущность, чья модель уже загружена и проявилась, появляется сразу с альфой
  255: смена LOD → HD при подъезде и возврат HD → LOD при отъезде у загруженных моделей — скачок
  в один кадр. С щедрым режимом (бюджет 768 МБ, почти всё резидентно) почти **все** смены LOD
  такие. GTA V и DE ведут переход для каждой сущности [вывод: вероятный источник «мелькания»,
  которое осталось после бага 151; не измерено].
- Замеры (1920×1080, RTX 5070): Grove → Santa Maria, щедрый: кадр p50/p95/p99 4,0/7,6/8,7 мс,
  рендер-поток p95 7,7 мс, draw calls p95 ~1700. HD не дальше ~320 м (ScanWorld 300 м +
  `SetupEntityVisibility`). Остаточные пики — первые отрисовки новых мешей на рендер-потоке и
  `BuildMeshes` машин на игровом потоке.

Чтение и IO у нас не узкое место: мир меньше 1 ГБ и почти весь в памяти, UE async load
быстрый. DirectStorage, Oodle, пулы стриминга GTA V решают задачу 90 ГБ данных — нам не нужны.

## 4. Что из этого подходит порту

| Приём | GTA V | DE | У нас | Подходит? |
|---|---|---|---|---|
| Иерархия LOD в данных | HD/LOD/SLOD1–4 | IPL LOD + HLOD | IPL LOD-связи (HD ↔ LOD) | Есть 2 уровня; не хватает дальних (SLOD) |
| Грузить раньше, чем рисовать | `streamingExtents` > `lodDist` | distmult по уровням | кольцо 400 м + упреждение | Есть (баг 151) |
| Переход LOD↔HD во времени | дизеринг на сущность, `lod.fadedist.*` | дизеринг, `fadespeed`, пауза | альфа модели, +16 за кадр 30 FPS; у загруженной модели — скачок | Да: альфа перехода на сущность (отклонение) |
| Слитые дальние меши | SLOD, район = 1 draw call | 30 прокси + импостор | нет | Да: главный рычаг для дальности |
| Дальность от высоты | грубее в полёте | `height_proxy_mult` | ×1,5 везде | Да, вместе со слитыми мешами |
| Асинхронная загрузка | отдельные потоки, DirectStorage | `s.AsyncLoadingThreadEnabled` | FStreamableManager | Проверить настройку потока, IoStore |
| Лимит работы за кадр | `HDTextureSwapsPerFrame` | `LevelStreaming*TimeLimit` | нет бюджета на создание инстансов | Да |
| Отсечение | compute | occlusion queries | GPU по экземплярам ISM; COcclusion SA перенесён (ADR 0157) | HZB по экземпляру — после замера |
| World Partition HLOD | — | — (UE4) | — | Нет напрямую: см. ниже |
| Nanite | — | — | выкл., D3D11 | Только после D3D12, как опыт |

**World Partition HLOD напрямую не подходит [вывод].** Его строитель работает с акторами уровня
редактора; наш мир — инстансы, которые хост создаёт во время игры из контента пользователя, и
готовый уровень с ассетами мира в Git не хранится. Принцип тот же, что у DE: строить прокси
своим скриптом редактора (`tools/ue_*.py`) из LOD-моделей и IPL пользователя в его локальный
`Content/` (производный контент, в Git не попадает) — как DE сделал `GenerateQuadrantHLODs`.

**Nanite [публ. + вывод].** Требует D3D12 + SM6; поддерживает Opaque и Masked, ISM/HISM, WPO с
ограничениями; не поддерживает translucent. У SA много альфа-смешанных текстур (заборы, листва,
стёкла) — они остались бы обычными мешами. Выгода — draw calls перестают зависеть от числа
моделей. Цена — переход на D3D12, проверка всех материалов, MSAA/forward недоступны. Только как
отдельный замер, не как первый шаг.

**PSO precaching [публ.].** `r.PSOPrecaching`, `r.PSOPrecache.ProxyCreationWhenPSOReady` (не
рисовать примитив, пока его PSO не собран, — вместо рывка). Зависит от
`GRHISupportsPSOPrecaching`; на D3D11 PSO как объекта нет, рывки первой отрисовки там — создание
шейдеров/состояний драйвером. Проверить в исходниках UE 5.8, ставит ли D3D11 RHI этот флаг.

## 5. Рекомендации по приоритету

Каждая — отдельная задача; отклонения от exe — за опцией, с записью в заметке. Оценки эффекта —
[вывод], их надо мерить `tools/run_streaming_routes.ps1` и зондом.

1. **Переход LOD ↔ HD для каждой сущности** (низкая–средняя цена, вероятно главный эффект на
   «мелькание»). Сначала метрика: считать смены LOD → HD и HD → LOD без перехода (альфа модели
   255) на любом расстоянии. Затем отклонение за опцией: у сущности своя альфа перехода (0 → 255
   за ≈0,53 с игрового времени, тем же шагом +16 за кадр 30 FPS), LOD-родитель держится, пока
   ребёнок не дошёл до 255 (механизм `ProcessLodRenderLists` уже есть — дать ему альфу сущности
   вместо альфы модели); обратный переход — так же. Это то, что делают дизеринг GTA V и
   `fadespeed` DE. Шаг перехода (+16 за 1/30 с) уже не зависит от FPS — исправлять там нечего
   (в первой версии этой заметки ошибочно сказано обратное).
2. **Гистерезис на краю дальности** (низкая цена, после измерения). Край у exe уже затухает
   (20 м, `FadingAlpha`), но решение «рисовать/нет» и смена LOD на `lodDist` без запаса:
   покачивание камеры и FOV машины (FOV меняет `LodDistanceMultiplier`) могут дёргать смену
   туда-обратно. Делать, только если метрика п. 1 покажет повторные смены одной сущности за
   секунду. Отклонение, опция.
3. **Бюджет создания инстансов за кадр** (низкая цена, эффект на p99). Добавление/удаление
   инстансов ISM и первая отрисовка новых мешей — источник пиков рендер-потока. Ограничить число
   новых моделей/инстансов, отдаваемых Unreal за кадр (или по времени, ~1 мс), ближние и в кадре
   — первыми; кольцо предзагрузки — в остаток. Аналог `HDTextureSwapsPerFrame` (GTA V) и
   `LevelStreamingActorsUpdateTimeLimit` (UE). Не меняет поведение ядра, только хост.
4. **Прогрев материалов на экране загрузки** (средняя цена, эффект на редкие пики 10–100 мс).
   Каждую пару «материал × vertex factory ISM» отрисовать один раз вне экрана до начала игры
   (или собрать PSO-кэш). Для D3D11 — единственный способ; если флаг precaching на D3D11 есть —
   включить `r.PSOPrecache.ProxyCreationWhenPSOReady`.
5. **Слитые дальние прокси из LOD-моделей SA — наш SLOD** (высокая цена, главный эффект на
   дальность). Скрипт редактора строит из LOD-моделей (IPL LOD-связи, big buildings) пользователя
   слитые меши по ячейкам (≈500 м – 1 км, или по группам IPL, как квадранты DE) с атласом
   текстур, 1–2 уровня (`SLOD1` ~ячейка, `SLOD2` ~район) и, по образцу DE, импостор всего мира.
   Рисуются дальше дальности LOD и дальней плоскости exe, переход — дизеринг. Даёт «горизонт GTA
   V» десятками draw calls вместо сотен. Отклонение (в exe за ~дальней плоскостью ничего нет),
   опция и отдельная заметка. Производный контент — только в локальном `Content/`.
6. **Дальность от высоты и скорости** (низкая цена после п. 5). В полёте/на высоте —
   дальше прокси и грубее HD (GTA V «грубее в полёте», DE `height_proxy_mult`), чтобы горизонт был
   большим, а число HD — ограниченным.
7. **Тени и отражения от упрощённых уровней** (средняя цена). В GTA V тени ~1000 draw calls, а
   отражения рисуют SLOD (`reflection_slod_range_*`). У нас — измерить, сколько draw calls уходит
   в тени при щедрой дальности; дальние LOD/прокси без динамической тени или только в дальнем
   каскаде.
8. **Асинхронная загрузка: проверить конфигурацию** (низкая цена). Включён ли отдельный поток
   загрузки и IoStore в пакете (DE явно включает `s.AsyncLoadingThreadEnabled`), приоритеты
   `FStreamableManager`: запросы рендера выше кольца (в ядре ранги уже есть — передать их в
   приоритет UE). Ожидаемый эффект мал (чтения уже ≤ 3 мс), но дешево.
9. **Сборка машин вне игрового потока** (средняя цена; уже в списке «Дальше» `streaming.ru.md`).
   Пики `BuildMeshes` до 14 мс — не стриминг мира, но тот же симптом «рывок».
10. **D3D12 + Nanite — замер, не переход** (высокая цена). Отдельная ветка: D3D12 с
    тем же контентом, затем Nanite на непрозрачных/masked мешах мира; сравнить кадр и draw calls
    на маршрутах. Решение — по числам.
11. **Окклюзия** (средняя цена). COcclusion SA перенесён (2026-12-02, `docs/notes/occlusion.ru.md`,
    ADR 0157): сущности за окклюдерами exe выпадают из списков. UE отсекает компонент целиком, а у нас
    компонент = модель на весь мир; экземпляры ISM при этом отсекаются по пирамиде на GPU по одному,
    HZB по экземпляру — опция `-SaInstanceOcclusion=1` до замера.

**Слабый ПК.** Цель проекта (`roadmap.ru.md`) — ровный кадр на Ryzen 1200 + GTX 1050. Все наши
замеры — на RTX 5070; рендер-поток p95 7,7 мс при ~1700 draw calls на D3D11 на четырёхъядерном
Ryzen 1200 будет в разы дольше [вывод]. Поэтому сокращение draw calls (п. 5, 7, 11) для цели
проекта важнее, чем выглядит по нашим замерам, хотя GTA V рисовала больше.

## 6. Что не проверено и чего не хватает

- Никакие значения GTA V (`lodDist` реальных ymap, `lod.fadedist.*`, `settings.xml`) не
  прочитаны: RPF зашифрованы, `settings.xml` у пользователя нет. Числа GTA V — только из
  публичных разборов 2015 г. (DX11, не Enhanced).
- Значения `gta.worldcomp.*` DE по умолчанию не известны (они в коде, не в ini); значение `_SL`
  и `_HR` — догадка по имени. Ассеты DE не распаковывались, размеры прокси не измерены.
- Ни одна рекомендация не измерена. Эффект оценён по рассуждению; начать с п. 1–3 и замерить
  маршрутами (`tools/run_streaming_routes.ps1`), до и после.
- Обходной путь вместо инструмента: индекс pak DE прочитан одноразовым скриптом во временной
  папке. Если DE понадобится как эталон ещё раз (размеры прокси, список подуровней), стоит
  завести `tools/ue4_pak_index.py` (только индекс и незашифрованные ini, без распаковки ассетов).

## Источники

- FiveM, Assets manual, part 6 — LODs: https://docs.fivem.net/docs/assets-manual/beginner-series/part-6/
- A. Courrèges, GTA V Graphics Study (ч. 1): https://www.adriancourreges.com/blog/2015/11/02/gta-v-graphics-study/
- A. Courrèges, GTA V Graphics Study, ч. 2 (LOD): https://www.adriancourreges.com/blog/2015/11/02/gta-v-graphics-study-part-2/
- NVIDIA, Grand Theft Auto V PC Graphics & Performance Guide: https://www.nvidia.com/en-us/geforce/news/grand-theft-auto-v-pc-graphics-and-performance-guide/
- CodeWalker, `YmapFile.cs` (построение иерархии по `parentIndex`/`lodLevel`): https://github.com/dexyfex/CodeWalker/blob/master/CodeWalker.Core/GameFiles/FileTypes/YmapFile.cs
- GTA V Enhanced и DirectStorage (объявление): https://www.thefpsreview.com/?p=138285
- Форум модов о переполнении от `streamingExtents` (слабый источник): https://www.nexusmods.com/gta5/mods/714
- Epic, World Partition HLOD: https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition---hierarchical-level-of-detail-in-unreal-engine
- Epic, PSO Precaching: https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine
- Epic, Nanite: https://dev.epicgames.com/documentation/en-us/unreal-engine/nanite-virtualized-geometry-in-unreal-engine
- Epic, Texture streaming configuration: https://dev.epicgames.com/documentation/unreal-engine/texture-streaming-configuration-in-unreal-engine
