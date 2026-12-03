# ADR 0204: SmoothFadeThread — переносимая очередь и явные host-службы

- **Статус:** предложено
- **Дата:** 2026-12-03
- **Группа:** архитектура

## Контекст

Задача #280 содержит 10 функций CAESmoothFadeThread, `0x4EE9F0`–`0x4EEEC0`.
EXE хранит очередь 64 DirectSound buffer pointers, создаёт Windows thread и ведёт
общий audio counter. Core должен собираться без Windows/DirectSound/Unreal,
сохраняя queue semantics и x87 арифметику, а не угадывая по вторичному reverse.

## Решение

`sa::smoothfades::Fader` содержит explicit state, fixed-width host identities и
usedChannels как вход/выход контекста. Обязательные Services описывают COM,
kernel/thread и clock; host отвечает за их реализацию, время жизни и сериализацию.
Run — тот же Service/Sleep(1) loop; CreateSuspendedWorker обязан связать entry с
контекстом. Настоящая многопоточность и аудио-host не добавлены quick-path портом.

Адаптирован matching; unsigned retarget, strict epsilon, default durations,
delayed cancellation, reference/counter order и исходный logarithmic gain сохранены.
Округление x87 — Round24, pow/log10 держатся wide до соответствующего arithmetic
rounding. NULL thread handle считается успехом: EXE отвергает только -1.

Oracle исполняет native queue, worker, pow, FYL2X и _ftol; инъекции касаются только
реальных внешних host-служб. Журнал включает callback-state hash, конечное состояние
сравнивается целиком. Это проверка алгоритма при заданных службах, не proof ОС/COM.

## Отвергнутые варианты

- DirectSound/Win32 types и собственный std::thread в core — платформенная зависимость
  и новая политика синхронизации, не входящая в quick path.
- Необязательные callbacks с no-op — скрыли бы отсутствие настоящих reference/thread
  services и разрушили измерение порядка вызовов.
- Исправить NULL check/переопределить кривую как во вторичном gta-reversed — меняет EXE.
- Применить limit ко всем проходам и сразу освобождать CancelFade — не делает оригинал.
- Автоматически считать Request clock-now — оригинал использует cached time Service.

## Измеренный результат

Доказательство сравнивает 64 запроса, header/counter, buffer state и порядок внешних
вызовов; native math не подменена. 1600 случаев, 0 расхождений, 27/27 намеренных
поломок пойманы; восстановленная реализация прошла снова. Итоговые числа и пределы — в
[заметке](../notes/audio-smooth-fades.ru.md). Unreal, конкурентные потоки и слышимость
не проверены, производительность не измерена.

## Как вернуть поведение exe / выключить

Изменяющего алгоритм режима нет. Пустая `SA_AUDIO_SMOOTH_FADES_EXE` пропускает только
oracle. В host новый Fader пока не используется; удаление include
`cmake/AudioSmoothFades.cmake` исключает новый порт из headless сборки.

## Где код

- `Source/SaGameCore/Public/AudioSmoothFades.h`, `Private/AudioSmoothFades.cpp`
- `tools/prepare_audio_smooth_fades_oracle.py`, `tests/audio_smooth_fades_comparison.cpp`
- `cmake/AudioSmoothFades.cmake`, `docs/notes/audio-smooth-fades.ru.md`
