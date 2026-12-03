# ADR 0209: меню сглаживания DLAA / TSR / TAA / SMAA / Off, DLAA по умолчанию на RTX, история TSR 100 %

- **Статус:** предложено
- **Дата:** 2026-12-04
- **Группа:** оптимизация

## Контекст

Опция `aa` (ADR 0159) предлагала в modern-меню TSR, TAA, SMAA, FXAA, DLAA и «Game menu». Замеры
владельца в пакете (RTX 5070, 2560×1440): TSR 210–220 FPS и самый дорогой проход (2,5 мс), TAA
350–400 FPS, но мыльный, SMAA и FXAA — лесенки, FXAA хуже. Плагин DLSS 8.9.0 установлен
локально, DLAA работает. Провода сглаживает ADR 0203, мипы всех текстур — дополнение к ADR 0031.
Владелец хочет меньше и понятнее: DLAA, TSR, TAA, SMAA и Off, без цен рядом со значениями.
ADR 0195 и `docs/notes/frame-time.ru.md` замерили `r.TSR.History.ScreenPercentage=100`
(TSR 2,50 → 1,77 мс) в одном прогоне и оставили решение владельцу.

## Решение

- Значения `aa`: DLAA, TSR, TAA, SMAA, Off, Game menu (`GraphicsSettings.h`, `kAaDlaa`…).
  FXAA удалён; «Game menu» — значение только режима Original (`Value::originalOnly`): меню его
  пропускает, `SetModernValue` не берёт, `-SaGfx=aa:gamemenu` по-прежнему работает (диагностика).
  Off — `r.AntiAliasingMethod 0`.
- Старые ini (сохраняются имена, не индексы): `aa=FXAA` в `[modern]` читается как SMAA (второй
  метод без истории, `Setting::retired`), `aa=Game menu` — как умолчание; оба с предупреждением
  `Graphics settings: ...` в логе, следующая запись файла пишет новое значение.
- Умолчание modern: DLAA, если плагин DLSS установлен и сам говорит, что карта его тянет
  (`UDLSSLibrary::IsDLSSSupported` через рефлексию: порт не компилируется против плагина), иначе
  TSR (`ChooseModernAa`). Хост решает один раз при старте (`FSaGraphicsOptions::Start` →
  `SaGraphicsSettings::SetModernDefault`) и пишет `the modern anti-aliasing default is ...`.
  Пресеты, у которых было умолчание (Medium, High, Ultra), следуют за ним; Low — TAA. DLAA
  предлагается в меню только при том же условии.
- Цен у значений `aa` нет (тест это проверяет).
- TSR держит историю на выходном разрешении: `r.TSR.History.ScreenPercentage 100` вместо 200
  проекта, на уровне `SetByGameOverride` в `ApplyValues`.

## Отвергнутые варианты

- Оставить «Game menu» в modern-меню — владелец просил убрать; Original продолжает следовать
  меню игры.
- Читать `aa=FXAA` как умолчание — SMAA ближе: тоже без истории, без размытия и шлейфов.
- Компилироваться против `DLSSBlueprint` — плагин не может быть в репозитории (лицензия,
  `docs/notes/upscalers.ru.md`); рефлексия не требует его заголовков. Запасной путь без класса —
  NVIDIA и «RTX» в имени адаптера.
- Показывать цены у значений — владелец явно не хочет.

## Измеренный результат

exe ветки `9897491c` в `build\package-branch1` (жёсткие ссылки на `package-play`, контент с
проводами ADR 0203), `tools\perf_routes.ps1`, D3D12, 2560×1440 `-ForceRes`, вне экрана, 12:00,
погода 0, `-SaGfx=aa:tsr`, у 200 % ещё `-SaTsrHistory200`; порядок 100, 200, 200, 100, 100, 200.
p50 по трём прогонам, мс:

| маршрут | кадр 200 % | кадр 100 % | GPU 200 % | GPU 100 % |
|---|---|---|---|---|
| lscentre | 4,85 / 5,16 / 4,83 (4,95) | 4,02 / 4,09 / 4,04 (4,05) | 4,52 / 4,71 / 4,48 (4,57) | 3,70 / 3,76 / 3,73 (3,73) |
| fastdrive | 4,90 / 4,89 / 4,81 (4,86) | 4,06 / 4,08 / 4,06 (4,07) | 4,34 / 4,34 / 4,30 (4,33) | 3,57 / 3,59 / 3,58 (3,58) |

GPU −0,84 мс (lscentre) и −0,75 мс (fastdrive); около 202 → 247 FPS по кадру p50. Разброс между
прогонами одной стороны — до 0,3 мс, разница сторон — больше 0,7 мс в каждом прогоне.

Кадры у перекрёстка Маркета (`tools\wire_aa_frames.ps1`, ROI 628,695,730,760, `wire_continuity.py`):
TSR 200 % — 671 px, 5 кусков, unbroken 0,996; TSR 100 % — 688 px, 7 кусков, 0,974; DLAA —
680 px, 4 куска, 0,996. На вырезке (`market-crop-tsr200-tsr100-dlaa.png`) провода и решётка
башен Уоттса на глаз одинаковы. Кадры держатся — 100 % стало умолчанием. Всё лежит в
`build/original-frames/aa-menu/` основного checkout (`perf.txt`, кадры, JSON), отчёты прогонов —
`build/perf-routes/aa-h{100,200}-{1,2,3}`.

В логе прогонов: `the modern anti-aliasing default is DLAA (the DLSS plugin says the card runs it)`.

Не проверено: стабильность тонкой геометрии в движении (кадры неподвижные), цена DLAA против TSR
на маршрутах, поведение на карте без RTX и без плагина (путь без плагина — только тесты ядра),
пресеты и миграция ini в самом меню игры.

## Как вернуть

- История TSR 200 %: `-SaTsrHistory200`.
- Сглаживание как у exe: режим Original или `-SaGfx=aa:gamemenu`; любое значение — `-SaGfx=aa:...`
  или меню F10.
- Умолчание TSR на машине с DLSS: выбрать TSR в меню (выбор сохраняется) или
  `ChooseModernAa` в `GraphicsSettings.cpp`.

## Где код

- `Source/SaGameCore/Public/GraphicsSettings.h`, `Private/GraphicsSettings.cpp`,
  `Private/GraphicsSettingsCatalog.cpp`, `Private/GraphicsScreenModel.cpp`
- `Source/SaUnreal/Private/SaGraphicsOptions.cpp` (`DlssSupported`, умолчание, история TSR),
  `SaGraphicsSettings.cpp/.h` (`SetModernDefault`)
- `tests/graphics_settings_behavior.cpp`, `tools/perf_aa.ps1` (`tsr200`, `noaa` = `aa:off`)
- Заметки: `docs/notes/ue-graphics.ru.md`, `docs/notes/upscalers.ru.md`,
  `docs/notes/graphics-settings.ru.md`, `docs/notes/frame-time.ru.md`
