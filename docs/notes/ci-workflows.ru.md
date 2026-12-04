# Исправление Core, Backlog и Pages

## Подтверждённые сбои

Core в PR #632/#633: единственный упавший тест `wire_aa_behavior`, ошибка
`ModuleNotFoundError: No module named numpy`. Workflow устанавливал Python, но не NumPy.
Локальные тесты проходили, потому что NumPy уже был установлен. Новый файл
`tools/requirements-ci.txt` фиксирует NumPy 2.5.5; Core устанавливает его до CTest.
`tools/requirements.txt` включает этот файл, поэтому инструкции быстрого пути также
устанавливают зависимость при настройке новой машины.

Pages форка yoruhaku: `actions/configure-pages@v5` возвращает Not Found, сайт не настроен.
Задание count теперь по умолчанию запускается только в sonochiwa/gta-sa-unreal; форк может
включить публикацию через repository variable `ENABLE_PROGRESS_PAGES=true` после настройки
Settings → Pages → GitHub Actions. Зависящий deploy пропускается вместе с count.
В существующем форке пользователя Pages дополнительно отключён через API workflow disable;
повторная синхронизация main не должна включать его обратно.

Backlog review state: проверенные запуски завершаются `startup_failure`, jobs=0, логов нет.
Actionlint 1.7.12 ошибок синтаксиса не находит. Точная внутренняя причина отказа GitHub
не установлена; отсутствие логов не выдаётся за доказательство конкретной ошибки YAML.

## Новый маршрут Backlog

Вместо проблемного старта pull_request_target используется workflow_run после PR model line,
который работает без прав записи. Model line теперь также запускается на ready/draft/closed.
Listener берётся с default branch и только читает метаданные API. Код, артефакты и кеши PR
не загружаются и не выполняются с write token. Кандидат находится по owner:branch, поскольку
у реальных fork runs массив pull_requests пуст. Проверяются id репозитория, branch и SHA;
устаревший SHA игнорируется. Свежий pulls.get определяет текущее состояние, не старый payload.
Запуски сериализованы, текущая схема меток/назначения сохранена.

Добавлен workflow_dispatch с числом pull_request для восстановления пропущенных событий
после слияния. Например, мейнтейнер может выполнить:

```powershell
gh workflow run backlog-review.yml --repo sonochiwa/gta-sa-unreal -f pull_request=634
```

Изменение listener вступает в силу только после принятия в default branch. До этого старый
workflow продолжит падать; автор форка не может заменить workflow или политики upstream.
Если у старого PR нет доступного head repository, используется ручной запуск по номеру PR.
Старые красные запуски в истории не становятся зелёными автоматически.

## Проверки

- Чистое Python 3.12 venv + только requirements-ci.txt: 13 wire_aa тестов проходят.
- `node --test tests/backlog_review_behavior.cjs`: 14/14, выполняют настоящий inline JS
  с двойниками API — ready/draft/closed/merged, дубликаты ссылок, пустой pull_requests,
  устаревший SHA, чужой репозиторий, ручное восстановление. Core запускает эти тесты с Node 24.
- `actionlint -shellcheck= -pyflakes=`: все workflow без ошибок. Внешние shellcheck/pyflakes
  этой проверкой не запускались.
- Реальные права записи/переходы меток в upstream можно подтвердить только после merge.
  Не выдаём локальные API doubles за успешный запуск GitHub listener.
