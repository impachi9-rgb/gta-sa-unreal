# Ожидание автобуса и сухой погоды (#274)

Адаптация из `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Task/TaskBasic.cpp`, `TaskBasic.h` (GPL-3.0). Дополнительно прочитаны
`gta-reversed@7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/TaskTypes/TaskComplexWaitFor{Bus,DryWeather}.*`.
Эталон — исходные инструкции поддерживаемого gta_sa.exe 1.0 US (`237dcd1b…e0e059`).

## Перенесено

| Система | Адрес | Функция |
| --- | --- | --- |
| Автобус | 0x632920 | GetTaskType = 0xED |
| Автобус | 0x632940 | CreateNextSubTask |
| Автобус | 0x632A40 | ControlSubTask: текущая подзадача |
| Автобус | 0x636A60 | Clone: новая пустая задача, не копия автобуса/родителя/подзадачи |
| Автобус | 0x638940 | CreateFirstSubTask: SimpleWaitForBus |
| Погода | 0x632800 | Constructor: нулевые parent/subTask |
| Погода | 0x632820 | GetTaskType = 0xEC |
| Погода | 0x632830 | Destructor: удалить child, затем обнулить child |
| Погода | 0x632840 | CreateNextSubTask: повтор при rain >= float(0.2), NaN завершает |
| Погода | 0x632860 | CreateFirstSubTask: StandStill(1000, false, false, 8.0) |
| Погода | 0x6328F0 | ControlSubTask |
| Погода | 0x636A10 | Clone: новая пустая задача |

Base constructor 0x61A3B0 и complex destructor 0x61A3D0 сведены к состоянию и явному
удалению child. Callback удаления видит старый child, может менять parent; child
обнуляется после возврата. Next погоды сохраняет виртуальный вызов First: сервис можно
переопределить, умолчание создаёт StandStill исходными аргументами.

После SIMPLE_WAIT_FOR_BUS (0xEE) найденный автобус записывается до выделения
ENTER_CAR_AS_PASSENGER (0x2BC, аргументы bus/0/false), даже при отказе выделения.
После ENTER_CAR_AS_PASSENGER устанавливаются pedFlags 0x20000000 и entityFlags 0x800,
затем ищется игрок с индексом −1. При пассажире либо водителе добавляется 5 в uint32
счётчик платы, с исходным переполнением. Проверка IsPassenger пропускается без игрока;
IsDriver вызывается и с нулевым игроком. При успешном IsPassenger IsDriver не вызывается.
Остальные типы подзадач завершают цепочку нулём.

Gta-reversed проверяет пассажира/водителя только внутри `if (player)`; EXE вызывает
IsDriver и при отсутствии игрока. Сохранён порядок EXE. Комбинация «игрок нулевой,
IsDriver=true» в оригинале разыменовывает адрес 0; она не входит в проверенный домен,
BusFares требует действительного игрока. Автобус хранится хендлом без добавления
исправления gta-reversed с автоматической регистрацией reference.

## Доказательство и границы

`tools/prepare_ped_waiting_oracle.py`, `tests/ped_waiting_comparison.cpp`:
512 искусственных lifecycle-сценариев, 0 расхождений. Выполнены все 12 функций EXE,
x87 CW=0x7F. Проверяются результаты, parent/child/bus, поля actor, uint32 плата,
запросы фабрик, порядок и состояние на границах allocation/delete/player/passenger/driver.
Есть отказы выделения, нулевой child, мутация parent в деструкторе, оба исхода видимости
игрока в автобусе, отсутствие игрока, неизвестный task type, повторное создание,
переопределение виртуального First, rain на обоих соседних float вокруг 0.2, NaN, ±Inf.

`tools/ped_waiting_mutations.json` через существующий `tools/mutation_check.py`:
5/5 ошибок пойманы — строгий порог дождя; отсутствие платы водителя; неправильный
remove flag; обнуление child до удаления; сохранение старого bus при Clone.
Исходный код восстановлен и проходит сравнение.

Фабрики подзадач, поиск игрока и проверки посадки — обязательные сервисы; их алгоритмы
не портируются здесь. Плата обновляется в core. В native-оракуле allocation и внешние
вызовы заменены, но родные инструкции формирования подзадач/решений исполняются.
Task/entity handles не содержат адресов исходного процесса; использован существующий шаблон явных host services (ADR 0202).

Новых производственных вызовов нет. Предлагаемая точка полного пути — task-dispatch в
`SaBootstrapPedReactions.cpp::StepAmbientPedReaction` вместе с выбором задач attractor
в `SaBootstrapPedAttractors.cpp::SetupPedAttractorWorld`; сейчас они этот модуль не вызывают.
Планировщик пешеходов, ожидание появления автобуса,
анимация посадки и подключение к Unreal остаются отдельной работой. Unreal и игровые
сценарии не проверялись. Данные игры и фикстуры в Git не добавляются.

## Подключение к игре

Состояние на 2026-12-04: ожидание сухой погоды (QT_SHELTER, `CTaskComplexWaitForDryWeather`)
подключает ветка задачи использования attractor (сидение/стояние/укрытие):
`FirstDryWeatherWait`/`NextDryWeatherWait`/`ControlDryWeatherWait` через ядро
`PedAttractorUse.cpp` и хост `SaBootstrapPedAttractorUse.cpp`. Ожидание автобуса (QT_BUS_STOP,
`CTaskComplexWaitForBus`: `FirstBusWait`/`NextBusWait`, плата `BusFares` игрока) остаётся
открытым: нужны поиск подходящего автобуса (`CTaskSimpleWaitForBus`) и
`CTaskComplexEnterCarAsPassenger` для педа у остановки; в ветке wire-script-tasks не
подключалось, чтобы не править файлы attractor.

Повторная проверка 2026-12-04 (ветка wire-ik-sit-bus): ожидание автобуса не подключено и сейчас.
Кроме `CTaskSimpleWaitForBus` (0x632AA0) и посадки пассажиром, у остановки нет постановки педа:
`InstantAttractorArrival` знает только лавку, ступеньку и навес, а очередь остановки требует
`ComputeAttractPos` (0x5EA110) со слотами > 0 и смещением `ComputeDeltaPos`. Перечень и адреса —
`ped-attractor-use.ru.md`, раздел «Ожидание автобуса». Причина также записана в
`tools/core_host_usage.json` (строка PedWaitingTasks списка wiring).
