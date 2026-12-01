# Мобильный телефон (баг 267)

## Адреса

| Функция | Адрес | Порт |
|---|---|---|
| `0729 TASK_USE_MOBILE_PHONE` | 0x46DA35 | `FTasks::UseMobilePhone` (`SaScriptWorld.cpp`) → `PlayerUseMobilePhone` |
| `CTaskComplexUseMobilePhone::CreateFirstSubTask` | 0x634C10 | `MobilePhoneTask` (`MobilePhone.cpp`) |
| `::CreateNextSubTask` | 0x634A60 | |
| `::ControlSubTask` | 0x634D60 | |
| `::MakeAbortable`, `::Stop`, `::RemovePhoneModel` | 0x634930, 0x634A40, 0x6348F0 | |
| `CTaskSimpleRunAnim::ProcessPed` / `StartAnim`, `CTaskSimpleAnim::MakeAbortable` | 0x61BAC0, 0x61A950, 0x61A790 | вложенный `Sub` |
| `CTaskSimplePause::ProcessPed` | 0x48E830 | |
| `CTaskManager::ParentsControlChildren` (замена подзадачи с приоритетом 1) | 0x681A80 | `MobilePhoneTask::Step` |

## Что перенесено

Последовательность `PHONE_in` (0x91) → `PHONE_talk` (0x93) до `Stop` → `PHONE_out` (0x92),
клипы группы 0 со смешиванием 4.0. Модель `cellphone` (330) в правой руке с 0.85 с `PHONE_in`,
убирается на шаге, где `PHONE_out` пересекает 1.566 с; тогда же возвращается сохранённое оружие
(`m_nSavedWeapon`). Пока идёт задача, `ControlSubTask` сам вызывает `PlayerControlZelda(ped, true)`:
CJ ходит без спринта, прыжка и приседания, `ProcessPlayerWeapon` не работает, смена оружия
запрещена (`m_bDontAllowWeaponChange`; снимает `CPlayerPed::ProcessControl` без кнопки прицела).
Прерывание событием (`MakeAbortable` с событием) ставит `m_bRestart`: после `PHONE_out` пауза
1 с и телефон берётся снова.

## Не перенесено

- Телефон у скриптового педа (не игрока): команда помечается неисполненной.
- Флаги педа +0x474 bit 0x400000 и +0x478 bit 2 хранятся, но порт их не читает.
- `CTaskSimpleStandStill` первого шага сведён к остановке (`moveState = Still`).

## Проверено

`photo_phone_behavior` (headless, выдуманные клипы): порядок подзадач, модель в руке и её
снятие, оружие убрано и возвращено, запрет спринта и смены оружия. Сценарий `phone-call`
(`-SaPhoneCall=<начало>,<конец>` в секундах игровых часов).
