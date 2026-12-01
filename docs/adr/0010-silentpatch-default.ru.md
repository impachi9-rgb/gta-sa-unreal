# ADR 0010: Исправления SilentPatch — поведение порта по умолчанию

- **Статус:** принято
- **Дата:** 2026-11-17
- **Группа:** отклонение от exe

## Контекст

Эталонная установка пользователя работает с `SilentPatchSA.asi`. Без него exe на PC не имеет
направленного света: `CTimeCycle::Initialise` (0x5BBAC0) читает 52-е поле `dirMult`, которого нет в
PC `timecyc.dat`, и берёт мусор со стека — 0. Решение пользователя 2026-11-17 (баг 126): «исправления
SilentPatch — базовое поведение порта, ключ возвращает поведение exe».

## Решение

- Свет и timecyc (4 исправления): починка строки RAINY_COUNTRYSIDE (sscanf 0x5BBCE2),
  `(uint8)(dirMult·100)` с `dirMult` = 1 (0x5BBFC9→0x5BBFDF), `g_GameLight` в индексе D3D 8, 6
  дополнительных направленных источников на улице (0x735881).
- Отступы окна текста: `4·W/640` и `4·H/448` вместо 4 пикселей (TextRectPaddingScalingFixes).
- Уровни MSAA в меню: OFF, 2x, 4x, 8x (уровень n = `1<<(n-1)` выборок) вместо OFF,1,2,3 (баг 53).
- Солнце и короны — ADR 0019, фазы Луны — ADR 0020.

## Отвергнутые варианты

Оставить поведение голого exe — отвергнуто решением пользователя; оно доступно ключами.

## Измеренный результат

- Серый направленного света 0,996 в 23:00 совпал с эталоном (`docs/notes/point-lights.ru.md`).
- Окно текста на 1280×720: порт 31,5…232,5 × 25…50,4, оригинал с SilentPatch 30…234 × 24…52
  (`docs/notes/help-box.ru.md`).
- «8x» на экране не проверено.

## Как вернуть поведение exe / выключить

- `-SaExeDirectionalLight` — все четыре исправления света выключены.
- `-SaExeTextPadding` — отступы exe.
- `-SaExeAntialiasing` — уровни MSAA exe.

## Где код

- `TimeCycle::Load(..., silentPatch)`, `SaBootstrapPointLights.cpp`, `Font::SetSilentPatchPadding`,
  `MenuSettings.h` (`SilentPatchMaxMultiSamplingLevels`), `SaInterface.cpp`
- Коммиты: `6ab49a01`, `49bed4aa`, `1597d87c`; источник — `_refs\SilentPatch` `74976544`
