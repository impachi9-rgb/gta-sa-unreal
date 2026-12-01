# ADR 0151: Масштаб рендера, апскейлер и генерация кадров для слабых видеокарт

- **Статус:** предложено
- **Дата:** 2026-12-02
- **Группа:** отклонение от exe (опция, по умолчанию выключена)

## Контекст

Владелец просил опции FPS для слабых ПК по образцу апскейлеров в модах. Порт рисует forward-
рендером с MSAA (ADR 0040) в полном разрешении вывода; в меню F10 есть методы сглаживания, в
том числе TSR, но ничто не снижало внутреннее разрешение. В `gta_sa.exe` сцена всегда в
разрешении видеорежима; это не порт, а опция.

Факт движка (UE 5.8, `Engine/Source/Runtime/Renderer/Private/SceneRendering.cpp`, блок
«Automatic screen percentage fallback»; `PostProcess/TemporalAA.cpp`, `GetMainTAAPassConfig`):
временной апскейл (TAAU, TSR, сторонний `ITemporalUpscaler`) возможен только после временно́го
метода сглаживания (`r.AntiAliasingMethod` 2 или 4). При MSAA (3) `r.ScreenPercentage < 100`
даёт пространственный апскейл (`r.Upscale.Quality`, по умолчанию 3 — Catmull-Rom), а апскейлер
плагина производителя не включается вовсе.

## Решение

В меню F10 и `-SaGfx=` (`Source/SaUnreal/Private/SaGraphicsOptions.cpp`) три опции, сохраняются в
`SaUnrealGraphics.ini` как остальные:

1. **Render scale** (`scale`): 100 / 85 / 77 / 67 / 58 / 50 % — `r.ScreenPercentage` на уровне
   `SetByGameOverride`; **Auto 60 FPS / Auto 120 FPS** — динамическое разрешение
   (`r.DynamicRes.OperationMode=2`, `FrameTimeBudget` 16.7 / 8.3 мс, 50–100 %), текущая доля в
   заголовке F10 и в логе.
2. **Upscaler** (`upscaler`): **Auto** (на 100 % ничего не меняет, ниже — TSR), **Spatial**
   (сглаживание как выбрано, MSAA меню игры, затем пространственный апскейл), **TSR**
   (`r.AntiAliasingMethod=4`), **DLSS / FSR / XeSS** (метод 4 и переменная плагина; без плагина
   значение пропускается).
3. **Frame generation** (`framegen`): Off / DLSS / FSR / XeSS — только переменные плагинов и их
   модуль задержки (Reflex, XeLL); на D3D11 — предупреждение.

По умолчанию 100 %, Auto, Off: картинка и цена кадра как до этого решения.

**Auto ниже 100 % = TSR** — предварительно, до замера: на 67 % и ниже пространственное
растяжение MSAA-кадра мылит и ступенит края (MSAA сглаживает в низком разрешении, растяжение
увеличивает ступени), временно́й апскейл восстанавливает детали из истории кадров. Цена — вид
TSR (ореолы у движущихся объектов без векторов движения, мерцание тонкой геометрии) вместо MSAA.
Замер ниже может поменять выбор: константа `bAutoUpscalerIsTsr`.

**Плагины производителей** (исследование 2026-12-02 по первоисточникам; заметка
`docs/notes/upscalers.ru.md`):

| | Плагин UE 5.8 | Лицензия рантайма | В публичном GPL-3.0 репозитории | Forward / MSAA |
|---|---|---|---|---|
| NVIDIA DLSS 4.5 (SR), DLSS-G через Streamline | 8.7.2 (2026-07), UE 5.5–5.8, developer.nvidia.com, нужен аккаунт | NVIDIA RTX SDKs LICENSE (github.com/NVIDIA/DLSS); §4e запрещает использовать SDK так, чтобы он подпал под open-source лицензию. Исходник Streamline — MIT, DLSS-G — только DLL | нельзя ни код, ни DLL, ни пакет | forward в документации не упомянут; только после TAA/TSR, не с MSAA. DLSS-G: D3D12, обязателен Reflex, нужен «HUD-less» цвет, RTX 40+ |
| AMD FSR 4 / 3.1 (плагин `FSR`) | 4.1.2 (2026-11), UE 5.3–5.8, gpuopen.com/learn/ue-fsr | FidelityFX SDK `docs/license.md`: DLL — только двоичное распространение без изменений; шейдеры FSR1/2/3 — MIT | DLL и плагин нельзя; MIT-исходник FSR 2/3 можно портировать самим (большая работа, тоже без MSAA) | D3D12; требует метод 4; реактивная маска анимированных непрозрачных материалов в forward не строится (руководство AMD). FG: прокси swapchain, UI рисуется дважды или вычленяется |
| Intel XeSS 3 / XeSS-FG / XeLL (плагин `XeSS`) | 3.2.1 (2026-11), UE 4.26–5.8, github.com/GameTechDev/XeSSUnrealPlugin | исходник плагина MIT; `libxess*.dll` — Intel Simplified Software License (только двоичное) | исходник можно, но без DLL бесполезен; DLL нельзя | SR D3D12 (D3D11 только на Arc); FG D3D12, обязателен XeLL, сломан на 5.8.0/5.8.1 (нужен 5.8.2) |
| FSR 1, NVIDIA NIS (пространственные) | — | MIT | можно (как `ISpatialUpscaler`, работает с MSAA) | не сделано: см. отвергнутые |

Поэтому интеграция — **только локально, за проверкой сборки**: порт не компилирует ничего против
SDK, опции ставят консольные переменные плагина, если они есть в запуске. Разработчик кладёт
плагин в `Plugins/Vendor/` (в `.gitignore`); `SaVendorPlugins` в `Source/SaUnreal.Target.cs`
включает каждый найденный `*.uplugin` в обеих целях. Сборку с плагином **не выкладывать**.

Имена переменных: XeSS (`r.XeSS.Enabled`, `r.XeFG.Enabled`, `r.XeLL.Enabled`) и FSR
(`r.FidelityFX.FSR.Enabled`, `r.FidelityFX.FI.Enabled`) — из документации производителей; DLSS
(`r.NGX.DLSS.Enable`, `r.Streamline.DLSSG.Enable`, `t.Streamline.Reflex.Enable`) — с форума
NVIDIA, первичного документа нет. Лог в начале запуска перечисляет найденные.

## Отвергнутые варианты

- **Закоммитить плагин или DLL производителя** — лицензии не совместимы с GPL-3.0 (таблица выше).
- **Связать порт с SDK на этапе компиляции (`#if WITH_DLSS`)** — не нужно: плагины сами
  регистрируют апскейлер в движке, порту хватает их консольных переменных; меньше кода, который
  нельзя собрать без закрытого SDK.
- **MSAA + апскейлер производителя** — движок этого не умеет (апскейлер заменяет временной
  проход).
- **Свой FSR 1 / NIS как `ISpatialUpscaler`** — законно (MIT) и работает с MSAA, но это новый
  проход постобработки со своими шейдерами в репозитории; сначала замер, насколько встроенный
  Catmull-Rom хуже. Кандидат на отдельную задачу.
- **Свой порт FSR 2/3 (MIT) как `ITemporalUpscaler`** — большая работа; TSR уже есть в движке.

## Измеренный результат

**Не измерено** (владелец играл; координатор отложил прогоны на пакет слияний). Что запустить,
на 2560×1440, D3D12, вне экрана:

```powershell
tools\build_branch.ps1
tools\branch_package.ps1
tools\perf_render_scale.ps1 -Game build\package-branchN\Windows\SaUnreal\Binaries\Win64\SaUnreal.exe
```

`perf_render_scale.ps1` прогоняет `lscentre` и `fastdrive` для 100 % MSAA, 100 % TSR, 67 %
spatial, 67 % TSR, 50 % spatial, 50 % TSR (12 запусков, ≈ 35 мин) и пишет
`build\perf-routes\scale-report.md` (кадр mean/p50/p99, GPU p50). Кадры (≈ 8 мин), HUD в кадре:

```powershell
foreach ($c in @{ '100msaa' = ''; '67spatial' = '-SaGfx=scale:67,upscaler:spatial'; '67tsr' = '-SaGfx=scale:67,upscaler:tsr';
                 '50spatial' = '-SaGfx=scale:50,upscaler:spatial'; '50tsr' = '-SaGfx=scale:50,upscaler:tsr' }.GetEnumerator()) {
    tools\capture_view.ps1 -Package build\package-branchN -Name "scale-$($c.Key)" -Camera '2441,-1662,26.9' -LookAt '2520,-1668,14.6' -Clock '12:00' -Extra "-SaFreezeClock -SaCaptureHud $($c.Value)"
}
python tools\frame_diff.py <100msaa.png> <другой.png>
```

Заполнить: GPU p50 и кадр mean/p99 по каждой конфигурации; разница кадров с 100 % MSAA; HUD в
разрешении вывода; цены в меню (`Costs` опций `scale` и `upscaler`); подтвердить или поменять
`bAutoUpscalerIsTsr`. Ожидание: при кадре 2–4 мс на RTX 5070 в 1440p выигрыш мал (часть кадра
не зависит от разрешения); смысл опции — слабые видеокарты и 4K.

## Как вернуть поведение exe / выключить

F10 → Render scale 100 %, Upscaler Auto, Frame generation Off (по умолчанию), или удалить строки
`scale`, `upscaler`, `framegen` из `SaUnrealGraphics.ini`. Плагины — убрать папку `Plugins/Vendor`.

## Где код

- Файлы: `Source/SaUnreal/Private/SaGraphicsOptions.{h,cpp}`, `Source/SaUnreal.Target.cs`,
  `Source/SaUnrealEditor.Target.cs`, `.gitignore`, `tools/perf_render_scale.ps1`
- Заметки: `docs/notes/upscalers.ru.md`, `docs/notes/ue-graphics.ru.md`, `docs/bootstrap.md`
