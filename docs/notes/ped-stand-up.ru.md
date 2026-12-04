# CTaskSimpleStandUp: вставание со стула или ступеньки

Задача #342. Переносимое ядро: `PedStandUpTask` (`PedStandUp.h`, `PedStandUp.cpp`).

## Источники и адреса

Первым прочитан gtasa-pc-matching, revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`,
`src/Game/Task/TaskBasic.cpp` и `TaskBasic.h`; структура и выражения адаптированы оттуда
с сохранением GPL-3.0 проекта. Дополнительно прочитан gta-reversed, revision
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/TaskTypes/TaskSimpleStandUp.cpp`.
Условия ветвления, константы и ширины записей проверены в собственном EXE 1.0 US
(SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`).

Перенесены все восемь функций:

| Адрес | Функция | Результат |
| --- | --- | --- |
| `0x6312E0` | Constructor | Сохраняет sitOnStep, обнуляет finished и association |
| `0x631310` | GetTaskType | 222 |
| `0x631320` | Destructor | У живой association ставит стандартный finish callback |
| `0x631380` | MakeAbortable | Immediate: delta -1000 и снятие callback; urgent: снятие без изменения delta; иначе auto-remove и delta -4, отказ |
| `0x631400` | FinishAnimStandUpCB | Сбрасывает association, ставит finished |
| `0x631410` | StartAnim | group 0 / animation 149 либо group 53 / animation 309, blend delta 4 |
| `0x636310` | Clone | Копирует только sitOnStep, сбрасывает прогресс |
| `0x637D60` | ProcessPed | Завершённая задача возвращает true; иначе при отсутствии association запускает анимацию и возвращает false |

Все приоритеты кроме 1 и 2 идут в ветку leisure, включая нестандартные значения:
это поведение EXE, а не ограничение перечислением допустимых приоритетов.
Прерывание не ставит finished: следующий ProcessPed может снова запустить анимацию.

## Граница с анимацией и временем жизни

`PedStandUpBlend` — явно переданная операция `CAnimManager::BlendAnimation` для clump
данного персонажа. Вызывающий код связывает её с существующими `AnimManager` и
`AnimBlendClump`. На этой границе возвращается ссылка на живую `AnimBlendAssociation`;
соответствующая группа должна быть загружена. Задача устанавливает настоящий callback
существующего переносимого класса association. Стандартный callback EXE представлен
`SetFinishCallback(nullptr)`, как в существующем `MobilePhone.cpp`.

Association принадлежит clump и должна жить до callback или уничтожения задачи.
Задачу нельзя копировать или перемещать: callback захватывает её адрес. Для копии
используется Clone. Удаление association в обход callback не поддерживается, как и у
оригинальной задачи. Clone использует обычное выделение C++ вместо игрового task pool;
раскладка 32-битных объектов, vtable и указатели в целочисленных полях не переносятся.
Это существующее правило переносимого ядра, не изменение игровой логики.

## Проверка

`tools/prepare_ped_stand_up_oracle.py` выполняет все восемь функций EXE в Unicorn.
Неизменёнными выполняются также простой базовый конструктор `0x61A390`, базовый
деструктор `0x61A3A0` и SetFinishCallback `0x4CEBE0`.
Только BlendAnimation `0x4D4610` (записывает clump, group, animation и float bits)
и task allocation `0x61A5A0` (выдаёт синтетический объект) заменены сервисами.
Callback проверяется вместе с его данными: указатель на задачу либо null.
x87 control word перед каждым вызовом — `0x7F`.

Fixture содержит 5 640 случаев: полный набор комбинаций состояния задачи, обоих
sitOnStep, наличия association, флагов, float delta и приоритетов, плюс 1 000
детерминированных случайных случаев. `tests/ped_stand_up_comparison.cpp` сравнивает
результат, состояние, флаги, точные биты delta, callback type/наличие и запрос
BlendAnimation. При наличии association callback вызывается через саму association.
Пустой, обрезанный fixture и отсутствие покрытия любой функции считаются ошибкой.

Запуск: `SA_PED_STAND_UP_EXE` в CMake, затем
`ctest --test-dir build/headless -C Release -R ped_stand_up`.
Сгенерированные данные остаются в ignored build directory.

Измеренный результат: 5 640 случаев, 0 расхождений по всем восьми функциям.
Четыре намеренные ошибки пойманы (4/4): task type 223 вместо 222 — 776
расхождений; leisure delta -3 вместо -4 — 237; animation 308 вместо 309 — 497;
Clone с sitOnStep=false — 395. После восстановления исходника повторное сравнение:
5 640 случаев, 0 расхождений.

## Что не проверяется

Unreal и поведение на экране, загрузка и проигрывание настоящих клипов,
интеграция с деревом задач персонажа, исчерпание игрового task pool.
Oracle доказывает логику задачи и запрос к сервису, а не реализацию BlendAnimation.
Content-dependent сравнения требуют отдельного полного окружения.

## Подключение к игре

Пешеход у лавки или ступеньки встаёт этой задачей в конце `CTaskComplexSitDownThenIdleThenStandUp`
(`PedSitSequence`, хост `SaBootstrapPedAttractorUse.cpp`). Подробности: [ped-attractor-use](ped-attractor-use.ru.md).
