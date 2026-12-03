# ADR 0204: таблица снарядов с явными lifecycle services

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** архитектура

## Контекст

#167 требует восемь CProjectileInfo lifecycle функций. В core уже есть
ThrownState/UpdateThrown, но нет таблицы 32 слотов и порядка удаления.
EXE различает Kill/Destroy FX, Shutdown/RemoveAll и очистку object handle
только в RemoveIf. Общий reset изменил бы наблюдаемое поведение.

## Решение

Добавить Registry с явными handles, используя ThrownState повторно.
Сохранить выборочные записи Initialise, FX-only Shutdown, stale handles
неактивных слотов, включённые границы range и порядок всех host effects.
Callbacks обязательны и не мутируют registry; позиция — read-only live query.
В oracle сравнивать не только итог, но и active/FX/object masks при каждом
вызове. Реальный GetRef подтверждает radar reference; преобразование portable
handle и внутренности world/FX/destructor остаются у хоста.

## Отвергнутые варианты

- Обнулить RegistrySlot целиком в Initialise — теряет target и старые координаты.
- Сделать Shutdown синонимом RemoveAll — EXE удаляет только FX.
- Удалять stale handles всегда — меняет range/RemoveAll и наблюдаемую таблицу.
- Детонировать все типы или удалить satchel немедленно — EXE использует type 39
  и лишь помечает объект после взрыва/FX cleanup.
- Подменить RemoveFXSystem/CPool::GetRef в oracle — теряется часть доказательства.

## Измеренный результат

Результат oracle, мутаций и полной headless suite —
`docs/notes/projectile-registry.ru.md`. Игровая производительность не измерялась.

## Как вернуть поведение exe / выключить

Отклонений вычислений и переключателей игровой логики нет. API используется
явно; существующий UpdateThrown не изменён. Пустая SA_PROJECTILE_REGISTRY_EXE
выключает сравнение (skipped в CTest).

## Где код

- `Source/SaGameCore/Public/Projectile.h`, `Private/ProjectileRegistry.cpp`.
- `tools/prepare_projectile_registry_oracle.py`, `tests/projectile_registry_comparison.cpp`.
- `cmake/ProjectileRegistry.cmake`, `docs/notes/projectile-registry.ru.md`.
