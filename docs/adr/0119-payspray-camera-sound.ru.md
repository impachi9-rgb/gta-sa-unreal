# ADR 0119: Камера и звуки Pay'n'Spray

- **Статус:** принято
- **Дата:** 2026-11-25
- **Группа:** совпадает с exe

## Контекст

Баг 294: в Pay'n'Spray нет звука покраски, камера не отъезжает наружу, а «зависает» за машиной.
В exe это CCamera::CamControl (0x5282F7..0x528ABF: MODE_FIXED снаружи двери, пока
`CGarages::bCamShouldBeOutside`), CGarage::FindDoorsWithGarage (0x449FF0) и
CAEFrontendAudioEntity::AddAudioEvent (0x4DD4A0, случай 0x10 AE_FRONTEND_CAR_RESPRAY), плюс
CAEDoorAudioEntity (0x4DC860) для звука двери. В порте не было ни камеры, ни случая 0x10, а случаи
0xC..0x11 фронтенда были перепутаны.

## Решение

Перенесены ветка гаража CamControl для машины, FindDoorsWithGarage (общая с CGarage::Update),
случаи 0xC..0x11 фронтенда и остановка покраски в UpdateParameters, CAEDoorAudioEntity для
событий двери гаража (по сущности на гараж в `AudioEngine`).

Отличия: порядок дверей — порядок карты дверей хоста (пула объектов нет);
`m_nWhoIsInControlOfTheCamera == 2` не передаётся; камера гаража пешком не перенесена (поля
сбрасываются, в лог один раз).

## Отвергнутые варианты

- Запускать ветку CamControl в Unicorn как оракул — функция на ~2400 строк с десятками внешних
  вызовов; вместо этого оракул на FindDoorsWithGarage и поведенческие тесты на формулу точки.

## Измеренный результат

`garages_comparison`: 47292 случая, 0 расхождений (новый случай `doors` — 2000). Нарочные поломки:
3 из 3 у FindDoorsWithGarage, 2 из 3 у звука. Игра и кадры — см. `docs/notes/garages.ru.md`.

## Как вернуть поведение exe / выключить

Это и есть поведение exe; выключателя нет.

## Где код

`Source/SaGameCore/Private/GarageCamera.cpp`, `Source/SaGameCore/Private/AudioEntities.cpp`,
`Source/SaUnreal/Private/SaBootstrapGarages.cpp`, `Source/SaUnreal/Private/SaBootstrapVehicle.cpp`.
