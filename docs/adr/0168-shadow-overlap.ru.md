# ADR 0168: Наложение теней машин и педов: тень педа не ложится на машину; «Одна тень» вместо двойного затемнения

- **Статус:** предложено
- **Дата:** 2026-12-02
- **Группа:** отклонение от exe (опция «Overlapping shadows: Single»); перенос на машины — совпадает с exe

## Контекст

Баг 248 (эпик): тени машин и CJ некрасиво накладываются. Что делает `gta_sa.exe` 1.0 US (sa-exe):

- `CShadows::RenderStoredShadows` (0x70A960) рисует все сохранённые тени (блобы `shad_ped`,
  real-time тень CJ) пачками по (тип, текстура): z-тест вкл., z-запись выкл., туман выкл., без
  стенсиля (состояния 8=0, 6=1, 0xC=1, 0xE=0, 2=3, 0x14=1, 0x1E=0, 9=2). Смешивание — по типу
  (`SetRenderModeForShadowType` 0x707460): блоб srcalpha/invsrcalpha, real-time `ZERO/INVSRCCOLOR`.
  Перекрытия двух сохранённых теней затемняются дважды: ни стенсиля, ни max.
- Тень кладётся только на списки зданий секторов: `CastShadowSectorList` (0x70A470) и
  `CastRealTimeShadowSectorList` (0x70A7E0) обходят `CWorld::ms_aSectors[i].m_buildings`
  (0xB7D0B8 + индекс·8). На машины, педов и объекты тень педа не ложится.
- `CStencilShadows::RenderStencilShadows` (0x7113B0) потом затемняет экран там, где стенсиль ≥ 1,
  независимо от того, что там уже нарисовано. Тень CJ внутри тени машины затемняется дважды.

Порт: проектор тени педа затемнял всё в своём объёме, кроме педов (custom stencil 1), т. е. и
кузов машины — силуэт CJ растягивался по капоту и крыше. Этого в exe нет. Двойное затемнение в
перекрытии — как в exe.

## Решение

1. Как в exe: машины, до которых дотягивается видимая коробка тени педа (сфера коллизии + 1 м
   против сферы коробки), пишут custom stencil 1 (`ASaVehicle::SetPedShadowStencil`), материалы
   тени их пропускают. Пометка снимается, когда коробки нет: лишнего прохода custom depth у
   дальних машин нет.
2. Отклонение, опция `shadowstack` (Quality, «Overlapping shadows»): по умолчанию **Single** —
   проход стенсил-теней перед сбросом стенсиля пишет белое в маску (G8, размер сцены, тест
   стенсиля ≥ 1), прямоугольник вида копируется в `UTextureRenderTarget2D` размера вьюпорта
   (внешний доступ RDG, SRV). Материалы теней педов читают маску в своём пикселе: внутри объёма
   real-time тень умножает на `min(1, f / s)`, блоб берёт альфу `max(0, 1 − (1 − a) / s)`, где
   `s = 1 − alpha/255` — множитель стенсил-тени. Итог — затемнение более тёмной из двух.
   **Original** (`-SaShadowsStack`) — двойное затемнение exe.

## Отвергнутые варианты

- Писать бит в custom stencil из прохода стенсил-теней — при `r.DBuffer=False` custom depth
  рисуется после base pass, в `PostRenderBasePassDeferred` его ещё нет.
- Оставлять бит в стенсиле сцены — его биты читает отложенное освещение движка.
- Вторая цель (MRT) в проходе затемнения — `FSimpleElementPS` пишет только `SV_Target0`; свой
  шейдер ради этого не нужен, отдельный полноэкранный проход дешевле в коде.
- Помечать все машины в custom stencil постоянно — проход custom depth по всем частям всех машин.

## Измеренный результат

Не измерено: собрана только цель игры; кадров порта и оригинала нет. Перекрытие в оригинале
следует из кода (0x70A960, 0x7113B0); кадр оригинала попрошен у координатора
(`docs/notes/ped-shadows.ru.md`, «Баг 248»).

## Как вернуть поведение exe / выключить

- Двойное затемнение: `-SaShadowsStack` или в меню графики «Overlapping shadows: Original»
  (режим Original выбирает его сам).
- Пометка машин — поведение exe, ключа нет.

## Где код

- `Source/SaUnreal/Private/SaBootstrapPedShadows.cpp` (`MarkCarsUnderPedShadows`, параметры
  `ShadowStackMask`/`StencilShade`), `Source/SaUnreal/Private/SaVehicle.cpp`
  (`SetPedShadowStencil`), `Source/SaUnreal/Private/SaBootstrapStencilShadows.cpp` (маска,
  `StencilShadowStackMask`), `Source/SaGameCore/Private/GraphicsSettingsCatalog.cpp`
  (`shadowstack`), `tools/ue_ped_shadow_materials.py`.
- Заметки: `docs/notes/ped-shadows.ru.md`, `docs/notes/stencil-shadows.ru.md`.
