# Название района (баг 232)

В оригинале в начале игры справа внизу появляется название района («Jefferson»), в порте — нет:
показ названий не был перенесён вовсе. Источник истины — gta_sa.exe 1.0 US; имена — gta-reversed
(`Hud.cpp`, `PlaceName.cpp`), где exe расходится с ним, взят exe (ниже).

## Адреса и что перенесено

| Функция | Адрес | Где в порте |
| --- | --- | --- |
| `CPlaceName::Process` | 0x571F20 (из `CUserDisplay::Process` 0x5720A0, `CGame::Process` 0x53C08B) | `sa::ui::ProcessPlaceName`, хост `FSaInterface::ProcessPlaceName` раз в кадр 30 FPS (`Rate.Tick()`) перед `StepGameLogic` |
| `CPlaceName::Display` | 0x571E60 | там же: `TheText.Get(zone.textLabel)` → `SetZoneName(name, false)` |
| `CHud::SetZoneName` | 0x588BB0 | `sa::ui::SetZoneName` |
| `CHud::DrawAreaName` | 0x58AA50 (из `DrawAfterFade` 0x58D542) | `sa::ui::DrawAreaName`, хост `SaInterface.cpp` после `DrawFade`, до субтитров |
| сброс из `DrawMissionTitle` | 0x58D27D (`m_ZoneState`, `m_ZoneFadeTimer` = 0) | `BigHud.resetZoneNameRequested` |
| сброс из `DrawBustedWastedMessage` | 0x58CADB (`m_ZoneState` = 0) | по первому кадру `Hud.bustedWasted` |
| `DoSettingsBeforeStartingAGame` | 0x573393: `SetZoneName(nullptr, true)` | новая игра — новый интерфейс (поля пустые); загрузка — `ResetZoneName()` в `LoadGameFrom` |

Состояния (`m_ZoneState` 0xBAA930): 0 не показан, 1 показан, 2 проявляется, 3 гаснет, 4 смена.
Новое имя (сравнение указателей, как в exe) из 0 → 2, если `!bPlayerIsOffTheMap && bDisplayHud`
или идёт переход entry/exit (`ms_exitEnterState` 1/2); из 1/2/3 → 4. Проявление и угасание по
`ftol(step·0.02·±1000)` мс за кадр, пока камера не в затемнении (`GetFading`, статус экрана 2 —
полностью чёрный: проявление сразу переходит в «гаснет» с альфой 255, угасание держится на 1000).
Показ — пока `m_ZoneNameTimer` ≤ 3000 мс (таймер считает с начала проявления). Субтитр
(`m_Message[0]`), заголовок миссии (`BigMessageInUse[1]` 0xBAA3E0) или wasted/busted
(`BigMessageInUse[2]` 0xBAA3E4) переводят в 3 без рисования. Шрифт готический, масштаб
`W/640·1.2 × H/448·1.9`, по правому краю, перенос `W/640·180`, тень 2, цвет HUD_COLOUR_LIGHT_BLUE,
точка `(W − W/640·32, (H − 104·H/448) + 76·H/448)`, `PrintStringFromBottom`.

Условия `DrawAfterFade` в хосте: не самолёт/вертолёт, нет обрабатываемой катсцены, нет широкого
экрана; меню рисуется другой веткой.

Расхождения exe и gta-reversed: `CPlaceName::Process` проверяет `CGame::currArea != 0` (в
gta-reversed `== AREA_CODE_1`); 0xBAA3E0/0xBAA3E4 в exe — `BigMessageInUse[1]/[2]` (в gta-reversed
названы `BigMessageX`; адрес записи 1.0 в `DrawMissionTitle` 0x58D273 подтверждает «in use»).

## Не перенесено

- Название машины (`CHud::m_VehicleState` 0xBAA448, `DrawVehicleName`): DrawAreaName переводит его
  состояние 1/2 в 3, BustedWasted обнуляет — в порте этого нет.
- `CEntryExitManager::GetPositionRelativeToOutsideWorld` в `CPlaceName::CalcPosition`: в интерьере
  место не меняется (`currArea != 0`), а `SetZoneName` имён не берёт, так что на показ не влияет.
- `CTheScripts::bPlayerIsOffTheMap`, `bDisplayHud` (DISPLAY_HUD) и `CHud::bScriptDontDisplayAreaName`
  в хосте не ведутся: на карте, HUD включён, показ разрешён. `DISPLAY_ZONE_NAMES` (0x09BA) остаётся
  «not implemented»: в exe нет прямой записи в 0xBAA3F8 из обработчика, нужно отдельно найти.
- Цвет банды при войне банд (`CGangWars::bGangWarsActive`, `CPopCycle::m_pCurrZoneInfo`): войн нет,
  всегда голубой; вход для цвета в ядре есть.

## Проверка

- `area_name_behavior` (без exe): CPlaceName (тот же зон/тот же текстовый ключ/интерьер/нет зоны),
  SetZoneName (интерьер, принудительно, пока показан), полный цикл (51 кадр проявления, показ до
  3040 мс таймера, угасание, повтор не показывается, смена имени), чёрный экран, субтитр, HUD
  скриптом выключен, entry/exit. Три намеренные поломки (порог 3000, `currArea`, имя после смены)
  тест поймал все три.
- Оракула нет: функции маленькие, проверены по дизассемблеру; оракул в Unicorn был бы
  `tools/prepare_area_name_oracle.py` над DrawAreaName с заглушками CFont/CCamera.
- Не проверено: сборка Unreal, запуск игры, сравнение кадра с `build\user-frames\230-original-0635.webp`.
