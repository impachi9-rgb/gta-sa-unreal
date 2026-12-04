# CBmx: коллизия колёс, шины, взрыв и завершение

Issue #52. Сначала прочитаны `src/Game/Vehicles/Bmx.h` и `Bmx.cpp` из
`Almamu/gtasa-pc-matching`, revision `b9840f3f9d4783aeb12f178732f70dabe4159495`, GPL-3.0.
Дополнительно использован `gta-reversed`, `source/game_sa/Entity/Vehicle/Bmx.cpp`, revision
`7beed6d04dc4a113dcce06e096c1d432882896de`. Атрибуция сохранена в реализации.
Проверяемый EXE: GTA SA 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

## Контракты EXE и перенос

| Адрес | Функция | Поведение |
| --- | --- | --- |
| `0x6BF9B0` | SetUpWheelColModel | Возвращает false, не читает и не меняет модель коллизии |
| `0x6BF9C0` | BurstTyre | Возвращает false при любом piece/physicalEffect, состояние не меняется |
| `0x6C0560` | BlowUpCar | Пустое тело, в отличие от CBike::BlowUpCar |
| `0x6BF9D0` | Destructor | Сначала `CAEVehicleAudioEntity::Terminate` (`0x4FB8C0`), затем `CBike::~CBike` (`0x6B57A0`) |

В core нет layout x86, vtable, Win32 SEH и RenderWare. Для деструктора обязательны два
небросающих сервиса одного и того же транспортного объекта. Это существующий подход
явных границ с хостом ([ADR 0202](../adr/0202-ik-look-at-services.ru.md)); нового ADR нет.
Три пустых override перенесены как таковые: дополнительные флаги «исправления» не вводятся.

## Потребители в хосте

`ASaVehicle::BlowUp` (`SaVehicleDamage.cpp`) раньше отправлял BMX в `BlowUpBike`.
Теперь отдельная ветка `VehicleKind::Bmx` вызывает доказанный пустой `BlowUpBmx` и возвращает
управление до изменения здоровья, скоростей, состояния и эффектов. Ветка Bike сохранена.
`ASaVehicle::WheelColModel` и `ASaVehicle::BurstTyre` (`SaVehicleTyres.cpp`) вызывают доказанные
BMX-override. Для BMX больше не выдаётся предупреждение «BurstTyre не перенесён».

`DestroyBmx` пока не подключён к завершению Unreal actor: переносится порядок C++-деструктора,
а исходные audio/base destruction остаются границами сервисов. Их тела в этом issue не переносятся.
Сам CBike-деструктор также вызывает Terminate (`0x6B57D1`); этот вызов принадлежит base-сервису
и не объединяется с прямым вызовом из CBmx. Полное содержимое base-сервиса oracle не проверяет.
Наличие вызова в исходнике хоста не является доказательством работы в движке.

## Oracle и границы проверки

`tools/prepare_bmx_lifecycle_oracle.py` исполняет все четыре функции EXE в Unicorn с x87
control word `0x7F`. 2048 случаев: по 512 на функцию. Для BurstTyre перебраны все 256 значений
piece с обоими physicalEffect; для остальных — случайные payload, signed culprit boundaries,
оба cutscene-флага и null/non-null collision pointer.

Для трёх пустых override oracle сравнивает все `0xC00` байт синтетического vehicle/collision
payload до и после вызова. Деструктор выполняет родной SEH prologue/epilogue на normal path, восстанавливает
`FS:[0]` и меняет только vtable плюс контрольный marker, принадлежащий сервисам. Перенос
не воспроизводит ABI-поля; вместо них сравниваются порядок callbacks, их число и наблюдаемые
эффекты: audio-сервис меняет marker, base-сервис должен увидеть уже изменённый marker.
Подменяются только два явно названных вызова audio/base destructor. CMake регистрирует fixture
через `sa_add_oracle`, он создаётся при build, не configure.

Headless-тест без EXE отдельно проверяет false-return, пустой BlowUp и порядок двух сервисов.
Unreal не собирался, игра/сценарии не запускались, визуальные и performance-проверки не проводились.
Не заявляется совпадение неперенесённых тел CBike::~CBike и audio Terminate; проверен именно
контракт CBmx на этих границах. Исходная установка игры не изменяется.

## Результат проверки

Первая полная headless-сборка Release, x64, MSVC 19.44, parallel 2: успешно, 1424,45 с.
После обновления ветки из main `4210ffcb` сборка выполнена заново, включая
`sa_core_dll_interface_check`. Модуль регистрируется через `# sa-feature`, без собственной
строки `include()` в общем `CMakeLists.txt`.

Побитовое сравнение: 2048 случаев, 4 функции, 0 расхождений. Пойманы 3 из 3 намеренных
поломок, каждая успешно компилировалась:

- `SetUpWheelColModel` возвращает true вместо false — нарушен контракт прострела колёс.
- Базовый деструктор вызывается до audio Terminate — нарушен наблюдаемый порядок очистки.
- Базовый деструктор вызывается дважды — повторяется уничтожение одного ресурса.

Воспроизводимые замены — `tools/bmx_lifecycle_mutations.json`, исполнитель — существующий
`tools/mutation_check.py`; mutation-сборки идут с Normal priority и parallel 1.
После восстановления исходника полная сборка и весь `ctest -C Release -j 2` прошли:
377 passed, 4 skipped, 0 failed, 69,22 с. Пропущены сравнения timecycle, plane,
stencil_shadows и occlusion. Оба BMX-теста входят в этот прогон и прошли.
Unreal и сценарии по-прежнему не проверены; headless DLL-interface check не является
сборкой или линковкой редактора.
