# CTimeCycle: цвета по часам и погоде

Ядро: `Source/SaGameCore/Private/TimeCycle.cpp`, `Public/TimeCycle.h`. Написано по инструкциям
`gta_sa.exe` 1.0 US и сверено с ним побитово; кода gta-reversed в файлах нет (ADR 0142).

## Адреса

| Функция | Адрес | В порту |
| --- | --- | --- |
| CTimeCycle::Initialise | 0x5BBAC0 | `TimeCycle::Load` (без SilentPatch) |
| CColourSet::CColourSet | 0x55F4B0 | `Sample` |
| CColourSet::Interpolate | 0x55F870 | `Blend` |
| CTimeCycle::StartExtraColour / StopExtraColour | 0x55FEC0 / 0x55FF20 | одноимённые |
| CTimeCycle::AddOne | 0x55FF40 | `AddBox` |
| CTimeCycle::FindTimeCycleBox | 0x55FFD0 | `FindBox` |
| CTimeCycle::SetConstantParametersForPostFX | 0x560210 | `SetConstantParametersForPostFx` |
| CTimeCycle::CalcColoursForPoint | 0x5603D0 | одноимённая |
| CTimeCycle::FindFarClipForCoors | 0x5616E0 | одноимённая |
| CTimeCycle::Update | 0x561760 | одноимённая |
| CVector::Normalise | 0x59C910 | `Normalise` |
| CCustomBuildingRenderer::UpdateDayNightBalanceParam | 0x5D7F80 | `DayNightBalance` |
| CClouds::RenderSkyPolys (серый под горизонтом) | 0x7146E0..0x7147B3 | `SkyBelowHorizon` |

Таблицы exe: часы выборок 0x8CDECC, серый под горизонтом 0x8CDED8, цвет туннеля 0x8CDEE0 (9).
Глобалы, которые оракул задаёт: часы 0xB70150..53, погода 0xC8130C/1C/20, под водой 0xC8132C,
туннель 0xC81334, камера 0xB6F02C/0xB6F03C, взгляд вниз 0xB6F9B4, множитель огней 0x8D4B5C, шаг
0xB7CB5C, яркость меню 0xBA6784, ночное и тепловое зрение 0xC402B7..B9.

## Оракул

`tools/prepare_timecycle_exe_oracle.py` (CMake: `SA_TIMECYCLE_EXE`, тест
`timecycle_executable_comparison`, `tests/timecycle_exe_comparison.cpp`). 60 последовательностей:
сгенерированный timecyc.dat читает сам Initialise (строки через настоящий CFileLoader::LoadLine,
sscanf эмулируется), затем до 20 зон AddOne и 300 операций на одном состоянии: Update, расчёт в
точке, FindFarClipForCoors, Start/StopExtraColour. После каждой сравниваются все таблицы, зона,
набор цветов и состояние (m_CurrentColours, вектор на солнце и тень педа текущего слота,
снижение тумана, доп. цвет, серый под горизонтом, добавка яркости). Генератор нарочно даёт
короткие строки, поле dirMult до 300, чёрный верх неба доп. цветов, точки ровно на границе
спада зоны, отрицательные LOD-множители, камеру на 20/200/220/500 и у края карты ±3000/4000.

С багом 347 генератор отдельным ГСЧ (0x439510) даёт ~12 % случаев «часов под читом»: секунды до
65535, интерполяция погоды `(секунды/60 + минуты)/60` до ~18. Порт до исправления: 20 729 из 23 412.

Итог: 23 412 из 23 412 случаев совпадают. Кадры оригинала (`timecycle_frames_comparison`,
журнал `dawn-colours/FrameCapture-dawn.log`): 22 кадра, 792 значения, 0 расхождений.

Намеренные поломки: см. ADR 0142 (поймано и почему пропущено остальное).

## Чем exe отличался от прежнего порта (наследство upstream)

- Каналы зоны доп. цвета (низ неба, вода, ambient, фильтры) exe сравнивает с −1 после расширения
  байта, а это никогда не верно: смешивание идёт всегда. Прежний порт пропускал значение 255. В
  стоковом timecyc.dat ни один такой канал погод 21/22 не равен 255, так что на стоковых данных
  разницы нет.
- Дальность зоны: exe всегда смешивает с меньшим из двух (`keep*far + min(zone, far)*w`), прежний
  порт — только если зона ближе.
- Константы exe вместо деления: сила зоны ×0.01, z-допуск ×(1/3 как float), камера выше 200 —
  ×0.0033333334, край карты ×0.001, доп. цвет ×0.0083333338 за шаг, освещённость dirMult ×0.01.
- Расстояние до зоны: `sqrt(dz² + dy² + dx²)` в этом порядке сумм.
- Серый под горизонтом сначала становится целым байтом (`_ftol`), потом смешивается с низом неба.
- Смог: при подъёме ≤ 20 смешивание пропускается совсем (вес 0).
- HighLightMinIntensity смешивается как 32-битное целое.

## Секунды часов — байт (баг 347)

`CClock::ms_nGameClockSeconds` (0xB70150) 16-битный, и под читами MIDNIGHT/DUSK он растёт до 65535:
`CClock::Update` (0x52CF10) не двигает последний тик, а секунды — `(now − tick) × 60 / длина минуты`.
Читатели в exe разной ширины:

| Адрес | Функция | Ширина |
| --- | --- | --- |
| 0x72B873 | `CWeather::Update`, интерполяция погоды | байт |
| 0x5604CF | `CTimeCycle::CalcColoursForPoint`, час для столбцов | байт |
| 0x560A3D | там же, минуты дня для вектора на солнце | слово |
| 0x5D7F92, 0x6FAB42 | баланс день/ночь | слово |
| 0x7139BF | `CClouds::Render`, луна | слово |

Порт читал слово и в двух «байтовых» местах (gtasa-pc-matching и gta-reversed пишут
`GetGameClockSeconds()` без сужения). Под читом интерполяция уходила за 1, смесь двух погод
экстраполировалась, каналы неба упирались в 255: жёлтые облака, зелёный туман, затем бирюзовое небо
(кадры игрока в `build\original-frames\347\port-*`). Теперь `ClockHoursToday` и `Weather::Update`
берут младший байт: интерполяция ≤ (255/60 + минуты)/60, и при каждом переходе байта через 0
список погоды делает шаг, как в exe.

Кадры оригинала (`tools/bug347_midnight_shots.txt`, `capture_original.ps1`, флаг `midnight`):
Грув-стрит, 00:00, секунды 65 → 1234, интерполяция 0.018 → 0.06, небо ночное (skyTop 0 22 23),
кадры `m347-a..f` там же. Сценарий `cheat-midnight-held-sky`: 120 с под читом с погодами 1→2,
каждую секунду строка `TimeCycle:`; интерполяция выше 0.1 запрещена.

## Что не перенесено

- 0xB7CB20/0xB7CB24 (старая/новая погода, которые Calc записывает для других систем) — в порту
  погоду держит `sa::Weather`.
- `FindTimeCycleBox` при числе зон > 20: exe пишет за массив, порт хранит список.
- sscanf в оракуле эмулирован (`surfaces_handling_oracle.scan`); числа с плавающей точкой порт
  читает через double, как CRT.
- FSIN/FCOS: Unicorn считает их в double, железо — в 64-битной мантиссе; порт берёт double. На
  кадрах оригинала расхождений нет, но последний бит при особых углах не доказан.

## Отличия (опции)

- `Load(..., silentPatch=true)` — исправление SilentPatch для dirMult и строки
  RAINY_COUNTRYSIDE 8PM (выбор пользователя, `docs/notes/point-lights.ru.md`); оракул проверяет
  только путь exe.

## Что проверено, что нет

Проверено: ядро собрано; `timecycle_exe_comparison` (с случаями бага 347), `timecycle_behavior`, `weather_behavior`,
`timecycle_frames_comparison`. Не проверено: сборка Unreal и сценарии неба (`dawn-colours`,
`night-lights`, `sky-*` и прочие с `covers` по TimeCycle) — в следующей пачке координатора.
