# Частицы оружия и почему эффекты не было видно (ошибки 108, 116, 129, 131, 133)

Ветка `agent/fx-visible`. Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`): Ghidra (`sa-exe`),
`tools/exe_disasm.py`. gta-reversed `afbc26d7` (pinned) — только карта имён: `TriggerGunshot`,
`AddBulletImpact`, `AddWood`, `CreateMatFromVec`, `DoWeaponEffect` в нём не разобраны.

Файлы: `Source/SaGameCore/Public/WeaponFx.h`, `Private/WeaponFx.cpp`; `tools/prepare_weapon_fx_oracle.py`,
`tests/weapon_fx_comparison.cpp`, `tests/mutations/weapon_fx.json`, `cmake/WeaponFx.cmake` (одна строка
в `CMakeLists.txt` после VehicleFx). Хост: `SaBootstrapExplosions.cpp` (в конце: `WeaponGunshotFx`,
`WeaponImpactFx`, `WeaponEffectFx`, `StopWeaponEffectFx`), вызовы в `SaBootstrapWeapons.cpp` (выстрел,
попадание) и `SaBootstrapWeaponEffects.cpp` (огнемёт, баллончик, огнетушитель), `SaBootstrapVehicleFx.cpp`
(частота `CSkidmarks::Update`, `-SaFxProbe`). Инструменты: `tools/fx-probe` (FxProbe.asi для оригинала),
`tools/contact_sheet.py` (кадры в одну картинку).

## Почему не было видно

Снимки офскрин в пакете main (`tools/link-package.ps1` + exe ветки, `-SaCaptureBurst`):

- **Следы шин (108).** Частицы колёс шли, следов не было: в логе `32 skidmarks (0 parts)`. При шаге
  60 Гц (`sim-rate`) `CSkidmarks::Update` вызывался каждый шаг, а `RegisterOne` (PreRender) — раз в
  30-кадровый кадр exe. `Update` на промежуточном шаге видел след не зарегистрированным с прошлого
  `Update`, переводил его в угасание, и следующая регистрация начинала новый след без частей; полоса
  из одной точки не рисуется. Исправлено: `Update` тоже раз в кадр exe (`Rate.Tick()`), как в
  `CGame::Process` (и до перехода на 60 Гц).
- **Дым и вспышка выстрела, искры попадания (129).** Не были перенесены: `CWeapon::FireInstantHit`
  не звал `Fx_c::TriggerGunshot`, а вызов `AddBulletImpact` из `DoBulletImpact` хост пропускал.
  Видна была только рамка `gunflash` модели оружия. Перенесено (ниже). Кроме того, хост подавал в
  `DoBulletImpact` освещённость точки попадания (`CColLighting::GetCurrentLighting`) как 0 — пыль и
  дым попадания были бы чёрными; теперь `sa::ColLightingCurrent(lightingB, DNBalance)`.
- **Струя огнемёта и огнетушителя (133).** `CWeapon::DoWeaponEffect` не был перенесён: хост только
  ставил флаг и писал событие в лог. Перенесено.
- **Дым повреждённой машины (116).** Система `overheat_car` создаётся и рисуется (кадр ниже, здоровье
  300 — дым почти чёрный и полупрозрачный, как ближе к возгоранию в оригинале). Дым есть только при
  здоровье от 250 до 650; машина с разбитым стеклом и капотом может иметь здоровье выше 650 — тогда в
  оригинале дыма тоже нет. С оригиналом при том же здоровье не сравнивалось (см. «Не проверено»).
- **Кровь ярче оригинала (131).** Лужа рисовалась без `CShadows::AffectColourWithLighting`; капли —
  без вытягивания по скорости. См. раздел «Кровь».

## Что перенесено (адреса 1.0 US)

| Функция | Адрес | Что взято |
| --- | --- | --- |
| CWeapon::FireInstantHit, блок света и вспышки | 0x740C55..0x740DA7 | целиком, кроме `CPointLights::AddLight` и `AddGunshell` (в лог один раз) |
| Fx_c::TriggerGunshot | 0x4A0DE0 | целиком |
| CMatrix: вектор в пространство матрицы (транспонированный поворот) | 0x59C810 | целиком |
| Fx_c::AddBulletImpact | 0x49F3D0 | целиком (искры — уже перенесённый `Fx_c::AddSparks` 0x49F040) |
| Fx_c::AddWood | 0x49EE10 | целиком |
| Fx_c::CreateMatFromVec | 0x49E950 | целиком (`RwV3dNormalize` ядра, флаги после `RwMatrixUpdate` 0x7F18A0) |
| CWeapon::DoWeaponEffect | 0x73E690 | целиком (в хосте; матрица — ядро) |

Как в exe:

- Свет и `TriggerGunshot` (последний аргумент `FireInstantHit`, «muzzle», у `CWeapon::Fire` 1):
  типы 22–24, 34 (пистолеты, снайперская), 25–27 (дробовики), 28, 29, 32 (УЗИ, MP5, TEC-9) — всегда;
  30, 31, 38 (АК, M4, миниган) — если `ftol((animLoopEnd − animLoopStart) · 900) ≥ 50`, иначе на каждый
  второй выстрел (байт 0xC8A80C: `++`, чётный — да). 33 (винтовка) и прочие — никогда.
- `TriggerGunshot(firer, muzzle, direction, doGunflash)`: камера ближе 25 м (квадрат ≤ 625, порядок
  `(dz² + dx²) + dy²`, NaN — «близко»); у стрелка с матрицей точка переводится в его пространство,
  родитель системы — кадр его клумпа (`m_pRwObject` → frame → LTM); без `m_pRwObject` — выход.
  Без стрелка — матрица `CreateMatFromVec(point, direction)` как скопированный родитель
  (`CopyParentMatrix`). Системы `gunflash` (если `doGunflash`) и `gunsmoke`:
  `CreateFxSystem(name, point, parent, false)` и `PlayAndKill`. `doGunflash` ложно у педа с
  `m_pGunflashObject` (+0x4F8) — у оружия, чья модель имеет рамку `gunflash` (рисует её сам пед).
- `AddBulletImpact(point, normal, surface, amount, lighting)`: `SurfaceInfos_c::GetBulletFx`, камера
  ближе 150 м. 1 — `AddSparks(point, normal, 3, amount, 0, 1, 0.4, 1)` и 2 частицы
  `prt_smokeII_3_expand` (белые, альфа 0.15, размер 0.4, жизнь 0.075; при `amount ≥ 8` — одна с
  двойной альфой) со скоростью `normal`; 2 и 4 — 4 частицы `prt_sand` (цвет 0.81/0.67/0.57, у 4 —
  серый 0.6; альфа 0.15, размер 0.4, жизнь 0.3; при `amount ≥ 8` — 2 с двойной альфой) со скоростью
  `normal · 0.3`; 3 — `AddWood(point, normal, ftol(amount · 0.5), 1)`. У частиц `timeSince = i · 0.05`,
  `rotZ −1`, `lightMult 0.6`.
- `AddWood`: камера ближе 25 м; щепки в `prt_blood` — цвет `rand%10000 · 0.0001 · k + c`
  (r 0.12/0.13, g 0.03/0.12, b 0.03/0.04), размер `·0.3 + 0.7`, скорость `normal · 4 + (r · 4 − 2)`.
- `CreateMatFromVec`: up (+0x10) — нормированное направление, right = (up.y, −up.x, 0) через константы
  0 и −1 (0x858B50, 0x858C1C; без нормировки), at = right × up; флаги после `RwMatrixUpdate` чистые.
  (Первая версия порта взяла 0x858C1C за +1 — оракул поймал знак.)
- `DoWeaponEffect(start, direction)`: система `flamethrower` / `spraycan` / `extinguisher` создаётся,
  если её нет (`CreateFxSystem(name, 0, matrix, false)`, `CopyParentMatrix`, `Play`,
  `SetMustCreatePrts(1)`), иначе `SetMatrix`; затем `SetConstTime(1, 1)`. `CWeapon::Update` (не в
  состоянии стрельбы, перезарядка) и `StopWeaponEffect` (смена оружия) убивают её — в порте
  `Weapon::fxActive`; хост убивает систему, когда флаг снят.

## Хост

- Выстрел игрока (`FirePedWeapon`): после `CWeapon::Fire` с путём instant hit —
  `WeaponGunshotFx(type, info, muzzle, direction)` до `DoBulletImpact`. Родитель систем — матрица
  педа; хост взрывов обновляет её каждый шаг (`FxParent`, как у систем на жертвах взрывов). Наличие
  рамки `gunflash` берётся из модели оружия в руке (`FSaWeaponPart::GunFlash`).
- Попадание: вызов `ImpactFx` из `DoBulletImpact` → `WeaponImpactFx` → `AddBulletImpact` с
  поверхностями педа (`PedSurfaces`), камерой последнего кадра и счётчиком кадров exe; частицы — в
  статические системы `Fx_c`, как частицы машин (`AddVehicleParticle`).
- Струя: `FirePedAreaEffect` после `Fire` — `WeaponEffectFx(effect, start, direction)`;
  `Weapon::fxActive` = система есть (в exe `m_pFxSystem` остаётся пустым, если система вне вида).
  `StepShotInfos` убивает систему, когда `fxActive` снят.

## Не перенесено

В лог один раз:

- `CPointLights::AddLight` вспышки выстрела и `CWeapon::AddGunshell` (`prt_gunshell`);
- `g_fx.AddTyreBurst` простреленной шины (уже было);
- пар при тушении огнетушителем — только событие в логе.

- Путь отрисовки частиц с инфо `SPRITERECT` / `DIR` / `TRAIL` / `FLAT` (`FxEmitterBP_c::Render`,
  0x4A2C40) с тех пор перенесён (ветка `agent/night-lights`, docs/notes/fx.ru.md, раздел «Отрисовка
  вдоль направления»): капли крови, искры (`prt_spark*`, `TRAIL`), струи с `DIR` (`water_hydrant`,
  `water_fountain`, `tank_fire`, `gunflash`, `shootlight` …) и плоские брызги (`FLAT`) больше не
  круглые. Из инфо отрисовки не исполняется только `ANIMTEX` — он есть лишь у `prt_splash` (смена
  `splash_up1` → `splash_up2`), который в порте никто не создаёт.

Без лога: `TriggerGunshot` без стрелка (скрипты, `ObjectCommands`) в хосте не вызывается — ядро его
умеет; `TriggerBulletSplash` попадания в воду; выстрелы ИИ и из машин (их `FireInstantHit` не идёт
через этот путь хоста).

## Кровь (131)

`-SaFxProbe=blood,2490,-1666,13.6,0,0,1,8,1.0,10` в порте и `tools/fx-probe` (FxProbe.asi,
`fx_probe.txt`: `blood 2490 -1666 13.6 0 0 1 8 1.0 10`) в чистом оригинале зовут `Fx_c::AddBlood` в
одной точке раз в 10 кадров; кадры с одной камеры (2486.5, −1666, 14.6 → 2490, −1666, 13.5; 12:00,
погода 0) — `-SaCaptureEye/LookAt` и `capture_original.ps1` с FrameCapture.asi (ветка visual-bugs-99).

Замер (медиана красных пикселей, 1280×720):

| | оригинал | порт до | порт после |
| --- | --- | --- | --- |
| лужа | (106, 0, 0) | (166, 0, 0) | (133, 0, 0) |
| асфальт рядом (для масштаба) | (154, 131, 101) | (174, 148, 116) | — |

- Лужа: перенесён `CShadows::AffectColourWithLighting` (0x707850, `Blood.h`): цвет × min((1 − dn) ·
  0.6 + 0.4, (day/30 · (1 − dn) + night/30 · dn) · 0.7 + 0.3) по байту `CColLighting` земли под центром
  пятна (хост берёт его из того же вертикального луча, что и высоту земли). Остаток (133 против 106,
  ×1.25) — того же порядка, что разница яркости самого асфальта в кадрах (×1.13), и байт освещённости
  земли под центром вместо байтов полигонов, на которые легла тень (`CastShadowSectorList`).
- Капли: в оригинале — короткие штрихи вдоль скорости, в порте — круглые пятна крупнее. У `prt_blood`
  инфо отрисовки `SPRITERECT` и `DIR` (частица вытянута по направлению движения); путь
  `FxEmitterBP_c::Render` с ними тогда не был перенесён, и частица рисовалась квадратом. Теперь
  перенесён (docs/notes/fx.ru.md, «Отрисовка вдоль направления»), капли — штрихи вдоль полёта, как
  в оригинале.

## Проверено

- Оракул `tools/prepare_weapon_fx_oracle.py` (`weapon_fx_executable_comparison`, CMake
  `-DSA_WEAPON_FX_EXE=<gta_sa.exe>`, `surface.dat` / `surfinfo.dat` из `content/data` рядом с exe
  читает загрузчик самого exe): настоящие `AddBulletImpact` (с `GetBulletFx`, `AddSparks`, `AddWood`),
  `AddWood`, `TriggerGunshot` (на стрелке и без него, с `CMatrix`-умножением, `CreateMatFromVec`),
  `CreateMatFromVec` с настоящим модулем векторов RenderWare (таблицы корней строит его open
  0x7EDE90) и блок `FireInstantHit` 0x740C55..0x740CFC/0x740E3A. Сравниваются побитово все частицы с
  аргументами, все `rand`, вызовы систем с родителем и матрицей, решение о свете и счётчик. Прогон:
  Плюс `CShadows::AffectColourWithLighting` (0x707850) — цвет пятен крови. Прогон:
  **18000 случаев (по 3000 каждого вида) — 0 расхождений**.
- Поломки (`tools/mutation_check.py`): `tests/mutations/weapon_fx.json` — **20 из 20** замечены,
  `tests/mutations/shadow_lighting.json` — **4 из 4**.
- Unreal `SaUnreal Win64 Development` собирается (`tools/build_branch.ps1`).
- Офскрин (пакет main + exe ветки, `tools/link-package.ps1`, кадры в папке заметок сессии):
  - M4 сбоку: до — только рамка `gunflash` модели; после — дым `gunsmoke` у ствола на каждом
    выстреле (`FX: gunsmoke at … (on an entity): played`, 139 за прогон).
  - Огнемёт и огнетушитель сбоку: струя видна; система создаётся один раз за очередь (до правки
    частоты `CWeapon::Update` она пересоздавалась каждым выстрелом — 500 раз за прогон).
  - Занос: до — `32 skidmarks (0 parts)`, полос нет; после — `10 skidmarks (68 parts)`, тёмные дуги на
    асфальте Grove Street видны сверху.
  - Повреждённая машина (здоровье 300 и 500): дым над капотом виден.
  - Кровь: сравнение с оригиналом выше.
- Сценарии `gun-fx`, `flamethrower`, `extinguisher`, `vehicle-fx-skid`, `vehicle-fx-damaged`,
  `bloody-footprints` на этом пакете — результат в отчёте сессии.

Не проверено: дым, искры и струи с оригиналом не сравнивались (только кровь); попадание пули в металл
и дерево глазами не смотрелось (в кадрах пули уходили в землю, частицы `prt_sand` / `prt_spark` были
созданы); живой ввод мышью; ночь (`DNBalance` пятна и частиц); полный `ctest` и упаковка — у
координатора.
- `weapon_fx_comparison` без аргументов — проверки без данных.

Повтор:

```powershell
cmake -S . -B build/headless -G "Visual Studio 17 2022" -A x64 "-DSA_WEAPON_FX_EXE=%SA_GAME_DIR%/gta_sa.exe"
cmake --build build/headless --config Release --target weapon_fx_comparison
build/headless/Release/weapon_fx_comparison.exe build/headless/weapon_fx_oracle/fixture.txt "%SA_GAME_DIR%/content/data"
python tools/mutation_check.py tests/mutations/weapon_fx.json --build-dir build/headless --target weapon_fx_comparison -- build/headless/Release/weapon_fx_comparison.exe build/headless/weapon_fx_oracle/fixture.txt "%SA_GAME_DIR%/content/data"
```
