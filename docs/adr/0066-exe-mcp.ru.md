# ADR 0066: Свой MCP-сервер sa-exe (Ghidra), индекс имён и карта покрытия

- **Статус:** принято
- **Дата:** 2026-11-15
- **Группа:** инструменты

## Контекст

Сессиям нужно читать exe: декомпиляция, ссылки, константы, структуры.

## Решение

- `tools/exe_mcp.py` (Ghidra 12.2, pyghidra) — сервер `sa-exe`: decompile, disassemble, xrefs_to,
  calls_from, read_data, find_name, find_string, port_status. Свой, а не сторонний: не ставить чужой код
  с доступом к машине, нужно немного.
- Типы структур из plugin-sdk (499 классов, 2428 структур), склейка 1772 разрезанных функций.
- `tools/exe_names.py`, `tools/port_coverage.py`; ежедневное обновление gta-reversed в 10:00.

## Отвергнутые варианты

Сторонние серверы (GhidraMCP, pyghidra-mcp) — взяты как идеи, не установлены.

## Измеренный результат

Покрытие 2026-11-15: 1533 из 9235 именованных функций процитированы в порте.

## Как вернуть поведение exe / выключить

Не применимо.

## Где код

- `tools/exe_mcp.py`, `tools/exe_types.py`, `tools/exe_names.py`, `tools/port_coverage.py`, `tools/update_refs.ps1`; коммиты `809b1a69`, `b8bcf3e5`
