# Торговые автоматы (баг 305)

Ветка `claude/jovial-lewin-67aea8`. Аркады того же бага-соседа (306) — `script-drawing.ru.md`.

## Как устроено в exe

Автомат — мозг объекта `vending_machine.scm` (модели −14…−20 UsedObjectArray: `VENDMACHFD`,
`VENDIN3`, `CJ_CANDYVENDOR`, `CJ_EXT_CANDY`, `CJ_EXT_SPRUNK` …). У точки перед автоматом (смещение
(0, −1, 0.5)) скрипт показывает подсказку; по кнопке 15 (вход в машину) при деньгах > 0 и
CAN_PLAYER_START_MISSION:

1. создаёт банку `CJ_JUICE_CAN` (CREATE_OBJECT_NO_OFFSET), открывает последовательность:
   TASK_CHAR_SLIDE_TO_COORD_AND_PLAY_ANIM (точка (0.2, −1, 0), курс автомата, скорость 0.4,
   `VEND_USE` блока VENDING), затем для газировки два TASK_PICK_UP_OBJECT банки (`VEND_USE_PT2`,
   `VEND_DRINK2_P`), для еды TASK_PLAY_ANIM_SECONDARY `VEND_EAT_P`; PERFORM_SEQUENCE_TASK игроку;
2. ADD_SCORE −1 (доллар), звук;
3. когда GET_SCRIPT_TASK_STATUS игрока для PERFORM_SEQUENCE_TASK станет 7 — стат 245 +5,
   здоровье +30 (GET_CHAR_HEALTH / SET_CHAR_HEALTH), банка отпущена; через 1.5 с CLEAR_CHAR_TASKS.

0x0804 в exe (case 0x4733A6) — это `CTaskComplexSequence` из `CTaskComplexGoToPointAndStandStill`
(шаг, радиус 0.5, 0x473514) и `CTaskSimpleSlideToCoord` (ProcessPed 0x66C4E0) с клипом.
TASK_PICK_UP_OBJECT — `CTaskSimplePickUpEntity` (0x156B440), клип запускает
`CTaskSimpleHoldEntity::StartAnim` (0x692FF0) с дельтой 4.0 и флагами `0x18|0x414` (0x10 при
времени), задача кончается с клипом (`FinishAnimHoldEntityCB` 0x691740).

## Что мешало в порте

- Хост не выполнял скриптовые задачи игрока, кроме TASK_PLAY_ANIM: последовательность не шла,
  GET_SCRIPT_TASK_STATUS игрока всегда давал 7, анимаций не было.
- SET_CHAR_HEALTH на игрока ничего не делал — здоровье не прибавлялось.
- TASK_PICK_UP_OBJECT в ядре читал имена клипа и блока по 8 байт (exe — 0x18 и 0x10, 0x156B4D4):
  `VEND_USE_PT2` и `VEND_DRINK2_P` обрезались до `VEND_USE` / `VEND_DRI`. Исправлено
  (`ScriptCommandsTasks.cpp`).

## Что перенесено

- Ядро: `SlideToCoordAnimFlags` (0x473443…0x473479), `SlideToCoordSpeed` (отрицательная → 0.1),
  `PickUpEntityAnimFlags` (`ScriptNamedAnim.h`); виды задач `SlideToCoordAndPlayAnim`,
  `PickUpObject`, `PlayAnimSecondary` в `ScriptPedTasks.h`.
- Хост (`SaScriptPlayerTasks.cpp`): запись задачи игрока (`ScriptPedTaskState`), PERFORM_SEQUENCE_TASK
  и GET_SCRIPT_TASK_STATUS для игрока; шаг к точке тем же `ProcessPlayerGoToPoint`, что у входа в
  интерьер; скольжение — `m_vecAnimMovingShiftLocal` = (точка − позиция) × скорость в осях педа,
  ноль ближе 0.05 м (0x86FD10), конец по времени (+2000 мс без клипа, +500 мс после клипа) или по
  клипу, месту и курсу (|разница| < 0.1, 0x86FD14); курс цели — курс задачи в первом кадре.
  Клипы взятия и вторичный — по своим флагам, конец задачи — по окончанию клипа.
- `SET_CHAR_HEALTH` игрока: `min(CPlayerInfo::m_nMaxHealth, значение)` (0x47E945); 0 — пишет в лог
  (CTaskComplexDie не перенесён).
- Пока задача держит основной слот, управление CJ с площадки не идёт (как CTaskSimplePlayerOnFoot
  не работает в exe).

## Что не перенесено (пишется в лог один раз)

- Банка: CREATE_OBJECT у хоста нет, удержание объекта (`CTaskSimpleHoldEntity`: прикрепление к
  кости, вторичный слот, бросок) не перенесено. Exe с пустым объектом закончил бы задачу сразу
  (0x693D3C); порт играет клип, как будто банка в руке (ADR 0118). Подход педа к объекту по ходу
  клипа (ветка 0x134 в `HoldEntity::ProcessPed`) — тоже.
- Время TASK_PLAY_ANIM_SECONDARY; задачи скриптовых педов этих видов.
- `CTaskSimpleStandStill` одного кадра между шагом и скольжением; в начале скольжения — только
  `moveState = Still` без смешивания клипов стояния.

## Проверки

- `vending_tasks_behavior` (headless): флаги клипов, скорость, статус последовательности 7 после
  последней задачи.
- Сценарий `vending-sprunk-305`: CJ у автомата Sprunk на (2325.98, −1645.13), HESOYAM ради денег, F;
  ожидает последовательность из 3 задач, скольжение к (2326.18, −1646.13), оба клипа взятия и
  SET_CHAR_HEALTH. Прогон на пакете ветки прошёл: последовательность → скольжение (флаги 0x10) →
  `VEND_USE_PT2` и `VEND_DRINK2_P` (0x41C) → конец задачи через ~6.4 с → `SET_CHAR_HEALTH ... 130 (max
  100)`. Кадры оригинала не снимались: как выглядит анимация рядом с exe, не проверено.
