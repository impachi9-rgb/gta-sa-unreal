# Видимая погода (баг 135)

Пользователь: «нет погодных эффектов: туман, песчаная буря, дождь». Смена погоды (`CWeather`:
список погод по регионам, `ForceWeather`/`ForceWeatherNow` из скриптов, читы) была перенесена раньше
(`Weather.h`, `docs/handoff-codex.ru.md`) и работала: не было видимых эффектов. Теперь перенесены они.

Источник истины — gta_sa.exe 1.0 US; gta-reversed — только карта имён (где он расходится с exe — ниже).

Файлы: `Source/SaGameCore/Public/WeatherFx.h`, `Private/WeatherFx.cpp`;
`Source/SaUnreal/Private/SaBootstrapWeatherFx.cpp` (хост, лог `LogSaWeatherFx`);
`tests/weather_fx_comparison.cpp`, `tools/prepare_weather_fx_oracle.py`, `tests/mutations/weather_fx.json`,
`cmake/WeatherFx.cmake`; материал поста — `tools/ue_weather_materials.py` (`M_GtaWeatherPost`).
Вставки в общие файлы: три вызова в `SaBootstrapGameMode.cpp` (после `GameWeather.Update`, после
`StepCoronas`, после `DrawCoronas`), `CoronaState()` в `SaBootstrapCoronas.cpp`; последний `-SaWeather=`
в командной строке теперь главнее первого (сценарий перекрывает общий `-SaWeather=0`).

## Что перенесено

| Функция | Адрес | Что |
| --- | --- | --- |
| CWeather::RenderRainStreaks | 0x72AF70 | 32 штриха дождя (линии 1 px, цвет 210,210,230), сила `CurrentRainParticleStrength` |
| CWeather::AddRain | 0x72A9A0 | брызги `prt_splash` по земле, дымка дождя `prt_sand2`, `StreamAfterRainTimer` |
| CWeather::AddSandStormParticles | 0x72A820 | пыль `prt_sand2` при `Wind > 1.01` (песчаная буря, погода 19) |
| CPostEffects::Update / Render (дождь) | 0x7046A0, 0x704FBB | «зерно» `Grain(counter/4)`: счётчик к `Rain·128` по 1 за кадр |
| CPostEffects::Render (выбор марева) | 0x7050A0 | `HeatHazeFX(HeatHazeFXControl)` днём в жару, `HeatHazeFX(1)` под водой |
| CPostEffects::HeatHazeFXInit / HeatHazeFX | 0x701450, 0x701780 | 180 квадов-копий кадра, поднимающихся вверх |
| CClouds::MovingFogInit / _Create / _Update / MovingFogRender | 0x713660, 0x713760, 0x716B10, 0x716C90 | 350 клочьев тумана (`cloudmasked`) в SF-тумане (`Foggyness_SF`) |
| CCoronas::RenderReflections | 0x6FB630 | отражения корон на мокрой дороге (`WetRoads`), `coronareflect`, без теста глубины |

Найдено по exe (gta-reversed иначе):

- `RenderRainStreaks`: сила = `ftol((64 − FogReduction) · ftol(Rain·110) / 64)` — exe усекает член дождя
  до умножения; позиции штрихов целые (усечение), второй конец — альфа `strength >> 1`
  (`strength << 23 | 0xD2D2E6`).
- `AddRain`: вертикальная линия брызг идёт от **мировых** z = 40 до z = −40; угол — `(r & 0xFF) − 128) ·
  0.00625 + ориентация` или `(rand & 0xFF) · 0.0245` (константа 0x3CC8F5C3, не 2π/256); альфа дымки
  «качается»: `+0.0025`, затем `−0.0025`, если перескочила; условия — `currArea`, зона игрока, высота
  камеры ≤ 900 (а не `CanSeeOutSideFromCurrArea`).
- `MovingFogRender`: выход, если `currArea ≠ 0` **и**/или зона игрока ≠ 0 (оба условия); 6 вершин на
  квад (индексы 0,1,2,0,2,3); альфа = `ftol(Foggyness_SF · интенсивность клочка · CurrentFogIntensity)`.
- `RenderReflections`: дальность `min(farClip·0.75, 55)`, яркость
  `ftol(WetRoads · fade · (20 − высота) · 230 · 0.05)`; высота над дорогой перепроверяется раз в 16 кадров.

## Как устроено в порту

Функции, которые exe зовёт раз в кадр из отрисовки (штрихи, туман, зерно, марево, трава), идут раз
в шаг 30 Гц (кадр оригинала при 30 FPS) и рисуются каждый кадр Unreal: при любой частоте кадров их
поведение как в оригинале на 30 FPS. `AddRain` — в конце `CWeather::Update` на шаге, на общем `rand`
игры (`Random`), частицы — через `AddVehicleParticle` (статические системы `Fx_c`).

Отрисовка: штрихи — тонкие квады шириной 1 пиксель лицом к камере, туман — квады `cloudmasked` в
`M_GtaFx_Alpha`, отражения — спрайты `coronareflect` в `M_GtaCorona_Overlay` (аддитивно, без глубины);
зерно и марево — пост-материал `M_GtaWeatherPost` после тонмаппинга (приоритет 1, после цветового
фильтра): шум 256×256 и до 180 прямоугольников кадра (текстура данных 180×2), в порядке exe (зерно,
затем марево с копии кадра, взятой после зерна).

## Отступления (явные)

- `rand` функций отрисовки (штрихи, туман, марево, зерно, батчи травы) — свой поток (как у SpeedFX):
  в exe это общий `rand` игры, вызываемый из отрисовки кадра.
- `Grain` в exe пересевает общий `rand` от часов (`srand(time + ms)`) — недетерминировано; в порту
  шум из своего потока, общий `rand` не трогается.
- Вид из машины от первого лица и крыша машины (`GetLookingLRBFirstPerson`, `CarHasRoof`) не перенесены
  — входы ложны; зона игрока = `currArea` (нет кодов зон у педов в порту).
- Квады марева рисуются шейдером по экранным прямоугольникам; фильтрация копии кадра — билинейная.

## Цена марева (баг 157)

В exe `HeatHazeFX` (0x701780) копирует растр камеры целиком в `pRasterFrontBuffer`
(`RwRasterRenderFast`, полный размер кадра) и рисует поверх 180 квадов из этой копии — одна копия
кадра на кадр, область квадов — по всему кадру (частицы рождаются в любой точке, поднимаются вверх).

В порту проход марева (`FSaHeatHazeExtension`) стоит последним в цепочке и пишет в back buffer:
раньше он делал две полные копии (сцена → back buffer, затем back buffer → копия для выборки).
Теперь квады берут пиксели прямо из цвета сцены (это и есть копия кадра до марева), копия остаётся
одна — как в exe. Своя копия делается, только если проход идёт не последним (на месте).

`-SaHeatHazeScale=<0.125..1>` (отступление, по умолчанию 1 = как в exe): эта собственная копия
меньшего размера, квады берут пиксели из неё (размытие). На последнем проходе копии нет, поэтому
опция там ничего не меняет: дешевле уже не сделать без своего шейдера, совмещающего перенос в back
buffer и квады в одном проходе. Не замерено: снижение стоимости (сценарий `profile-systems-park`,
строка `Systems haze`, и `GPU/SaHeatHaze` в CSV с `-csvGpuStats`).

## Не перенесено (лог один раз)

- Режим альфа-маски марева (`HeatHazeFX(1, true)` от FX-эмиттеров `heathaze` — сами эмиттеры не
  перенесены, `docs/notes/fx.ru.md`).
- `CPostEffects::Fog` (флаг `m_bFog` никем не ставится), подводная рябь `UnderWaterRipple`. Объёмные облака
  и радуга перенесены позже (`sky.ru.md`).
- Вспышка молнии в небе была и раньше (`lightningFlash`), отдельной отрисовки молний нет.

## Проверено

- Ядро: оракул (`-DSA_WEATHER_FX_EXE=…`) — 7673 записи (штрихи 2741, дождь 1588, туман 1729,
  марево 964, отражения 651) совпали с exe бит в бит; 12 из 12 намеренных поломок оракул поймал.
- Поведенческие проверки без exe (`weather_fx_behavior`): зерно 0 → 32 → 0, штрихи не рисуются в
  интерьере, выбор марева.
- Unreal `SaUnreal Win64 Development` собран (`toolsuild_branch.ps1`, 4fac6ab). Прогоны без окна в пакете
  с exe ветки: `weather-rain` (32 штриха, частицы `AddRain`), `weather-fog-sf` (350 клочьев),
  `weather-sandstorm` (пыль при ветре 1.5), `plants-grass` (23 треугольника, 320 растений) — ожидаемые
  строки есть; `weather-rain` (forbid) и `weather-heat-haze` падают только из-за отсутствия
  `M_GtaWeatherPost` в Content (скрипт `tools/ue_weather_materials.py` ещё не запущен в основной копии):
  зерно и марево поэтому кадром не проверены.
- Кадры оригинала (`tools/capture_original.ps1`, 12:00, та же камера) против порта (`-SaCamera`/`-SaLookAt`):
  `build/original-frames/weather-fx/rain.png` основной копии (не в Git: кадры оригинала в репозиторий
  не кладутся) — штрихи как в оригинале, в оригинале ещё зерно; `fog.png`, `sandstorm.png`,
  `grass.png` (пучки травы на газоне Глен-парка, порт с камеры CJ). Слева оригинал, справа порт.
