# Снимки (snapshots): пикап-фотокамера Сан-Фиерро

Баги 179 и 196: розовый круг со значком камеры, крутящийся в воздухе (у Pier 69 и в других местах
СФ). Это пикап `PICKUP_SNAPSHOT` (тип 20) модели `camerapickup` (`MI_PICKUP_CAMERA`, 0x8CD5D8),
который создаёт команда 0958 CREATE_SNAPSHOT_PICKUP (случай 0x4778AA). В порту он рисовался всегда;
в exe его объект виден **только через объектив фотоаппарата**.

Источник — дизассемблер `gta_sa.exe` 1.0 US; gta-reversed — карта имён. Ядро:
`Source/SaGameCore/Public/Pickups.h`, `Private/Pickups.cpp` (`DoPickUpEffects`, `PictureTaken`).

## Что делает exe

`CPickups::DoPickUpEffects` (0x455720), из `CEntity::PreRender` (0x536541) объекта пикапа, каждый
кадр:

- модель камеры: если режим активной камеры `TheCamera.Cams[ActiveCam].Mode` (0xB6F1A8) равен
  0x2E (`MODE_CAMERA`) — бит 0x2000000 в `objectFlags` (+0x140) снимается и объект рисуется;
  иначе бит ставится (объект не рисуется), а при `CClock::ms_nGameClockHours < 5` (0xB70153, 0..4
  часа) или `CPostEffects::IsVisionFXActive` регистрируется корона:
  `RegisterCorona(id, 0, r, g, g, 255, позиция объекта, размер, 100, текстура 1, 0, …, 1.5, 0, 15, 0, 0)`,
  `r = 100 − (int)((rand & 0xFFFF) · 2⁻¹⁵ · −50)` (100..149), `g = b = (int)(r · 0.7f)`,
  размер `(sin((time & 0x1FFF) · 0.00076660159) + 1.7) · 3.7`. Id короны — адрес ячейки стека,
  один и тот же для всех вызовов: все снимки делят одну корону, её держит последний обработанный;
- остальные модели: бит = `PickUpShouldBeInvisible`.

`CPickup::Update` камеру не подбирает никогда. Собирает `CWeapon::TakePhotograph` (0x73C1F0):
вспышка `camflash`, затем, только в `MODE_CAMERA`, `CPickups::PictureTaken` (0x456A70),
`ms_bTakePhoto`, `IncrementStat(0xA6)` и отметки сфотографированных педов/объектов.

`PictureTaken`: по всем 620 пикапам типа 20 — расстояние от камеры (x87 с точностью 24 бита,
порядок `dz² + dy² + dx²`) меньше `90 / FindCamFOV · 20` (строго) и `IsSphereVisible(позиция, 0.2)`
основного вида или зеркала (при `m_bMirrorActive`); берётся ближайший (строго меньше, начальное
999999.9). Затем: `ClearBlipForEntity(BLIP_PICKUP)`, удаление объекта, **деньги игрока 0 += 100**,
тип = 0, флаг `Disabled`, звук фронтенда 13, `IncrementStat(0xE7)`; если 0xE7 == 0xE8 (всего,
считает 0958) — `CGarages::TriggerMessage("SN_ALL", −1, 5000, −1)` и +100 000 игроку в фокусе,
иначе `TriggerMessage("SN_ONE", (int)взято, 5000, (int)всего)`.

Расхождение с gta-reversed: там за каждый снимок даётся 100 000; в exe — 100 (0x456C57).

## Что перенесено

| Функция exe | Адрес | Где |
| --- | --- | --- |
| `CPickups::DoPickUpEffects` (видимость, корона снимка) | 0x455720 | `Pickups::DoPickUpEffects` |
| `CPickups::PictureTaken` | 0x456A70 | `Pickups::PictureTaken` |
| `CWeapon::TakePhotograph` (проверка режима, стат 0xA6) | 0x73C1F0 | `ASaBootstrapGameMode::TakePlayerPhotograph` |
| 0958/0959/095A: счётчики 0xE8/0xF2/0xF4 | 0x4778AA | `FSaScriptWorld::CreateCollectablePickup` |

Хост:

- `PickupPreRender` (`SaBootstrapPickups.cpp`) на шаге пикапов после `CPickups::Update` вызывает
  `DoPickUpEffects` для каждого объекта; корону регистрирует следующий шаг корон
  (`SaBootstrapCoronas.cpp`, текстура `coronastar`). `DrawPickups` уже не рисовал объекты с битом
  `DoNotRender`.
- Камера (`WEAPON_FIRE_CAMERA`) теперь проходит `FirePedWeapon` → `CWeapon::Fire` →
  `Photograph()` → `TakePlayerPhotograph`. Вид — нарисованная камера (`DrawnCamera*`) как
  `CameraFrustum` (как в `UpdateRenderer`), FOV — FOV камеры Unreal, которую ставят камеры GTA.
- Деньги — деньги игрока скриптов; статы — `PlayerStats`.

## Отклонения и не перенесено

- PreRender: в exe только для объектов списка рендера, в порядке списка. Порт обновляет бит
  видимости у всех объектов (чтобы снимок не мелькнул на шаг, входя в кадр); корону и `rand` для
  неё дают только объекты, чья сфера 1 м в пирамиде вида (дальность прорисовки не учитывается), в
  порядке пула. Корона появляется на шаг (33 мс) позже, чем в exe.
- `sin` считается в double и округляется до float (x87 `fsin` при PC24 — одно округление; на
  совпадение по битам не сверялось оракулом).
- `IsVisionFXActive` — всегда ложь (очки ночного/инфракрасного видения не перенесены).
- Зеркало (`m_bMirrorActive`) не перенесено: второго вида нет.
- `CGarages::TriggerMessage` не перенесён: `SN_ONE`/`SN_ALL` с числами пишутся в лог (один раз
  предупреждение).
- `TakePhotograph`: вспышка `camflash`, сохранение фото в галерею (`ms_bTakePhoto`), отметки
  сфотографированных педов (`bHasBeenPhotographed`) и объектов — не перенесены, лог один раз.
- Текст цены над недвижимостью (`RenderPickUpText`) и сама часть DoPickUpEffects с оборотом и
  масштабом остаются в хосте, как были.

## Проверка

- `snapshots_behavior` (без weapon.dat): объект скрыт вне `MODE_CAMERA` и виден в нём; корона ночью
  (цвет при `rand` 0 и 32767 — с округлением `r · 0.7f` до float: 70, а не 69; размер и его период
  0x2000), нет короны в 5 часов, есть с vision FX; аптечка видна и скрыта в катсцене; выбор
  ближайшего снимка в кадре, порог `90 / FOV · 20` строгий (20 м при FOV 90 — нет, при 60 — да),
  зеркало, деньги 100, статы, `SN_ONE 1 3`, `SN_ALL` и +100 000.
- Пять намеренных поломок (double вместо float в `r · 0.7`, `>=` в пороге, 100 000 за снимок,
  `<= 5` часов, «последний» вместо «ближайшего») — тест поймал все пять.
- Оракула Unicorn нет: значения взяты из дизассемблера, сверка с exe по битам не делалась.
- В игре не проверялось (запусков не было): видимость в объективе, корона ночью, сбор фото.
