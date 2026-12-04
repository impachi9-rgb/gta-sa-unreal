# CTaskSimpleSitDown: посадка на стул или ступеньку

Задача #341. Переносимое ядро: `PedSitDownTask` (`PedSitDown.h`, `PedSitDown.cpp`).

## Источники и адреса

Первым прочитан gtasa-pc-matching, revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`,
`src/Game/Task/TaskBasic.cpp` и `TaskBasic.h`; структура и выражения адаптированы оттуда
с сохранением GPL-3.0 проекта. Дополнительно прочитан gta-reversed, revision
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/TaskTypes/TaskSimpleSitDown.cpp`.
Условия ветвления, константы и ширины записей проверены в собственном EXE 1.0 US
(SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`).

Перенесены все восемь функций:

| Адрес | Функция | Результат |
| --- | --- | --- |
| `0x631030` | Constructor | Сохраняет sitOnStep, обнуляет finished и association |
| `0x631060` | GetTaskType | 220 |
| `0x631070` | Destructor | У живой association ставит стандартный finish callback |
| `0x6310D0` | MakeAbortable | Immediate: delta -1000 и снятие callback; urgent: снятие без изменения delta; иначе auto-remove и delta -4, отказ |
| `0x631150` | FinishAnimSitDownCB | Сбрасывает association, ставит finished |
| `0x6379F0` | StartAnim | group 0 / animation 148 либо group 53 / animation 308, blend delta 4 |
| `0x636200` | Clone | Копирует только sitOnStep, сбрасывает прогресс |
| `0x639960` | ProcessPed | Завершённая задача возвращает true; иначе при отсутствии association запускает анимацию и возвращает false |

Все приоритеты кроме 1 и 2 идут в ветку leisure, включая нестандартные значения:
это поведение EXE, а не ограничение перечислением допустимых приоритетов.
Прерывание не ставит finished: следующий ProcessPed может снова запустить анимацию.

## Граница с анимацией и временем жизни

`PedSitDownBlend` — явно переданная операция `CAnimManager::BlendAnimation` для clump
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

`tools/prepare_ped_sit_down_oracle.py` выполняет все восемь функций EXE в Unicorn.
Неизменёнными выполняются также простой базовый конструктор `0x61A390`, базовый
деструктор `0x61A3A0` и SetFinishCallback `0x4CEBE0`.
Только BlendAnimation `0x4D4610` (записывает clump, group, animation и float bits)
и task allocation `0x61A5A0` (выдаёт синтетический объект) заменены сервисами.
Callback проверяется вместе с его данными: указатель на задачу либо null.
x87 control word перед каждым вызовом — `0x7F`.

Fixture содержит 5 640 случаев: полный набор комбинаций состояния задачи, обоих
sitOnStep, наличия association, флагов, float delta и приоритетов, плюс 1 000
детерминированных случайных случаев. `tests/ped_sit_down_comparison.cpp` сравнивает
результат, состояние, флаги, точные биты delta, callback type/наличие и запрос
BlendAnimation. При наличии association callback вызывается через саму association.
Пустой, обрезанный fixture и отсутствие покрытия любой функции считаются ошибкой.

Запуск: `SA_PED_SIT_DOWN_EXE` в CMake, затем
`ctest --test-dir build/headless -C Release -R ped_sit_down`.
Сгенерированные данные остаются в ignored build directory.

Измеренный результат: 5 640 случаев, 0 расхождений по всем восьми функциям.
Четыре намеренные ошибки пойманы (4/4): task type 221 вместо 220 — 778
расхождений; leisure delta -3 вместо -4 — 237; animation 309 вместо 308 — 497;
Clone с sitOnStep=false — 398. После восстановления исходника сравнение повторено:
5 640 случаев, 0 расхождений. Сборка ядра, сравнения и проверки DLL-интерфейса
MSVC заняла 62,37 секунды.

## Что не проверяется

Unreal и поведение на экране, загрузка и проигрывание настоящих клипов,
интеграция с деревом задач персонажа, исчерпание игрового task pool.
Oracle доказывает логику задачи и запрос к сервису, а не реализацию BlendAnimation.
Content-dependent сравнения требуют отдельного полного окружения.

## Подключение к игре

`PedSitSequence` (`PedAttractorUse.h`) создаёт `PedSitDownTask` в `CTaskComplexSitDownThenIdleThenStandUp`
без `doInstantly`. Пешеходы, созданные у лавки, садятся сразу (SitIdle), поэтому в игре SitDown пока
не запускается: нужен `CAttractorScanner` или скриптовые команды. Подробности: [ped-attractor-use](ped-attractor-use.ru.md).
