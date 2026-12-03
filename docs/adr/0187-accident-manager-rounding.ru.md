# ADR 0187: поиск пострадавшего до float-store и явное владение реестром

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** архитектура

## Контекст

#56 включает AccidentManager, ResetPanel и PC bridge. GetNearestFreeAccident
в EXE сравнивает сумму квадратов на x87-стеке, сохраняя float minimum только
после выбора. Текст matching-source содержит float local, но инструкции
оставляют промежуточный результат в регистре. gta-reversed использует
расстояние с корнем, что также меняет предельный случай FLT_MAX.

## Решение

Перенести порядок `(z²+x²)+y²` с существующим Round24 и широким exponent,
сравнивать до float-store, сохранять строгие ties и FLT_MAX. Использовать
существующий тип CarBouncingPanel для ResetPanel и вызвать его из FixCar.
Пустые bridge тела перенести как доказанные no-op/false, а не новые заглушки.

Реестр владеет только состоянием из 16 записей. Lazy GetInstance получает
current/allocator явно, без глобального singleton и скрытого владения памятью.
Регистрация ссылок и read-only ped queries — обязательные сервисы хоста.
Проверять настоящие конструкторы и две последовательные попытки получения
экземпляра; не заявлять работу реального allocator/SEH на основании mock.

## Отвергнутые варианты

- Копировать float expression без проверки инструкций — меняет выбор при
  subnormal-округлении и порядок суммы квадратов.
- DistanceBetweenPoints/sqrt — меняет отсечение по FLT_MAX.
- Process-global manager в core — препятствует независимым контекстам игры.
- Обнулить всю панель — EXE меняет только frameId.
- Добавить поведение моста, отсутствующее на PC — за пределами задачи и EXE.

## Измеренный результат

Результат oracle/мутаций и headless-проверок — `docs/notes/accidents-bridge.ru.md`.
Игровая производительность не измерялась.

## Как вернуть поведение exe / выключить

Отклонений вычислений и переключателей игровой логики нет. API реестра
используется явно; lifetime задаёт хост. Пустая SA_ACCIDENTS_EXE выключает
сравнение (skipped в CTest).

## Где код

- `Source/SaGameCore/Public/AccidentManager.h`, `Private/AccidentManager.cpp`.
- `Source/SaGameCore/Public/Bridge.h`, `Private/Bridge.cpp`, `CarDamage.cpp/.h`.
- `tools/prepare_accidents_oracle.py`, `tests/accidents_comparison.cpp`.
- `cmake/Accidents.cmake`, `docs/notes/accidents-bridge.ru.md`.
