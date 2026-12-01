# Дополнительные детали машины (extra1..extra6), ошибка 54

Жалоба: у фургона с рекламой (Mule, Yankee и т. п.) «раскраска меняется каждую миллисекунду».

Причина: у таких моделей реклама на бортах — это не remap-текстуры (`#`-текстур в конвертированных
`vehicles/*.glb` нет вовсе), а **дополнительные детали** — атомики `extra1`…`extra6` (у Mule
`extra1`…`extra4`, четыре рекламных борта в одном месте). Порт рисовал все сразу: совпадающие
плоскости дрались в буфере глубины, и картинка мигала каждый кадр. В exe
`CVehicleModelInfo::PreprocessHierarchy` вынимает эти атомики из клампа модели, а
`CVehicleModelInfo::CreateInstance` один раз при создании машины выбирает не больше двух из них и
клонирует в кламп только их.

## Как это устроено в exe (1.0 US)

| Функция | Адрес | Что делает |
|---|---|---|
| `CVehicleModelInfo::PreprocessHierarchy` | 0x4C8E60 | идёт по таблице кадров типа машины (`ms_vehicleDescs`, 0x8A7740; в ней `extra1`…`extra6` по порядку, флаги 0x601), находит кадр по имени, вынимает его атомик из клампа и дописывает в `m_apExtras[m_nNumExtras++]` (+0x2F4, +0x30C структуры) |
| `CVehicleModelInfo::CreateInstance` | 0x4C9680 | без деталей — `ms_compsUsed` = (−1, −1) и `rand()` не трогается; иначе `ChooseComponent`, затем `ChooseSecondComponent`; выбранный атомик клонируется на кадр шасси (тип машины < 5, 9, 10) или корня (прицеп) с матрицей своего кадра; выбор пишется в `ms_compsUsed` (0xB4E478) |
| `CVehicleModelInfo::ChooseComponent` | 0x4C8040 | `ms_compsToUse[0]` (0x8A6458), если он не −2 (и сброс в −2); иначе правило A (биты 12–15 `m_nCompRules`, +0x54), если оно есть и действует; иначе в двух случаях из трёх (`(rand() & 0xFFFF) / 32768 · 3 < 2`) — случайная деталь, не названная правилами |
| `CVehicleModelInfo::ChooseSecondComponent` | 0x4C8120 | `ms_compsToUse[1]`; иначе правило B (биты 28–31); иначе, если правило A есть и действует, `GetRandomNumberInRange(0, 3) < 2` — случайная свободная деталь; иначе −1 |
| `::ChooseComponent(rule, comps)` | 0x4C7FB0 | правила 1 и 2 — один из полубайтов `comps` (`GetRandomNumberInRange(0, CountCompsInRule)`), 3 — то же или −1 (`(−1, n)`), 4 — `GetRandomNumberInRange(0, 5)` |
| `GetListOfComponentsNotUsedByRules` | 0x4C7E50 | детали `0…m_nNumExtras−1` без названных действующими правилами; правило A = 4 — пустой список |
| `IsValidCompRule`, `CountCompsInRule` | 0x4C7E10, 0x4C7F80 | правило 2 действует, только если старая или новая погода — 8 или 16 (дождь); счёт полубайтов ≠ 0xF |
| `CGeneral::GetRandomNumberInRange(int, int)` | 0x407180 | `(rand() & 0xFFFF) · (1/32768) · (b − a)`, отсечение к нулю, `+ a` |

Особенности exe, сохранённые в порте:

- полубайт `0xF` внутри правила тоже может быть выбран (например, `0x3FF` с правилом 1: счёт 1,
  выбирается полубайт 0 = 15) — номер 15 указывает на пустой слот, ничего не рисуется;
- правило 4 выбирает 0…4 независимо от числа деталей модели; слот за `m_nNumExtras` пуст;
- `ms_compsToUse` расходуется только при наличии деталей у модели.

## Что перенесено

- Ядро: `Source/SaGameCore/Public/VehicleComponents.h`, `Private/VehicleComponents.cpp` —
  `IsValidCompRule`, `CountCompsInRule`, `ChooseComponentOfRule`, `GetListOfComponentsNotUsedByRules`,
  `ChooseComponent`, `ChooseSecondComponent`, выбор `CreateInstance` (`ChooseVehicleComponents`) и
  номер слота `m_apExtras` (`VehicleExtraSlot`).
- Хост:
  - `SaLoadVehicleModel` собирает `m_nCompRules` из `extraRules` корня так же, как Resource System
    собирает их обратно в столбец comprules `vehicles.ide` (`registry/vehicle_ide_line.cpp`: правило
    `n+1`, детали — полубайты по порядку, остальные 0xF); каждый узел `role: extra` становится своим
    кадром `ESaVehicleFrameKind::Extra` со слотом в `m_apExtras`; `NumExtras` — число таких деталей;
  - `ASaVehicle::Spawn` один раз выбирает детали (`Components`) и пишет их в лог; `BuildMeshes` не
    создаёт меши невыбранных деталей; деталь стоит там, где её поставила модель. Это совпадает с
    exe: в данных у всех 54 моделей с деталями родитель детали — шасси (автомобили, мотоциклы,
    монстр-траки: тип < 5, 9, 10) или корень (прицепы и лодки), то есть ровно тот кадр, к которому
    `CreateInstance` цепляет клон с её локальной матрицей;
  - погода для правила 2 (`ASaVehicle::ComponentWeather`) обновляется игровым режимом после
    `CWeather::Init` и каждого `CWeather::Update`.

## Отклонения и что не перенесено

- `rand()` exe — одна глобальная последовательность CRT; выбор деталей в хосте тянет числа из своей
  последовательности `sa::CrtRandom` (как и другие подсистемы хоста). Сам расчёт по числу — как в exe.
- `ms_compsToUse` выставляет скриптовая команда выбора деталей; она не перенесена, значение всегда −2.
- Порядок полубайтов внутри правила восстанавливается из `extraRules` конвертера: если в исходном
  comprules полубайт 0xF стоял между деталями, конвертер его потерял (Resource System собирает так же).
- Remap-текстуры (`CVehicleModelInfo::GetNumRemaps`, `CVehicle::m_nRemapTxd`, покрасочные работы) в
  данных конвертера отсутствуют и не перенесены; к этой ошибке они не относятся.

## Проверено

- Оракул `tools/prepare_vehicle_components_oracle.py` (`-DSA_VEHICLE_COMPONENTS_EXE=<gta_sa.exe>`):
  оригинальные `ChooseComponent`, `ChooseSecondComponent`, `GetListOfComponentsNotUsedByRules` в
  Unicorn на 20 000 случаев (правила, число деталей, погода, `ms_compsToUse`, 8 значений `rand()`);
  сравниваются оба выбора, `ms_compsToUse` после, число вызовов `rand()` и список свободных деталей:
  0 расхождений. Мутации (`tests/mutations/vehicle_components.json`, `tools/mutation_check.py`):
  10 из 10 пойманы.
- `vehicle_components_comparison` без аргумента — поведенческие проверки (Mule: одна деталь или ни
  одной, все варианты встречаются; без деталей — ничего и без `rand()`; правило 2; слоты).
- Сценарий `vehicle-extras` (`-SaVehicleExtrasLog`: какие детали машина рисует в каждом кадре), сборка
  ветки вне экрана: Mule выбрал деталь 2 из 4 (`comprules 00000000`), за 20 с во всех 11 787
  нарисованных кадрах — одна и та же `extra3`; до исправления рисовались все четыре.
- Не проверено: картинка в игре (глазами), правила 1–4 на других моделях в игре, погода для правила 2.
