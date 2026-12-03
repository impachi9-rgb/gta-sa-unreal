# Масштаб рендера, апскейлеры и генерация кадров

Это не порт функции exe: в `gta_sa.exe` сцена всегда рисуется в разрешении видеорежима. Опции
меню F10 (`FSaGraphicsOptions`, `Source/SaUnreal/Private/SaGraphicsOptions.cpp`) для слабых
видеокарт. По умолчанию 100 %, TSR (с ADR 0159 рендер только deferred, MSAA нет), без генерации
кадров. Решение и замеры: [ADR 0153](../adr/0153-render-scale.ru.md); замеры ADR 0153 сделаны
ещё в forward + MSAA.

## Опции

| Опция (`-SaGfx=` ключ) | Значения | Как сделано |
|---|---|---|
| Render scale (`scale`) | 100 / 85 / 77 / 67 / 58 / 50 %, Auto 60 FPS, Auto 120 FPS | `r.ScreenPercentage`; Auto — динамическое разрешение (`r.DynamicRes.OperationMode=2`, бюджет 16.7 / 8.3 мс, 50–100 %), текущая доля видна в заголовке F10 и в логе (`auto render scale N %`) |
| Upscaler (`upscaler`) | Auto / Spatial / TSR / DLSS / FSR / XeSS | см. ниже |
| Frame generation (`framegen`) | Off / DLSS / FSR / XeSS | только с установленным плагином производителя |

`-SaGfx=scale:67,upscaler:tsr` — на один запуск; выбор в меню пишется в `SaUnrealGraphics.ini`
в пользовательских файлах порта вместе с остальными опциями F10.

HUD, радар, меню игры и панель F10 рисуются Canvas'ом после апскейла, в разрешении вывода
(так устроен движок; кадрами ещё не проверено, команды в ADR 0153).

### Как сцена доходит до разрешения вывода

Движок (UE 5.8, `Renderer/Private/SceneRendering.cpp`, «Automatic screen percentage fallback»)
апскейлит временно́ только после временно́го сглаживания (TAA 2 при `r.TemporalAA.Upsampling 1`,
TSR 4); при SMAA (5) и без сглаживания — пространственно (`r.Upscale.Quality`, по
умолчанию 3: Catmull-Rom). Сторонний апскейлер (`ITemporalUpscaler` плагина) заменяет временной
проход (`GetMainTAAPassConfig`), поэтому под ним ставится TSR.

* **Auto** — апскейл самого сглаживания: TSR и TAA (TAAU) временно́й, DLAA — плагин DLSS;
  у SMAA, Off и «Game menu» ниже 100 % — TSR вместо них (`bAutoUpscalerIsTsr`).
* **Spatial** — TAA и пространственное растяжение после него (`r.TemporalAA.Upsampling 0`); TSR и
  DLAA пространственного режима не имеют, на их месте TAA. SMAA и Off остаются как есть.
* **TSR** — `r.AntiAliasingMethod=4` на любом масштабе (на 100 % это то же, что `aa:tsr`).
* **DLSS / FSR / XeSS** — `r.AntiAliasingMethod=4` и переменная плагина. Значения пропускаются в
  меню, пока плагина нет; сохранённый выбор без плагина — Auto с предупреждением в логе.
* **DLAA** (опция `aa`, ADR 0159) — DLSS на 100 %: `r.NGX.DLSS.Enable 1` и, если плагин её
  объявляет, `r.NGX.DLAA.Enable 1` (имя с форума NVIDIA, первичным документом не подтверждено).
  Без плагина значение пропускается в меню, сохранённый выбор — TSR с предупреждением.
  ADR 0207: DLAA доступен, только если плагин сам говорит, что карта его тянет
  (`UDLSSLibrary::IsDLSSSupported`, вызов через рефлексию — плагин не компилируется вместе с
  портом; без этого класса — NVIDIA и «RTX» в имени адаптера), и тогда он же — умолчание
  modern; иначе умолчание TSR. Лог один раз: `the modern anti-aliasing default is DLAA (...)`.

## Плагины производителей: только локально

Ни один плагин не может быть в публичном репозитории GPL-3.0 и в выкладываемом пакете
(подробности и ссылки — ADR 0153):

| | Лицензия рантайма | Почему нельзя в репозиторий |
|---|---|---|
| NVIDIA DLSS / DLSS-G (Streamline) | NVIDIA RTX SDKs LICENSE | §4e запрещает использовать SDK так, чтобы он подпал под open-source лицензию |
| AMD FSR 4 / FSR 3.1 (плагин `FSR`) | двоичная лицензия FidelityFX SDK (`docs/license.md`) | только двоичное распространение, без изменения; GPL требует исходников |
| Intel XeSS / XeSS-FG / XeLL (плагин `XeSS`) | Intel Simplified Software License | то же; исходник плагина MIT, но без закрытых DLL бесполезен |

Поэтому порт **ничего не компилирует против них**: опции только ставят консольные переменные
плагина, если те существуют в запуске. В начале запуска лог пишет, какие нашлись:
`Unreal graphics: vendor plugin variables: ...`.

### Как разработчику поставить плагин у себя

1. Скачать плагин у производителя под UE 5.8 (DLSS — developer.nvidia.com/rtx/dlss, нужен
   аккаунт разработчика; FSR — gpuopen.com/learn/ue-fsr; XeSS — релизы
   github.com/GameTechDev/XeSSUnrealPlugin) и принять его лицензию самому.
2. Распаковать папку плагина в `Plugins/Vendor/<Плагин>/` чекаута (папка в `.gitignore`).
3. Собрать как обычно (`tools\build_branch.ps1` или редактор). `Source/SaUnreal.Target.cs`
   (`SaVendorPlugins`) включает каждый `*.uplugin`, найденный под `Plugins/Vendor`, и пишет об этом
   в вывод UnrealBuildTool. Без папки сборка та же, что раньше.
4. В игре: F10 → Upscaler / Frame generation. RHI — Direct3D 12 (по умолчанию проекта);
   генерация кадров на D3D11 не работает, лог предупреждает.

**Сборку с плагином производителя не выкладывать** (ни пакет, ни бинарники): это распространение
закрытого SDK вместе с GPL-программой.

### Переменные (по документации производителей)

| | Апскейлер | Генерация кадров | Задержка |
|---|---|---|---|
| XeSS | `r.XeSS.Enabled` | `r.XeFG.Enabled` | `r.XeLL.Enabled` (обязателен для XeFG; на 5.8.0/5.8.1 сломан, нужен 5.8.2) |
| FSR | `r.FidelityFX.FSR.Enabled` | `r.FidelityFX.FI.Enabled` (по умолчанию 1 — порт ставит 0, если не выбрано) | Anti-Lag 2 — отдельный плагин, не подключён |
| DLSS | `r.NGX.DLSS.Enable` | `r.Streamline.DLSSG.Enable` | `t.Streamline.Reflex.Enable` |

Имена XeSS и FSR — из README/руководства производителя; имена DLSS — с форума NVIDIA, не из
первичного документа. Порт ставит каждую переменную плагина явно (1 выбранному, 0 остальным).

## Что не проверено

* **Ни один плагин производителя не запускался**: на этой машине их нет, скачивание требует
  принятия лицензий человеком. Проверено только, что без плагинов опции пропускаются и сборка не
  меняется. Работа DLSS/FSR/XeSS с отложенным рендером порта (векторы движения unlit-материалов,
  `PoseableMesh` педов, процедурные меши) не проверена. Forward + MSAA снят (ADR 0159): вопросы
  о реактивной маске FSR в forward и о мультисэмплированных целях больше не стоят.
* DLAA: включается ли он у плагина DLSS сам на 100 % или только `r.NGX.DLAA.Enable` — не
  проверено.
* Генерация кадров и UI: DLSS-G хочет отдельный «HUD-less» цвет, FSR FG либо рисует Slate дважды
  (`r.FidelityFX.FI.UIMode=0`), либо вычленяет UI сравнением; HUD порта — Canvas, не Slate.
  Возможны артефакты на HUD — не проверено.
* Генерация кадров не меняет шаг симуляции (30 Гц, интерполяция): сгенерированные кадры
  вставляет плагин между выведенными, игра их не видит.

## Проверка с плагином DLSS 8.9.0 (2026-12-03)

Плагин NVIDIA DLSS 4.5 для UE 5.8 (8.9.0, `DLSS` и семейство `Streamline*`) положен локально в
`Plugins/Vendor/`. `SaVendorPlugins` больше не вызывает `EnablePlugins`: на общей среде сборки
установленного движка UBT это запрещает («only supported when using a unique build environment»),
а плагин проекта без `"EnabledByDefault": false` движок включает сам. Пакет без окна
(`-SaGfx=aa:DLAA`, D3D12, 2560×1440, RTX 5070): в логе `vendor plugin variables: r.NGX.DLSS.Enable
r.Streamline.DLSSG.Enable t.Streamline.Reflex.Enable`, `Creating NGX DLSS Feature ...
NGXPerfQuality=DLAA(5)`. Отдельной переменной `r.NGX.DLAA.Enable` в плагине нет: DLAA — это
`r.NGX.DLSS.Enable 1` при 100 % (вход равен выходу), строка в `VendorPlugins` просто пропускается.
Не проверено: картинка и цена DLAA, DLSS-апскейл, генерация кадров (DLSS-G), Reflex в игре.
