# Дополнительные операции TagManager (#82)

## Источники и перенос

Первым прочитан `Almamu/gtasa-pc-matching`, ревизия
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`, `src/Game/Control/tag.cpp`.
Адреса перегруженных SetAlpha/GetAlpha уточнены по инструкциям собственного
EXE 1.0 US. Дополнительно прочитан `gta-reversed/gta-reversed`, ревизия
`7beed6d04dc4a113dcce06e096c1d432882896de`, `source/game_sa/TagManager.cpp`.
Существующий TagManager и его список используются повторно; старый oracle
и методы покраски/сохранения не заменены.

| EXE | Дополнение ядра |
| --- | --- |
| `0x49CC60 ShutdownForRestart` | Очистка descriptor alpha и numTagged, без удаления тегов и сброса atomic alpha |
| `0x49CCB0 FindTagDesc` | Обратный поиск по hostId, последнее совпадение, -1 при отсутствии |
| `0x49CCE0 IsTag` | IsTagModel: rwType == 1, `(flags & 0x7800) == 0x3000`, не disabled |
| `0x49CD30 SetAlpha(RpAtomic)` | Byte alpha заменяет полный 16-bit user value |
| `0x49CD40 GetAlpha(RpAtomic)` | Младший byte user value |
| `0x49CDA0 GetPercentageTagged` | Cached numTagged, x87 PC=24, unsigned correction, _ftol low dword |
| `0x49CE10 SetupAtomic` | Pipeline материала 1, geometry flag OR 0x40, atomic alpha 0 |
| `0x49CEA0 GetTagPos` | Ссылка на живую позицию сущности через обязательный host query |
| `0x49CF90 GetAlpha(CEntity)` | Atomic alpha при наличии atomic, иначе alpha последнего descriptor |

FindTagDesc отличается от прямого поиска gta-reversed: при дубликатах EXE
берёт последнюю запись. Shutdown оставляет число, позиции и hostId тегов;
после него atomic и descriptor alpha могут различаться, и GetAlpha(entity)
по-прежнему предпочитает atomic. Эти различия не «исправлены».

## Математика и представление хоста

GetPercentageTagged использует счётчик, а не пересчитывает alpha. Native FILD
загружает положительный int32 точно; отрицательный битовый образ корректируется
прибавлением 2^32 с округлением PC=24. Деление и умножение на 100 тоже PC=24.
Для нуля тегов _ftol даёт low dword 0 от integer-indefinite. Для конечных
результатов сохраняются младшие 32 бита int64, а не неопределённый C++ cast
в переполненный int32. Входное число тегов — 0..150, как штатный массив EXE.

TagAtomicState содержит userValue, geometryFlags и два явных pipeline IDs;
это не layout RenderWare и не 32-bit указатели на объекты x64. SetupAtomic
готовит состояние; создание pipeline/material, применение в renderer и
синхронизация host atomic остаются снаружи core. Runtime IsTag использует
модельные flags, а не IDE kIdeIsTag напрямую.

GetTagPos вызывает TagPositionQuery(hostId), возвращающий стабильную ссылку
на актуальную host position. Это сохраняет alias для двух descriptors одной
сущности и не подменяет живую позицию кэшем TagDesc. В oracle EXE читает как
matrix position, так и simple transform, с заведомо разными неиспользуемыми
координатами. Core test намеренно заполняет TagDesc.position устаревшими
значениями и проверяет адрес/биты результата resolver.

При отсутствии atomic entity должен иметь descriptor. EXE разыменовывает null
при неизвестной сущности; core использует at() и сообщает out_of_range вместо
нейтрального alpha 0. Такой вход не объявлен поддерживаемым поведением EXE.
GetTagPos также требует допустимый индекс и непустой resolver.

## Oracle

`tools/prepare_tag_operations_oracle.py` повторно использует x86 runner
существующего tag oracle. Исполняются все девять функций и настоящие
visibility helpers `0x732380/0x7323A0`; SetupAtomic и Shutdown идут через свои
исходные entry points в `.HOODLUM` (`0x156F270`, `0x156E900`) без пропуска
инструкций. IsTag выполняет patch trampoline `0x4063F1`. Подменены только
две model-info virtual accessors: GetRwModelType и AsAtomicModelInfoPtr.
Сам predicate, flags, lookup и все изменения памяти выполняются EXE.

Проверены все 65 536 uint16 flags и дополнительные rwTypes, все допустимые
count/tagged пары, cached counters с большими/отрицательными битовыми образами,
byte/word alpha, сохранение material 0 и остальных geometry bits, count 0/150,
duplicates/missing lookup, различие atomic/descriptor alpha, restart и позиции
с raw float bits. Native shutdown не меняет неактивный хвост массива.
EXE SHA-256 проверяется общим runner, x87 CW = 0x7F; fixture и identity manifest
с EXE/fixture SHA-256 остаются в ignored build. Старые tags_comparison и save
comparisons проверяются в общей headless suite.

```powershell
tools/configure_oracles.ps1
cmake --build build/headless --config Release --target tag_operations_comparison
ctest --test-dir build/headless -C Release -R "tag_operations|tags_" --output-on-failure
```

## Результат проверки

81 772 случая: 12 080 percentage, 65 596 model predicates, 3 072 atomic и
1 024 descriptor/restart/position cases, 0 расхождений. Пойманы 18 из 18
намеренных ошибок: restart counter/первый alpha, прямой поиск, rwType/mask/
disabled, старший byte setter/getter, потеря приоритета atomic, cached/unsigned
counter, усечение ratio и scale, номер материала, замена flags вместо OR,
setup alpha, кэшированная позиция и неверная сущность resolver.
Исходник после мутаций восстановлен; итоговый baseline прошёл сравнение.
Полная headless-сборка Release, включая DLL interface check публичных
заголовков, прошла за 26,44 с. Весь CTest — 324 passed, 0 failed,
8 skipped из 332, 23,16 с. Из-за отсутствия converted content пропущены
timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx.

## Не проверено

Unreal compilation/runtime, фактическое применение alpha/material/pipeline
рендерером, создание geometry, реальные model-info virtual methods и адаптеры
живых host positions. Нет эмуляции ошибочного entity без descriptor/atomic,
неверных индексов или массива более 150 тегов. Новые API не подключены к Unreal;
существующие вызовы покраски и хоста не менялись. Решение о views — ADR 0193.
