# ADR 0065: Кадры оригинала по сценарию (FrameCapture.asi)

- **Статус:** принято
- **Дата:** 2026-11-17
- **Группа:** инструменты

## Контекст

Вопрос «так ли в оригинале» дважды решали по данным и ошибались; нужен настоящий кадр оригинала в той же точке, в то же время и погоду.

## Решение

- `tools/frame-capture` (ASI) и `tools/capture_original.ps1`: строка кадра с камерой, часами, погодой
  и флагами (`hud`, `nowater`, `noload`, `nostencil`, `player=`, `crowd=`, `fx=`, `car=`); вызовы exe
  `SetCamPositionForFixedMode` 0x50BEC0, `SetGameClock` 0x52D150, `ForceWeatherNow` 0x72A4F0; HUD
  выключается (`CHud::Draw` 0x58FAE0 → ret); рядом пишутся списки отрисовки.
- Эталон — чистый оригинал `modpacks\gta sa` (раньше `modpacks\samp` с SaintFX, менявшим яркость).
- Чистый оригинал хранит свои файлы пользователя в `<game>\userfiles` (3 вызова
  `CFileMgr::InitUserDirectories` 0x744FB0) и не трогает `gta_sa.set` игрока (баг 276).
- Кадры хранятся в `build\original-frames\<bug>\` основной копии.

## Отвергнутые варианты

Выводы по данным без кадра — отвергнуто правилом координатора.

## Измеренный результат

Средний цвет порта и оригинала отличается на 1–5 % (`docs/notes/original-frames.ru.md`).

## Как вернуть поведение exe / выключить

Не применимо.

## Где код

- `tools/frame-capture/`, `tools/capture_original.ps1`, `tools/capture_bug_frames.ps1`, `tools/original_userfiles.ps1`; коммиты `df7063c7`, `f7de572d`, `a1b76370`
