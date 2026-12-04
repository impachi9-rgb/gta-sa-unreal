# Общие функции: строки, полуплоскость и raster

Issue #236. Источник: Almamu/gtasa-pc-matching,
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8` (GPL-3.0),
`src/Game/Renderer/font.cpp`, `Renderer/occlusion.cpp`, `Core/Pad.cpp`,
`Clothes/ClothesBuilder.cpp`. Поведение проверено на gta_sa.exe 1.0 US
с SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

## Перенесено

- `0x541330 LittleTest`: увеличение uint32-счётчика с переполнением. В нашем
  EXE вход переходит в перенесённое тело `0x409B56`, изменяющее `0xB73708`;
  oracle выполняет этот переход. Ядро принимает счётчик явно.
- `0x7186E0 MakeUpperCase(dest, src)` и `0x718710 MakeUpperCase(text)`:
  только ASCII `a..z`; остальные байты сохраняются. Копирование идёт вперёд,
  записывает NUL и возвращает исходный dest. Проверены одинаковые буферы и
  перекрытие с dest перед src. Перекрытие с dest после src может уничтожить
  терминатор; такой вход не включён в проверенный контракт.
- `0x71E050 IsPointInsideLine`: вычитания, произведения и разность округляются
  с 24-битной мантиссой x87, сохраняя расширенный диапазон экспоненты через
  существующий `pedphys::Round24`. Равенство и неупорядоченное сравнение
  (NaN) принимаются: результат `!(side < radius)`.
- `0x5A4150 WriteRaster`: CreateImage → AllocatePixels → SetFromRaster →
  WritePng → DestroyImage. На всех стадиях используется первоначальный image,
  промежуточные возвращаемые значения игнорируются, включая ошибки и null.
  Ядро передаёт размеры, raster handle и имя файла через `RasterWriter`.
  Это существующий подход явных сервисов/handles (ADR 0202), без нового ADR.

Ранее перенесённые `0x71DA00`, `0x71DAB0 CalcScreenCoors` и
`0x71DB80 DoesInfiniteLineTouchScreen` остаются в Occlusion без изменений.

## Потребители и границы

Общее ASCII-преобразование использует `Font.cpp::TokenFor` (исключение для
строчной `l` сохранено). Проверку линии вызывает
`ActiveOccluder::IsPointWithinOcclusionArea`. Production host системы Occlusion
находится в `Source/SaUnreal/Private/SaBootstrapOcclusion.cpp`, вход —
`SaBootstrapGameMode.cpp::PrepareOcclusion`.

Новые строковые overloads, LittleTest и RasterWriter не имеют нового
production host-вызова. Запись PNG, RenderWare allocation и pixel conversion
не реализованы этим PR: oracle заменяет только эти внешние сервисы и сверяет
порядок вызовов, аргументы и идентичность handles. Это завершение core-функций,
а не новая проверенная игровая механика. Unreal не собирался и не запускался.

## Проверка

`tools/prepare_common_helpers_oracle.py` и
`tests/common_helpers_comparison.cpp` используют общий ExeOracle/OracleFixture:
37 счётчиков, 768 строковых случаев (все 256 байтов, NUL, перекрытия),
512 проверок линии (границы, NaN, Inf, signed zero) и 32 raster trace.
Всего 1349 случаев, 0 расхождений.

`tools/common_helpers_mutations.json`: пойманы 4/4 ошибки — пропуск ASCII folding,
пропуск NUL, отклонение unordered-сравнения и подмена image результатом allocation.
Полная headless-проверка и её пропуски приводятся в PR; content-dependent и
engine-проверки не заменяются этим oracle. Отклонений от измеренного поведения
пяти функций нет.
