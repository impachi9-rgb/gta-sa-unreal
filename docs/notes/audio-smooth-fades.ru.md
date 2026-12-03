# CAESmoothFadeThread: очередь плавного изменения громкости

Задача #280: все 10 функций перенесены в `sa::smoothfades::Fader`. Это переносимый
алгоритм очереди и worker loop с обязательными host-службами; подключение к аудио
Unreal и настоящий Windows-поток здесь не добавлены.

## Источники и адреса

Основной источник — `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Audio/AESmoothFadeThread.cpp` и `.h`. Вторичный —
`gta-reversed/gta-reversed@7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Audio/AESmoothFadeThread.cpp`. Сначала прочитан matching, затем
инструкции EXE 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

| Адрес | Функция | Core |
|---|---|---|
| `0x4EE9F0` | InitialiseRequestSlots | одноимённый метод Fader |
| `0x4EEA10` | Start | Start |
| `0x4EEA30` | Stop | Stop |
| `0x4EEA40` | WaitForExit | WaitForExit |
| `0x4EEA50` | CancelFade | CancelFade |
| `0x4EEAA0` | RequestFade | RequestFade |
| `0x4EEC80` | SetBufferVolume | SetBufferVolume |
| `0x4EED10` | Service | Service |
| `0x4EEE90` | SmoothFadeProc | Run |
| `0x4EEEC0` | Initialise | Initialise |

Oracle также исполняет оригинальные CRT `pow 0x822130` (SSE2 body `0x829B80`),
`_ftol 0x821B40`, FLDLG2/FYL2X и всю queue/loop арифметику. SSE2-флаги CRT и MXCSR
установлены как при native startup. Математических заглушек нет.

## Представление и граница host

Fader содержит 64 Request, прежние поля контекста и explicit usedChannels —
наблюдаемое значение общего счётчика EXE `0xB5F898`. Buffer/thread представлены
uint32 identity host, не упакованными указателями; ноль buffer — null. Поля
Ширины request-полей сохранены: signed int16 аргумент duration, unsigned uint16
сохранённая длительность, uint32 время, int32 state/counter с wrapping.

`Services` обязателен: DirectSound Status/GetVolume/SetVolume/Stop/AddRef/Release,
создание suspended worker с entry=context.Run, normal priority, resume, wait, sleep,
clock. Никаких default no-op реализаций. Volume получает живую int32 output-ссылку:
Service переиспользует одну локальную переменную между вызовами, включая failure
без записи. Request требует успешного GetVolume: в native при failure читается
неопределённое содержимое stack. HRESULT API оригинал не проверяет.

Host владеет временем жизни и сериализацией обращений к контексту, буферам и общему
счётчику. Контекст активного worker нельзя перемещать. Здесь не реализованы ОС,
COM-reference infrastructure, синхронизация конкурирующих потоков или общий audio
manager. Для интеграции host должен согласовать usedChannels с остальными каналами;
изолированный тестовый контекст не создаёт новый глобальный singleton.

## Поведение EXE, которое сохранено

- InitialiseRequestSlots очищает только buffer/state, не payload, counter и не
  вызывает Release. Initialise вызывает его до CreateThread, создаёт suspended
  worker, проверяет **только handle=-1**. NULL считается успехом, как в EXE;
  исправление gta-reversed с дополнительной NULL-проверкой не перенесено.
  При успехе выставляет normal priority, disabled=false, initialized=true;
  active, limit и счётчики не сбрасываются. При неудаче disabled остаётся прежним.
- Start выставляет active до Resume, Stop только очищает active, WaitForExit
  всегда передаёт INFINITE. Run делает Service, затем Sleep(1), пока active,
  и возвращает 0. Service не проверяет initialized/disabled.
- RequestFade отказывается до любых buffer calls при !initialized/disabled и до
  GetVolume, если status не PLAYING. Громкость DirectSound в сотых dB умножается
  на float 0.01 при PC24. Совпадение или разность строго меньше 0.01 dB даёт true,
  при stop также останавливает буфер, без allocation/reference изменений.
- Только Request использует limit; Cancel/SetBufferVolume/Service обходят все 64.
  Первый idle — запасной кандидат; более поздний active того же buffer его заменяет,
  если uint32(requestTime-currentTime+signExtendedDuration)>1. Это беззнаковый
  wrapping test, даже для отрицательных duration. Active со stop=true не меняется.
- Новый слот увеличивает usedChannels **до AddRef**, затем получает buffer. Повторный
  active не делает AddRef. Duration -1: hardware 20, software 30; -2: 20/28;
  прочие отрицательные значения хранятся как uint16. Время берётся из cached time,
  обновляемого Service, не из нового clock-вызова Request.
- CancelFade отмечает все active совпадения cancelled, не освобождает сразу.
  SetBufferVolume учитывает только первое active совпадение: veto при stop/близком
  finish, иначе cancelled и прямой SetVolume. При disabled идёт сразу SetVolume.
- Service сначала обновляет uint32 time. Будущее requestTime пропускается без
  wrap-aware таймера. До duration применяется исходная logarithmic gain-кривая:
  pow(10, difference*0.05)-1, progress=elapsed/duration, log10(progress*linear+1)*20
  плюс start. Порядок Round24 сохранён; `_ftol` берёт low int32 усечённого int64.
- По окончании target volume ставится только при stop или если внешний volume
  ещё совпадает с cached current в пределах строгого epsilon. Counter уменьшается
  до Release; buffer/state очищаются, остальной payload сохраняется. Cancelled
  уменьшает counter даже при null buffer. Active с null buffer остаётся active.

Вторичный gta-reversed не принят как доказательство: помимо NULL-check в нём
отличается формула промежуточного logarithmic fade. Здесь сохранена версия EXE.

## Проверки и границы

`tools/prepare_audio_smooth_fades_oracle.py`,
`tests/audio_smooth_fades_comparison.cpp`, `cmake/AudioSmoothFades.cmake`,
опция `SA_AUDIO_SMOOTH_FADES_EXE`. Сравниваются все 64 запроса bit for bit,
поля контекста/counter, buffer status/volume/refcounts и ordered host-call trace.
Каждый callback фиксирует флаги, counter, handle/id/time и word-FNV hash всех запросов
на входе; конечные запросы сравниваются полностью, не по hash. Padding native
структур не копируется в core.

Подменены только DirectSound COM services (GetStatus/GetVolume/SetVolume/Stop/
AddRef/Release), clock `CAEAudioUtility::GetCurrentTimeInMilliseconds 0x4D9E80`
и kernel imports CreateThread/SetThreadPriority/ResumeThread/WaitForSingleObject/Sleep.
CreateThread hook проверяет native entry/param/flags=CREATE_SUSPENDED/stack/output-id;
Sleep после заданных 1–3 итераций снимает active, моделируя внешний stop.
Это доказательство последовательностей worker, не гонок настоящего потока.
FPCW=0x7f перед каждым входом, данные/фикстура/identity manifest только в ignored Build.

Случаи: gate и playing status, strict epsilon, оба default duration и hardware flag,
idle/retarget/stop-veto/full queue, отрицательные duration и пределы времени,
cancelled/null/unknown states, limit -1/0/1/7/32/64, counter overflow, внешнее изменение
volume, no-write GetVolume с сохранением предыдущего результата, обе ветки завершения,
logarithmic progress, Run с active=false и 1–3 Service/Sleep, handle -1/0/валидный.

1600 случаев, 0 расхождений. Пойманы 27/27 намеренных поломок: сохранение payload
InitSlots, active до Resume, Stop, INFINITE, disabled Cancel, все совпадения Cancel,
Request gate/PLAYING/strict epsilon/unsigned retarget/first idle/stop veto,
counter-before-AddRef, software durations -1/-2, SetBufferVolume veto/cancellation,
общая переменная GetVolume в Service, future time/completion equality,
counter-before-Release, progress/plus-one/log scale кривой, Sleep(1), NULL thread
и сброс disabled при Initialise. После восстановления исправная версия снова
совпала со всеми 1600 случаями.

Первичная полная headless Release сборка прошла за 26,86 с на прогретом build,
включая DLL-interface check. Затем подтянут ещё 21 upstream-коммит, пересозданы
oracle options, выполнена повторная полная сборка. Итоговый CTest: 350 тестов,
342 passed, 0 failed, 8 skipped, 25,14 с. Пропущены content-зависимые timecycle, plane,
stencil_shadows, stats, fx, occlusion, vehicle_fx и weapon_fx: для них в этом
quick-path окружении нет подготовленного контента.

Не проверены Unreal, фактическое воспроизведение/слышимость, DirectSound/Windows
реализации, планирование/гонки потоков и производительность. Constructor/destructor
класса, Enable/Disable и иные функции вне списка #280 не объявлены перенесёнными.
Для Request buffer должен существовать, а limit>64 не поддержан (core бросает
исключение). Нефинитные/экстремальные математические входы не составляют доказанный
домен громкости DirectSound. [ADR 0208](../adr/0208-smooth-fade-host-services.ru.md).
