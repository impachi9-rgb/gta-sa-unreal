# ADR 0138: CullZones, ShoulderBoneRotation и обход DeleteRwObjectsBehindCamera — по exe под оракулами

- **Статус:** предложено
- **Дата:** 2026-12-01
- **Группа:** совпадает с exe

## Контекст

Продолжение ADR 0136 и 0137: три места, адаптированные из gta-reversed
(`docs/notes/gta-reversed-provenance.ru.md`), без оракула exe. CullZones проверялся только
сравнением с upstream, ShoulderBoneMatrix не проверялся вовсе, обход секторов
CStreaming::DeleteRwObjectsBehindCamera (0x40D7C0) был переводом Streaming.cpp.

## Решение

Три новых оракула гоняют функции exe в Unicorn, порт переписан по инструкциям:

- `cullzones_exe` (CCullZones, 0x72D6B0..0x72DF70): 72 105 случаев; `cullzones_upstream_comparison`
  удалён.
- `shoulder_bone` (CPed::ShoulderBoneRotation 0x5DF560): 10 000 матриц. Обращение — CMatrix::Invert
  0x59B920 и произведение 0x59BE30 из Collision.cpp; ConvertFromEulerAngles группирует
  `(ci·sh)·sj` и `(si·sh)·sj`, синус третьего угла остаётся на стеке x87 неокруглённым; UpdateRW
  снимает биты 0x20003.
- `behind_camera` (0x40D7C0): обход стал функцией `BehindCameraWalk`; 4 000 камер. Сектор камеры
  `floor(x * 0.02f + 60)`, NaN в направлении — ось y и «смотрит назад», списки секторов — по
  координатам, ограниченным сеткой.

**Отклонение:** при камере дальше примерно девяти секторов за сеткой (|x| или |y| больше ~3450
вдоль оси обхода) проходы «спереди» в exe идут через 2^32 строк. Порт проходит каждую строку,
ограниченную сеткой, один раз в том же порядке: в одном проходе скан-код всё равно не даёт
посмотреть список дважды, а списки повторных секторов, которые exe индексирует неограниченной
строкой, порт не хранит. Оракул такие камеры не запускает.

## Отвергнутые варианты

- Повторять 2^32 итерации — секунды зависания ради списков, которых в порту нет.
- Оставить сравнение CullZones с upstream — оно не отличает перевод upstream от exe.

## Измеренный результат

Все три оракула совпадают полностью. ShoulderBoneMatrix до переписывания совпадал в 159 из
10 000 случаев. Намеренные поломки: cullzones_exe — 8 из 9, shoulder_bone — 5 из 6 (не ловит
atan2f вместо atan2 в double), behind_camera — 6 из 6.

## Как вернуть поведение exe / выключить

Совпадает с exe; отклонение для камеры далеко за картой не выключается (иначе — зависание).

## Где код

- Файлы: `Source/SaGameCore/Private/{CullZones,AnimBlendClump,WorldStreamingRequests}.cpp`,
  `tools/prepare_{cullzones_exe,shoulder_bone,behind_camera}_oracle.py`,
  `tests/{cullzones_exe,shoulder_bone,behind_camera}_comparison.cpp`
- Заметка: `docs/notes/gta-reversed-provenance.ru.md`
