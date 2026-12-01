# Светофоры: огни, короны, знаки пешеходам (баг 279)

Источник — `gta_sa.exe` 1.0 US, прочитан по инструкциям; gta-reversed (`TrafficLights.cpp`,
`BrightLights.cpp`, `ShinyTexts.cpp`) — только карта имён.

## Что делает exe

`CEntity::PreRender` (0x535FA0) после `ProcessLightsForEntity` вызывает
`CTrafficLights::DisplayActualLight` (0x49DAB0) для моделей светофоров (`ModelIndices`
0x8CD4F4..0x8CD514: `trafficlight1`, `MTraffic4`, `MTraffic1`, `vgsstriptlights1`, `MTraffic2`,
`CJ_TRAFFIC_LIGHT3/4/5`, `GAY_TRAFFIC_LIGHT`). У 2dfx-огней этих моделей тип мигания 7, и
`ProcessLightsForEntity` их не рисует: всё делает DisplayActualLight.

- Опрокинутый (`up.z < 0.96`, 0x85A5CC) или повреждённый светофор ничего не показывает.
- Фаза: курс оси forward (`GetATanOfXY · 57.295776`, 0x49D520); в (60, 150) и (240, 330)
  градусов — `LightForCars1_Visual` (0x49D350), иначе `LightForCars2_Visual` (0x49D3A0).
  Visual: при бунтах — жёлтый/выкл. каждые 1024 мс (`((t >> 9) & 2) | 1`), иначе
  `LightForCars1/2` (с читом зелёных — зелёный).
- Цвет лампы по 2dfx: красный > 200 и зелёный > 100 — жёлтая, красный > 200 — красная, иначе
  зелёная. Горит лампа своей фазы на стороне, обратной камере: `(model y > 0) != (камера смотрит
  вдоль forward)`, где скаляр `(cy·fy + cz·fz) + cx·fx > 0`.
- На каждую горящую лампу: корона (0x6FC580, id = сущность + индекс 2dfx, цвет таблиц
  0x8A6214/0x8A6218/0xA9AD94 (B — .bss, нули) × `SpriteBrightness · 0.07`, размер
  `SpriteSize · 0.175`, дальность 50, coronastar, отражение 1, притяжение 1.5, fade 15) и
  `CBrightLights::RegisterOne` (позиция, up и right сущности, цвет база + фаза: база 1 «большие»,
  13 «маленькие» у моделей 3, 4, 5, GAY, MIAMI).
- Центр ламп = сумма огней / число **всех** 2dfx. При фазе < выкл.:
  `TrafficLightsBrightness > 0.5` — `CPointLights::AddLight` (радиус 14, каналы max(c, 50) ·
  0x8A621C, fog 1); `> 0.05` — `StoreStaticShadow` (тип 2, `shad_exp`, 8×8, интенсивность 0x80,
  цвет `c · LightsOnGround · TrafficLightsBrightness · 0.0125`, z 12, дальность 40, id — адрес
  сущности).
- Знак пешеходам у `trafficlight1`, `CJ_TRAFFIC_LIGHT4/5`, `GAY_TRAFFIC_LIGHT` (углы в модели —
  константы 0x49E018..0x49E1D9): `LightForPeds` (встроенный, без бунтов и чита) красный —
  левая половина `handman` (u 0..0.5) красным; зелёный, или жёлтый при `t & 0x100`, — правая
  половина белым. `CShinyTexts::RegisterOne` (0x724B60): дальше 60 м не регистрируется, после
  30 м цвет гаснет линейно.
- `CBrightLights::Render` (0x7241C0): на каждую лампу `rand()` (`(rand & 0xFF) · 0.2` —
  мерцание: зелёная `{rnd, 255, rnd}`, жёлтая `{255, 128, rnd}`, красная `{255, rnd, rnd}`),
  альфа 255 до 45 м и линейно до 0 к 60 м (дистанция / LODDistMultiplier); большая — шестиугольник
  (таблицы 0x8D5DA4, 0x8D5D8C, индексы 0x8D5DBC) с половинной альфой, маленькая — восьмиугольник
  радиуса 0.1. SRCALPHA/INVSRCALPHA, без текстуры, с записью глубины.
- `CShinyTexts::Render` (0x724890): квад (0 1 2, 2 1 3) с `handman`, ONE/ONE, без записи
  глубины, цвет непрозрачный.

## Порт

- Ядро: `Source/SaGameCore/Public/TrafficLights.h` (`sa::trafficlights`): `LightForCars1Visual`,
  `LightForCars2Visual`, `FindOrientationForTrafficLightType`,
  `FindTrafficLightTypeFromOrientation`, `ModelFromName`, `BrightLights`, `ShinyTexts`,
  `DisplayActualLight`. Фазы `LightForCars1/2` и `LightForPeds` уже были (CarAI, PedWander).
- Хост: `SaBootstrapTrafficLights.cpp` (`FSaTrafficLights`), вызывается из PreRender-цикла
  хоста корон (`SaBootstrapCoronas.cpp`) после `ProcessLightsForEntity`; короны идут в тот же
  `CCoronas`, пятно — в те же светящиеся пятна ламп (`LampShadows`), точечный свет —
  `AddPointLight`. Списки `CBrightLights`/`CShinyTexts` строятся в конце шага (rand — раз в шаг,
  мерцание не зависит от FPS) и рисуются в каждом кадре до следующего шага: лампы —
  `M_GtaFx_Alpha` с белой текстурой, знаки — `M_GtaFx_Additive` с `handman`.
- Опции: `-SaNoTrafficLights` (выключить), `-SaTrafficLightsLog` (строка в секунду).

## Не перенесено / отличия

- `CShadows::StoreShadowForPole` (тени столбов светофоров и фонарей в PreRender) — не перенесено.
- `m_bRenderDamaged` у объектов карты порта нет — считается false.
- Конвертер пишет в glb только 2dfx-огни; центр делится на их число. У моделей светофоров
  других 2dfx нет (проверены `trafficlight1`, `MTraffic1`, `MTraffic4`, `CJ_TRAFFIC_LIGHT3`), иначе
  центр сместился бы.
- Цвет 2dfx берётся обратным sRGB из линейного цвета glTF; классификация (> 200, > 100) от
  округления не зависит у проверенных моделей.
- Лампы рисуются с отбраковкой «нет» и материалом Fx (с туманом RW), как короны и лучи фар.

## Проверено

- Оракул `tools/prepare_traffic_lights_oracle.py` (Unicorn, x87 PC=24): `ph` — пять функций
  фазы; `or` — FindOrientation/FindTrafficLightType; `dal` — DisplayActualLight с настоящими
  `CBrightLights::RegisterOne/Render` и `CShinyTexts::RegisterOne/Render` (вершины и индексы
  Im3D, кроме u/v ламп, которые Render не пишет). Тест `tests/traffic_lights_comparison.cpp`,
  CMake `SA_TRAFFIC_LIGHTS_EXE`.
- Оракул: 9000 записей (1500 ph, 1500 or, 6000 dal) совпали бит в бит; 5 из 5 намеренных
  поломок порта (яркость короны, деление центра, порог альфы 45 м, мигание знака, затухание
  знака) оракул поймал. Он же нашёл старую ошибку `LightForPeds` (граница 15383 вместо 0x3C18 =
  15384 из exe) — исправлено в `PedWander.cpp`.
- Unreal-таргет собран (`build_branch.ps1`), сценарии `traffic-lights-day-279` и
  `traffic-lights-night-279` (перекрёсток у Гантона, 2343,-1660) прошли: 4 светофора, 3 горящие
  лампы, 2 знака. На кадрах днём — красные лампы и знак, ночью — короны и красные пятна на дороге.
- Не проверено: сравнение с кадром оригинала (одна и та же фаза не выставлялась), мерцание и
  жёлтая фаза на глаз, модели других городов.
