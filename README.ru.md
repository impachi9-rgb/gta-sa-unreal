# GTA San Andreas на Unreal Engine 5

[English](README.md) · **Русский** · [Português (Brasil)](README.pt-BR.md)

Порт **GTA San Andreas 1.0 US** на **Unreal Engine 5.8**. Логика игры переносится из самого
`gta_sa.exe`, функция за функцией, и автоматически сверяется с ним: оракул запускает функцию
оригинала в эмуляторе Unicorn на тех же входах, и порт обязан совпасть бит в бит. Картинку, ввод,
вывод звука и стриминг делает Unreal.

- Любой FPS без поломок игры: симуляция идёт фиксированными шагами, а кадры интерполируются между
  ними.
- Исправления SilentPatch по умолчанию, широкий экран, увеличенная дальность прорисовки,
  HD-интерфейс из ваших модов.
- Каждое отличие от оригинала записано как решение (`docs/adr/`) и выключается ключом запуска.

## Нужна своя копия игры

В проекте **нет файлов Grand Theft Auto: San Andreas**: ни моделей, ни текстур, ни звуков, ни
скриптов, ни кода или таблиц из исполняемого файла. Порт читает их из вашей установленной копии GTA
San Andreas 1.0 US и ничего в ней не меняет. Таблицы, которые порту нужны из исполняемого файла,
читаются из вашего `gta_sa.exe` при запуске игры.

Это фанатский проект. Он не связан с Rockstar Games и Take-Two Interactive и не одобрен
ими. Grand Theft Auto и San Andreas — их товарные знаки. Не выкладывайте файлы игры,
сконвертированный контент и ссылки на неофициальные копии в issues, pull requests и чатах.

## Состояние

[Страница прогресса](https://sonochiwa.github.io/gta-sa-unreal/) считает состояние по этому
репозиторию: сколько функций исполняемого файла перенесено, сколько систем доказано оракулами,
сюжетные миссии, сценарии, баги и [бэклог](docs/backlog.md) открытых задач. Проект для
разработчиков: чтобы поиграть, каждый конвертирует и запекает игру из своей копии (полный путь ниже).

## Как участвовать

Нужны своя GTA San Andreas 1.0 US и ИИ-агент (Claude Code или Codex). Вставьте агенту одну строку:
он сам всё установит, возьмёт задачу и откроет pull request. Спросит только папку с игрой и один
раз попросит войти в GitHub.

**Лёгкий путь**: только код, без Unreal. Установка — около 30 минут.

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the quick path: install the tools, take a free issue and open a pull request.
```

**Полный путь**: ещё собирает и запускает игру (Unreal Engine 5.8). Около часа установки на
быстром ПК, до 2–3 часов на медленном, и ~31 ГБ на диске.

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the full path: install Unreal Engine 5.8 and the tools, build the game from my GTA SA copy, take a free issue and open a pull request.
```

Правила: [`CONTRIBUTING.md`](CONTRIBUTING.md). Общение: https://discord.gg/HjSBQMXbyy

## Благодарности

[gta-reversed](https://github.com/gta-reversed/gta-reversed) — карта имён, по которой мы читаем
исполняемый файл. [plugin-sdk](https://github.com/DK22Pac/plugin-sdk),
[MTA:SA](https://github.com/multitheftauto/mtasa-blue),
[SilentPatch](https://github.com/CookiePLMonster/SilentPatch) и
[librw](https://github.com/aap/librw) многое рассказали нам об устройстве игры. Что из какого
проекта можно использовать: [`docs/sources.md`](docs/sources.md).

## Лицензия

Собственный код проекта распространяется под [GNU General Public License v3.0](LICENSE). Чужой код
сохраняет свою лицензию и атрибуцию: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
