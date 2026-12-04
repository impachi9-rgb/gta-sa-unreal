# Время жизни CEventGunAimedAt (issue #191)

Перенесены восемь функций GTA SA 1.0 US: `0x4B0700` constructor,
`0x4B0770` GetEventType, `0x4B0780` GetLifeTime, `0x4B0790` GetSourceEntity,
`0x4B07B0` destructor, `0x4B09C0` IsCriminalEvent, `0x4B09E0`
ReportCriminalEvent и `0x4B7630` CloneEditable. EXE имеет SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

Первый источник — [gtasa-pc-matching](https://github.com/Almamu/gtasa-pc-matching),
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Event/Events.cpp/.h`
(GPL-3.0). Затем прочитан [gta-reversed](https://github.com/gta-reversed/gta-reversed),
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Events/EventGunAimedAt.cpp/.h`; проверены инструкции EXE.

## Поведение и контракт

GunAimedAtEvent использует непрозрачный uint32 handle, null=0, без x86 layout.
Реестр регистрирует стабильный адрес handle и обнуляет его при удалении
сущности. Реестр живёт дольше событий и не бросает исключений. Копирование
и перемещение события запрещены. Это существующий контракт ADR 0202.

Конструктор устанавливает timeActive=0, valid=0, witnessed-first-hand byte=1,
response task=200, facial task=-1 и регистрирует ненулевой источник.
Деструктор очищает только ненулевую текущую ссылку. CloneEditable создаёт
новое событие с текущим источником и отдельной регистрацией, не копируя
прогресс editable response. Это не CEventEditableResponse::Clone, который
в оригинале дополнительно переносит поля ответа. При отказе выделения
CloneEditable возвращает null. Необязательная фабрика повторяет уже
использованный CloneAllocator в PedSitSequence; она создаёт свежий объект
или возвращает null, не меняя исходное событие. Нового ADR не требуется.

GetEventType возвращает 31, GetLifeTime — 0. GetSourceEntity возвращает
текущий handle. IsCriminalEvent требует ненулевой источник и pedType 0
или 1 (оба типа игрока); pedType разрешает хост из текущей сущности.
ReportCriminalEvent при этом условии вызывает существующий
PoliceDontCareAboutCrimesAgainstPedType (`0x608A40`) и игнорирует ответ.
Как и в EXE, здесь нет регистрации преступления или изменения wanted state.

## Oracle

Набор создан tools/new_oracle.py и использует общие ExeOracle/OracleFixture:
tools/prepare_gun_aimed_event_oracle.py и tests/gun_aimed_event_comparison.cpp.
1024 сценария создания, клонирования, запросов и уничтожения. Проверяются
поля editable response, произвольные 32-битные handle, оба типа игрока,
прочие и граничные signed pedType, отказ выделения, удаление источника до
или после clone, оба порядка уничтожения и наблюдаемые регистрации/очистки.

Настоящие RegisterReference (`0x571B70`), CleanUpOldReference (`0x571A00`),
ResolveReferences (`0x571A40`), IsPlayer (`0x5DF8F0`) и классификация pedType
исполняются в EXE. Хуки на входе регистрации/очистки только наблюдают вызовы,
не подменяют их. Подменён только allocator event pool (`0x4B5570`), включая
его null-ответ. Пул из восьми reference slots не исчерпывается; очистка всех
мировых пулов при исчерпании и allocator internals не проверялись.
Неопределённые padding-байты исходного CEvent не входят в portable state.
ReportCriminalEvent проверяется на отсутствие изменений события; чистый
helper уже используется Wanted и проверяется существующими тестами.
Игровые файлы и производная fixture в Git не входят.

Сравнение завершилось: 1024 случая, 0 расхождений. Четыре компилируемые
намеренные ошибки обнаружены:

- Копирование editable progress в clone: 5118 расхождений.
- Очистка ссылки только при timeActive=0: 1161.
- Классификация только pedType=0 без второго игрока: 48.
- Усечение source handle до 16 бит: 3079.

После восстановления кода повторено сравнение без расхождений.

Полная headless-сборка Release прошла за 145,9 с, включая DLL-интерфейс.
Весь ctest: 374 теста, 366 passed, 0 failed, 8 skipped, 60,87 с.
Пропущены сравнения timecycle, plane, stencil_shadows, stats, fx, occlusion,
vehicle_fx, weapon_fx: на quick path нет требуемых игровых данных.
Окружение: Python 3.13.14, Unicorn 2.1.4, Capstone 5.0.7, MSVC 19.44,
CMake 4.5.1; feature_order_check отдельно прошёл на CMake 3.31.6.

## Потребитель и границы

Событие уже передаётся в PedIntelligence::AddReactionEvent из
SaBootstrapPedReactions.cpp (вызов из SaBootstrapMouseTarget.cpp). AffectsPed,
приоритет и обработка реакции уже есть в PedFallEvents.cpp/PedReactions.cpp.
Новый объект времени жизни пока не подключён к этому маршруту; следующий
потребитель — создание/история события в PedIntelligence и указанный хост.
Это дополнение ядра, не новая законченная игровая механика. Unreal, игра,
визуальные сценарии и производительность не проверялись.

Включено то же исправление CMP0057 для общего cmake_feature_order, что
в PR #649/#650: определение функции с локальным IN_LIST=NEW и проверка
причин ожидаемых ошибок. Оно требуется CMake 3.x в CI; код события не меняет.

## Подключение к игре (2026-12-04)

`ASaBootstrapGameMode::PedGunAimedEvent` (SaBootstrapPedReactions.cpp) теперь
повторяет путь `CPlayerPed::Compute3rdPersonMouseTarget` (0x60B650) →
`CPedIntelligence::AddEvent` → `CEventGroup::Add` (0x4AB420):

- событие создаётся на стеке как `sa::GunAimedAtEvent` с источником-игроком
  (конструктор 0x4B0700 регистрирует ссылку); тип события (31), исходная
  сущность и TASK_NONE (200) editable response берутся из него и передаются
  в существующий `PedIntelligence::AddReactionEvent`;
- если событие принято, сохраняется его `CloneEditable` (0x4B7630) в
  `FAmbientPed::GunAimedEvent` и вызывается `ReportCriminalEvent(0, pedType
  жертвы)` (0x4B09E0), как `CEventGroup::Add` делает с клоном; стековое событие
  уничтожается (0x4B07B0, ссылка очищается);
- клон живёт, пока это текущее событие педа: после `Intelligence.Process`
  (`StepAmbientPedReaction`) событие, которое не стало или перестало быть
  текущим, удаляется; при удалении педа из мира (`RemoveAmbientPedPhysics`,
  удаление `FAmbientPed`) тоже.

Владелец ссылок — `FSaEntityReferences` (Public/SaEntityReferences.h): поля
регистрируются по стабильному адресу (контракт ADR 0202), хэндлы хоста —
игрок (1) и эмбиент-пед по population id. Новых решений нет.

Не подключено: `CloneAllocator` (хост использует обычное выделение; отказ
пула событий хост не моделирует), ветка группового события
(`CEventGroupEvent` в `CPedGroupIntelligence` педа из чужой группы:
`MouseTargetWorld::HasGroup` хоста знает только группу игрока, поэтому
`aimEventToGroup` не возникает), прицел AI по педам. Хост держит один
последний клон на педа, а exe держит в группе событий до 16 клонов до
обработки — разница только во времени жизни объекта, не в ответе.
Сценарий `gun-aimed-reaction` (tools/scenarios.json) добавлен, не запускался.
