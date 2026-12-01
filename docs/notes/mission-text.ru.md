# Большие сообщения миссий (CMessages BIGMessages, CHud)

Ветка `agent/mission-systems`. Ядро — `Hud.h` (BigMessages: числа, ClearThisBigPrint,
InsertNumberInString), `MissionText.h` (CHud::SetBigMessage, DrawSuccessFailedMessage,
DrawMissionTitle); хост — `SaScriptWorld.cpp` (FText), `SaInterface.cpp`, `SaBootstrapMarkers.cpp`.

## Адреса exe

| Функция | Адрес |
|---|---|
| CMessages::AddBigMessage / AddBigMessageWithNumber | 0x69F2B0 / 0x69E5F0 |
| CMessages::ClearThisBigPrint / ClearThisPrintBigNow | 0x69EBE0 / 0x69ED80 |
| CMessages::InsertNumberInString | 0x69DE90 |
| CMessages::Display | 0x69EFC0 |
| CHud::SetBigMessage | 0x588FC0 |
| CHud::DrawSuccessFailedMessage (стиль 0) | 0x58C6A0, из CHud::Draw перед DrawBustedWastedMessage |
| CHud::DrawMissionTitle (стиль 1) | 0x58D240, из CHud::DrawAfterFade после субтитров |
| PRINT_BIG / PRINT_WITH_NUMBER_BIG / CLEAR_THIS_PRINT_BIG_NOW | case 0x46807B / 0x47DA0B / 0x47B88E |

## Что перенесено

- Команды передают стиль скрипта минус 1 (DEC в каждом case): M_PASS (стиль 1) → стиль 0,
  заголовок миссии (стиль 2) → стиль 1.
- Числа хранятся с сообщением и вставляются при показе: n-е «~1~» берёт n-е число, седьмое и
  дальше повторяют шестое (причуда switch в exe); AddBigMessage сбрасывает числа в −1.
- ClearThisBigPrint удаляет все копии текста во всех стилях со сдвигом очереди; у удалённого
  первого сообщения таймер начинается заново.
- CHud::SetBigMessage копирует текст, только пока стиль не занят (BigMessageInUse == 0); сообщение
  в 128 символов пишет ноль в первый байт следующего стиля.
- DrawSuccessFailedMessage и DrawMissionTitle — по дизассемблеру: x87 PC=24 (всё во float),
  миллисекунды кадра `ftol(ts·0.02·1000)` как беззнаковое, выезд по 0.3·мс, ожидание 120 единиц
  шага, угасание (у заголовка — на мс, у «MISSION PASSED» — на 0.3·мс). Первый кадр заголовка
  очищает окно помощи (SetHelpMessage(null, quick)) и сбрасывает показ названия района.

## Не перенесено

- CHud::DrawOddJobMessage (стили 3–6) — хост пишет в лог один раз.
- InsertPlayerControlKeysInString для больших сообщений (у M_PASS и заголовков клавиш нет).
- PRINT (0x00BB) идёт в существующую очередь кратких сообщений хоста, которая держит только
  первое сообщение (CMessages::AddMessage с очередью не перенесён — прежнее отличие хоста).
- Таймеры odd-job/success (0xBAA448, 0xBAA930), m_LastBigMessage.

## Проверки

- `tests/mission_systems_behavior.cpp`: вставка чисел (повтор шестого, −1), сброс чисел,
  ClearThisBigPrint, занятость стиля, полный цикл заголовка на 640×448 при шаге 1.0:
  114 кадров выезда + 119 ожидания + 12 угасания.
- Оракула для отрисовки шрифтом нет (нужен перехват CFont::PrintString и состояния шрифта, как в
  оракуле окна помощи) — это следующий инструмент, если понадобится побитовая проверка.
