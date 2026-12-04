# ADR 0218: Зависимости headless CI и metadata listener Backlog

- **Статус:** предложено
- **Дата:** 2026-12-04
- **Группа:** инструменты, архитектура

## Контекст

Core падает без NumPy; Pages на форках без сайта возвращает 404; Backlog на
pull_request_target заканчивается startup_failure до создания jobs, без доступной причины.
Исправление запрошено пользователем по уведомлениям #632/#633/#634.

## Решение

Выделить requirements-ci.txt (NumPy 2.5.5), подключить его к настройке быстрого пути и CI.
Pages требует upstream repository либо явный opt-in ENABLE_PROGRESS_PAGES.
Backlog запускается через workflow_run после непривилегированного PR model line; только
metadata API, без checkout/artifacts/caches. Свежая запись PR и проверка repo id/branch/SHA
защищают от устаревших событий. Ручной dispatch восстанавливает пропущенные переходы.
Node-тест запускает настоящий inline script с двойниками API; actionlint проверяет YAML.

## Отвергнутые варианты

- Только повторить упавшие runs: не добавляет NumPy и не настраивает Pages.
- pull_request с write token для форка: на этом событии fork token не получает нужные права.
- Выдать неизвестную причину startup_failure за ошибку YAML: actionlint её не подтверждает.
- Проверять listener кодом из PR с правами записи: недопустимая граница доверия.

## Измеренный результат

Чистое venv с CI-зависимостями: 13/13 wire_aa; metadata doubles: 14/14; actionlint: 0 ошибок.
Pages форка отключён через API. Listener upstream до слияния не развёрнут; live результат
не утверждается. Подробности и последующие проверки — docs/notes/ci-workflows.ru.md.

## Как вернуть / выключить

Вернуть триггер pull_request_target и прежний набор событий Model line — отдельным изменением.
Для собственного Pages настроить сайт и ENABLE_PROGRESS_PAGES=true, затем включить workflow.
Удаление CI-зависимостей возвращает подтверждённый сбой wire_aa_behavior.

## Где код

`.github/workflows/{core,backlog-review,pr-model,pages}.yml`, `tools/requirements-ci.txt`,
`tools/requirements.txt`, `tests/backlog_review_behavior.cjs`.
