# Mip-цепочки всех рисуемых текстур

Баг 32 и ADR 0031 дали Unreal-мипы текстурам мира (`/Game/WorldProbe`, `/Game/CoordinateProbe`).
Владелец заметил «лесенки» и рябь с SMAA и FXAA (TSR и TAA прячут её временным сглаживанием).
В оригинале то же лечится плагином `sa-modding-hub` («Rebuild mips»: цепочка заново из верхнего
уровня). Эта заметка — про остальные текстуры: импортированные вне мира и созданные в рантайме.

## Это не порт exe

Игра сэмплирует то, что лежит в TXD; у большинства текстур там один уровень
(`tools/txd_mip_report.py`), фильтр анизотропный при высоком качестве эффектов
(`RwTextureGtaStreamRead` 0x730F79, `RwD3D9SetTexture` 0x7FDE70, см. ADR 0031). Полные цепочки —
то же отклонение, что ADR 0031 (и ADR 0036 для альфа-теста): от данных, а не от кода exe.

## Где текстуры без цепочки

Импортированные (отчёт `tools/ue_world_texture_report.py`, теперь по корням, `per_root`):

| Корень | Что | До |
| --- | --- | --- |
| `/Game/WorldProbe`, `/Game/CoordinateProbe` | мир | цепочки с ADR 0031 |
| `/Game/Peds` | 352 текстуры педов | импорт без мипов (`TMGS_NoMipmaps`) |
| `/Game/ResourceProbe` | 3 текстуры пробы | как импортировано |
| `/Game/World` | только HLOD-меши, текстур нет | — |
| `/Game/SaMaterials` | материалы, импортированных текстур нет | — |

Рантайм (`UTexture2D::CreateTransient`, статический отчёт `tools/runtime_texture_report.py`,
живые счётчики — консольная команда `sa.RuntimeTextureMips`):

| Источник (`Options.Source`) | Файл | Альфа-тест |
| --- | --- | --- |
| `Vehicle` — текстуры моделей машин (декодируются из PNG/glb в рантайме, `SaVehicle.cpp`) | SaVehicle.cpp | 140 у однобитной альфы (M_GtaCarVertex_AlphaTest) |
| `VehicleDirt`, `VehicleEnv`, `VehiclePlates`, `VehicleLights` | SaVehicle.cpp | — |
| `Clothes` — одежда CJ (пересобранный словарь игрока) | SaBootstrapGameMode.cpp | — |
| `Cutscene` — модели катсцен | SaCutscene.cpp | — |
| `Weapons` — модели оружия в руках | SaBootstrapWeapons.cpp | 20 (RenderWeaponPedsForPC) |
| `WeaponEffects`, `Pickups`, `ScriptObjects`, `BreakObjects`, `Markers` | одноимённые | — |
| `Water` — текстуры воды (уже анизотропные, но одноуровневые) | SaBootstrapWater.cpp | — |
| `Plants` — txgrass процедурной травы | SaBootstrapWeatherFx.cpp | — (материал полупрозрачный) |

Остаются одноуровневыми (2D или не минифицируются в мире): HUD и шрифты (`SaInterface.cpp`,
иконки и прицелы оружия `WeaponHud`), заливки 1x1, текстуры данных погоды, небо, короны,
сглаженные half-float спрайты бага 184 (`SaTextureDeband.cpp`), спрайт `white` частиц.

## Что сделано

- Ядро: `Source/SaGameCore/Public/TextureMips.h` — фильтр «Rebuild mips» плагина sa-modding-hub
  (`transform.GenerateMipChain`, `ResizeLinearPremultiplied`, `PreserveAlphaCoverage`): бокс 2x2
  (нечётный размер раздаёт последнюю строку/столбец, ни один тексель не теряется), цвет sRGB в
  линейном свете с весом альфы (прозрачные тексели не подмешивают свой цвет), альфа — среднее; с
  порогом альфа-теста каждый уровень масштабирует альфу до покрытия уровня 0 (наименьший масштаб в
  [0, 8], где он достижим), см. ADR 0036. Отличие от плагина: плагин берёт середину отрезка поиска,
  здесь — наименьший масштаб, дающий покрытие не меньше цели (тонкая линия не пропадает). Тест
  `tests/texture_mips_behavior.cpp` (5 из 5 намеренных поломок пойманы: без sRGB, без
  премультипликации, потеря нечётного столбца, без масштаба покрытия, нижний конец поиска).
- Хост: `SaRuntimeTexture.h` — один путь создания: цепочка, `TF_Default` + `TEXTUREGROUP_World`
  (анизотропия `r.MaxAnisotropy` из меню, линейно между уровнями), `NeverStream`. HUD-спрайты
  передают `bMips = false`.
- Импорт: `tools/ue_world_texture_mips.py` обходит все корни (`-SaMipRoots=` для части), тот же
  тег `SaTxdMipmaps=false` и режим `-SaWorldMips=source` для отката.
- Измерение: `-SaCaptureEyeStep=dx,dy,dz` сдвигает камеру бёрста на шаг за кадр (медленный
  проезд), `tools/frame_flicker.py` считает «мигающие» пиксели.

## Отклонения и выключатели

- `-SaRuntimeMips=off` — рантайм-текстуры снова одноуровневые с прежним фильтром.
- `tools/ue_world_texture_mips.py -SaWorldMips=source` — импортированные снова одноуровневые.

## Что проверено и что нет

Результаты — в конце заметки (раздел «Измерения»).
