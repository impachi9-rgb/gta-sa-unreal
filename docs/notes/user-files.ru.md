# Файлы пользователя порта (баги 139 и 97)

Источник — gta_sa.exe 1.0 US; имена из gta-reversed (только карта имён).

## Как в exe

- `CFileMgr::SetDirMyDocuments` 0x538860: каталог пользователя — «Documents\GTA San Andreas User
  Files»; там `gta_sa.set` (настройки) и `GTASAsf1..8.b` (сохранения).
- `CMenuManager::LoadSettings` 0x57C8F0 читает `gta_sa.set`; внутри
  `CControllerConfigManager::LoadSettings` 0x530530 (таблица клавиш); `CMenuManager::SaveSettings`
  0x57C660 пишет файл целиком.

## Что сделано в порте

- `Source/SaUnreal/Private/SaUserFiles.h/.cpp` (категория лога `LogSaUserFiles`):
  - `SaUserFiles::Directory()` — «Documents\SA-Unreal User Files». При создании папки туда один
    раз копируются `GTASAsf1..8.b` оригинала (оригинал только читается).
  - `SaUserFiles::SettingsFile()` — `sa_unreal.set` в этой папке. Если его нет: свой `gta_sa.set`
    прежних версий порта в этой папке переименовывается в `sa_unreal.set`; иначе копируется
    `gta_sa.set` оригинала. Обратно ничего не копируется.
  - `SaUserFiles::MayWrite(Path, What)` — проверка перед каждой записью и удалением: путь внутри
    «GTA San Andreas User Files» или под каталогом, где лежит `gta_sa.exe` (установка оригинала),
    отклоняется с предупреждением. Проверяются: настройки (`SaveMenuSettings`), сохранения
    (`SaveGameTo`), удаление слота в меню, `SaUnrealGraphics.ini`, и файлы из командной строки
    (`-SaAudioWav=`, `-SaRiderLog=`, `-SaTrace=`, `-SaTraceFrames=`, `-SaVehicleLog=`).
- `ASaBootstrapGameMode::UserFilesDirectory` теперь вызывает `SaUserFiles::Directory`;
  `LoadMenuSettings` читает `SaUserFiles::SettingsFile()` (или `-SaSettings=`).

## Отступления

- Имя и папка: в exe `gta_sa.set` в «GTA San Andreas User Files», в порте `sa_unreal.set` (тот
  же формат) в «SA-Unreal User Files». Так ни один файл порта не носит имени настроек оригинала
  и не может оказаться на его месте. Отступление постоянное, без опции.
- Запрет записи в файлы и установку оригинала — проверка хоста, в exe её нет.

## Поиск по коду (что может писать)

Все места записи/удаления в `Source` (`SaveArrayToFile`, `SaveStringToFile`, `CreateFileWriter`,
`IFileManager::Delete/Move/Copy`): перечисленные выше идут через `MayWrite`; остальные —
`SaFrameRecorder` и отчёт `SaGfxBench.txt` в `Saved` проекта, и `SaUserFiles` сам (копирование
из оригинала в папку порта, переименование своего старого файла). В `tools/` пути к
«GTA San Andreas User Files» не встречаются; сценарии пишут сохранения в
`build/scenarios/saves` (`-SaSaveDir=`). Запись в оригинал была до 7644f08 (2026-11-16): тогда
порт читал и писал `gta_sa.set` и слоты прямо в «GTA San Andreas User Files».

Почему у пользователя оригинал вёл себя странно, по данным не установлено: на 2026-11-17 оба
`gta_sa.set` (оригинала и копии порта) — правильные файлы версии 6, отличаются только
значениями настроек. Если оригинал испортил файл порта прежних версий, его удаление (игра
создаст новый) — дело пользователя; порт его больше не трогает.

## Баг 97: падение в `ControllerConfig::LoadSettings`

- `LoadSettings` ядра сверен с exe 0x530530: заголовок 0x1D байт и `strncmp` на 0x1A,
  версия знаковая (`5 < version`), проверка всех 4×59 номеров действий (короткий файл оставляет
  последний прочитанный номер, как `CFileMgr::Read`), затем `MakeControllerActionsBlank` и пары по
  8 байт. Чтение (`FileReader`) не выходит за файл: недостающие байты не читаются, как у `fread`.
  `MenuSettings` читает только при наличии байтов.
- `tests/settings_file_robustness.cpp` (`settings_file_robustness`): настоящие файлы из
  `SA_SETTINGS_FILES` (оба `gta_sa.set`), все их усечения, порча каждого байта (0x00, 0xFF,
  '_', 0x1D), заглушка «THIS FILE IS NOT VALID YET», мусор разной длины; каждая загруженная
  таблица прогоняется через `AffectPadFromKeyBoard/Mouse`, `SaveSettings`, `Load/SaveMenuSettings`.
  С `SA_SANITIZE_SETTINGS=ON` собирается с AddressSanitizer.
- Результат: 43 565 файлов под ASan — ни одного чтения вне буфера, ни одного падения. Падение
  на текущем коде не воспроизведено. Чувствительность: три поломки нарочно (`FileReader` без
  ограничения, `Reader` в `MenuSettings` без ограничения, копирование хвоста в
  `SaveMenuSettings` дальше конца) — все три пойманы ASan (3/3). Что exe делает с короткими,
  битыми и старыми файлами, сравнивает оракул `controls_executable_comparison` (случаи `load`).
- Вероятно, сообщение сессии lod-streaming относится к старой сборке или к неверно сопоставленным
  символам; в пакете не перепроверено (запуск пакета — дело координатора).

## Что проверено и что нет

- Проверено: ядро собрано; `controls_behavior`, `controls_executable_comparison`,
  `menu_settings_behavior`, `settings_file_robustness` (с обоими настоящими файлами) проходят;
  цель Unreal собирается (`tools\build_branch.ps1`).
- Не проверено: запуск игры — создание `sa_unreal.set` при первом старте, переименование старого
  `gta_sa.set` в папке порта, предупреждение `MayWrite` при `-SaSettings=` на файл оригинала.
