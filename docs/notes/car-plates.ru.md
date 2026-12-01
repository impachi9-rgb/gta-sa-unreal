# Номерные знаки машин (баг 292)

Источник истины — gta_sa.exe 1.0 US. Ядро: `Source/SaGameCore/Public/CarPlates.h`,
`Private/CarPlates.cpp` (`sa::carplates`); хост: `Source/SaUnreal/Private/SaVehicle.cpp`
(`ReadPlateRasters`, `ModelPlates`, ветка материалов в `BuildMeshes`), уровень —
`SaBootstrapTraffic.cpp` (`ASaVehicle::SetPlateLevel`). Оракул:
`tools/prepare_car_plates_oracle.py` → `tests/car_plates_comparison.cpp` (тесты
`car_plates_behavior`, `car_plates_executable_comparison`, включается `SA_POPULATION_EXE`).

## Адреса

- `CCustomCarPlateMgr::Initialise` 0x6FD500: из `vehicle.txd` берутся `platecharset` (фильтр
  nearest) и `plateback1..3` (+0x50 = 2 — linear, +0x51 = 0x33 — clamp по u и v).
  `plateback1` — Сан-Фиерро, `plateback2` — Лас-Вентурас, `plateback3` — Лос-Сантос.
- `CVehicleModelInfo::SetCarCustomPlate` 0x4C9450 (вызывается из `SetClump` 0x4C95C0, то есть при
  каждой загрузке модели): дизайн 0xFF, текст `GeneratePlateText(buf, 8)` 0x6FD5B0, затем
  `SetupClump` 0x6FE0F0 → `MaterialSetCarplateTextureCB` 0x6FE060: материал с текстурой
  `carplate` (stricmp) получает новую текстуру номера, `carpback` — задник по дизайну.
- `GeneratePlateText`: буква = `'A' - ftol((rand() & 0xFFFF) * 1/32768 * -23)` (A..W), цифра — то
  же с -9 (0..8); шаблон «AB12 3CD».
- `GetCharacterPositionInCharSet` 0x6FD7C0: A..Z по четыре в ряд, затем 0..9 (от (2,6) до (3,8)),
  строчные как прописные, всё прочее (и пробел) — пустая клетка (0,9).
- `CreatePlateTexture` 0x6FDEA0: растр 64×16×32, `RenderLicenseplateTextToRaster` 0x6FDD70 копирует
  клетки 8×16 платсета пиксель в пиксель, фильтр текстуры nearest (+0x50 = 1).
- Дизайн 0xFF (`CreatePlateTexture`, `SetupMaterialPlatebackTexture` 0x6FDE50) по
  `CGame::currLevel` (0xC81314): 1 → 2 (`plateback3`, ЛС), 3 и 4 → 1 (`plateback2`, ЛВ), иначе → 0
  (`plateback1`, СФ).
- `CVehicle::CustomCarPlate_TextureCreate` 0x6D10E0 (из `SetModelIndex`): своя текстура у
  отдельной машины только при заданном тексте (`CLinkedUpgradeList::GetCustomCarPlateText`:
  скрипт `CUSTOM_PLATE_FOR_NEXT_CAR`, особые номера генераторов), иначе машина берёт текстуру
  модели.

## Что перенесено

- Текст, таблица символов, рисование номера, выбор задника — в ядре, оракул сверяет всё бит в бит.
- Хост: при первом использовании модели (первая машина модели за прогон) — текст и дизайн по
  текущему уровню; материалы `carplate` получают текстуру 64×16 (nearest), `carpback` — задник
  (bilinear, clamp). Номер модели один на все её машины и на весь прогон: хост не выгружает модели
  машин (в exe номер новый при каждой повторной загрузке модели).

## Не перенесено

- Номера, заданные скриптом и генераторами машин (`CUSTOM_PLATE_FOR_NEXT_CAR` 0x0811,
  `CSpecialPlateHandler`), и `CustomCarPlate_BeforeRenderingStart` (подмена материала на время
  рисования машины со своим номером). Пока у всех машин модели — номер модели.
- Палитры `numplate.dat` в exe 1.0 PC не используются (`RenderLicenseplateTextToRaster` не
  читает свой аргумент палитры) — переносить нечего.
- Обновление `SetupClumpAfterVehicleUpgrade` после тюнинга (`carplate` на деталях апгрейда).

## Отклонения

- `rand()` номеров — своя последовательность CRT (`PlateRandom`), как у грязи и дополнительных
  деталей: в порту нет общего `rand()` между системами.
- Номер держится весь прогон для имени модели (см. выше), а не до выгрузки модели.

## Проверки

- Оракул: 684 строки (256 символов, 400 текстов с состоянием `rand()`, 28 выборов задника),
  0 расхождений. Поломки: масштаб букв −23→−24, цифр −9→−10, ряд символа, граница уровня 4→5,
  буква вместо цифры — поймано 5 из 5.
- Сборка Unreal (`SaUnreal Win64 Development`) прошла; кадры порта до/после (admiral в Гроув-стрит,
  `capture_view.ps1`): `build\original-frames\292-plates\` главного чекаута. После — номер
  «DI26 0AK» на заднем номере, лог `Vehicle admiral: number plate DI26 0AK, plate back 1`.
- Найдено на кадре: машина игрока из `-SaVehicle` создаётся до первого кадра, когда хост ещё не
  сообщил уровень (`SetPlateLevel` зовёт обновление трафика), поэтому её задник — Сан-Фиерро
  даже в Лос-Сантосе. Машины трафика получают уровень. Не исправлено.
- Не проверено: кадр оригинала, машины трафика на кадре, задник `carpback` (на admiral его нет).
