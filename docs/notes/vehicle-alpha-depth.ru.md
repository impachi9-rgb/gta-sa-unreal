# Глубина у альфа-материалов машин (баг 34: шины BMX наизнанку)

## Причина
- Шина BMX (и bike/mtbike) — секция материала `bmxwheel`: alphaMode BLEND, текстура DXT1 с одним
  битом альфы, альфа цвета 255.
- Хост рисовал все BLEND-секции машин через `M_GtaCarVertex_Alpha`, translucent: глубина не
  пишется, треугольники внутри меша не сортируются. После `claude/wheel-fade-31deee` материал
  двусторонний, поэтому внутренние грани шины, идущие позже в индексах, рисуются поверх
  внешних — обе шины наизнанку. До этого был виден только задний обод: вероятно, у него
  обратный обход. Не проверялось: при отрисовке без отсечения порядок обхода неважен.
- exe: `CVehicle::SetupRender` 0x6D64F0 — `CULLMODE = NONE` (двусторонность верна).
  `CRenderer::RenderOneNonRoad` 0x553260, `CVisibilityPlugins::RenderAlphaAtomics` 0x733E90,
  `RenderAtomicWithAlpha` 0x732480, `CCustomCarEnvMapPipeline::CustomPipeRenderCB` 0x5D9900
  запись глубины не выключают. `CRenderer::RenderEverythingBarRoads` 0x553AA0 вне интерьеров
  (`CGame::currArea` 0xB72914 == 0) ставит `ALPHATESTFUNCTIONREF = 140`.

## Исправление
- Загрузчик: `FSaVehicleMaterial::BinaryAlpha` — BLEND, `textureHints.baseColor.rasterFormat ==
  DXT1` и альфа цвета 255. Для такой альфы смешивание с записью глубины и есть alpha test.
- Хост (`SaVehicle.cpp`, `Parent`): такие материалы получают `M_GtaCarVertex_AlphaTest`, а без
  него `M_GtaWorld_AlphaTest` (освещение — ambient мира) и предупреждение в логе. Остальные
  BLEND (стёкла, частичная альфа) остаются translucent.
- `tools/ue_car_vertex_material.py` создаёт `M_GtaCarVertex_AlphaTest`: граф альфа-материала,
  Masked, порог 140/255, alpha to coverage (как `M_GtaWorld_AlphaTest`), двусторонний.
  **Скрипт должен запустить координатор** в основном checkout, затем полный package (`-Full`).

## Отклонения и открытые вопросы
- Тексели на краях после билинейной фильтрации с альфой ≥ 140: exe смешивает, здесь при MSAA —
  покрытие примерно на альфу, без MSAA — непрозрачно.
- У 307 стеклянных материалов машин альфа 128 < 140, но в оригинале стёкла видны: для машин
  порог 140, видимо, не действует или функция теста другая. Поэтому порог для стёкол не
  применяется, они остаются translucent без записи глубины — расхождение с exe, не выяснено.

## Проверка
- Офскрин, сборка package-poles с exe этой ветки, `-SaVehicle=bmx -SaDrive -SaPedSideCamera=2.5`:
  `bmx-before.png` — внутренние грани шин поверх боковин; `bmx-after.png` (материал ещё не
  скукан, работал запасной `M_GtaWorld_AlphaTest`) — боковины спереди, шины не вывернуты, но
  темнее из-за освещения мира. Снимки в `build/package-poles/Windows/SaUnreal/Saved/Screenshots`
  worktree, в Git их нет.
- Не проверено: вид с `M_GtaCarVertex_AlphaTest` (нужен запуск скрипта и cook), другие машины, где
  материал попадает под BinaryAlpha, сравнение с кадром оригинала.
