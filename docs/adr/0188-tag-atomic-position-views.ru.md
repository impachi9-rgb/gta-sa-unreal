# ADR 0188: дополнительные операции тегов на явных atomic/position views

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** архитектура

## Контекст

#82 перечисляет девять недостающих операций TagManager. Native GetAlpha
различает atomic и descriptor; Shutdown сбрасывает только descriptors.
SetupAtomic пишет pipeline материала 1, geometry flag и user value. GetTagPos
возвращает позицию сущности по ссылке, а не копию descriptor position.

## Решение

Расширить существующий TagManager. Использовать TagAtomicState с явными
pipeline IDs и обязательный TagPositionQuery для актуальной ссылки. Хост
владеет renderer state и позицией; native offsets не входят в core.
Сохранить последнее совпадение FindTagDesc и cached counter процента.
Unsigned FILD correction, PC=24 и low dword _ftol доказать оригинальными
инструкциями, включая пустой список и нестандартные cached counter values.

## Отвергнутые варианты

- Второй контейнер тегов — дублирует уже существующее состояние.
- GetTagPos из кэша TagDesc — теряет актуальность и alias сущности.
- Сбросить atomic вместе с descriptor — отличается от Shutdown EXE.
- Выдать SetupAtomic за работающий renderer — headless проверяет только state.
- Первое совпадение в FindTagDesc или пересчёт tagged перед getter — меняет EXE.
- Прямой float-to-int32 cast вне диапазона — UB вместо _ftol low dword.

## Измеренный результат

Результат oracle, мутаций и CTest — `docs/notes/tag-operations.ru.md`.
Игровая производительность не измерялась.

## Как вернуть поведение exe / выключить

Отклонений на определённых входах и переключателей игровой логики нет.
Новые API вызываются явно; renderer/position adapter принадлежит хосту.
Пустая SA_TAG_OPERATIONS_EXE выключает сравнение (skipped в CTest).

## Где код

- `Source/SaGameCore/Public/TagManager.h`, `Private/TagManagerOperations.cpp`.
- `tools/prepare_tag_operations_oracle.py`, `tests/tag_operations_comparison.cpp`.
- `cmake/TagOperations.cmake`, `docs/notes/tag-operations.ru.md`.
