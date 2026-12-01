# Появление педов, проявление моделей, речь педов (баги 109, 122, 127, 115)

Ветка `agent/peds-appear`. Источник поведения — `gta_sa.exe` 1.0 US; gta-reversed — только карта имён.

## 109: педы появляются резко

В exe новый пед появляется прозрачным и проявляется:

- `CPopulation::AddToPopulation` (0x614720) после `AddPed` ставит `CVisibilityPlugins::SetClumpAlpha(clump, 0)`
  (0x614D3D, ещё 0x615041 и 0x615923 для других путей создания).
- `CPed::ProcessControl` (0x5E8E49..0x5E8E84) каждый кадр: при `bFadeOut` (флаги +0x470, бит 3) альфа −8 до 0,
  иначе, если меньше 255, +16 с ограничением 255. От 0 до 255 — 16 кадров (0,53 с при 30 FPS), исчезновение —
  32 кадра. Альфа 300 (невозможная) не меняется: `CMP EAX,0xFF; JGE`.
- `CPopulation::ManagePed` (0x611FC0, 0x612055): пед с `bFadeOut` и альфой 0 удаляется.
- `CRenderer` рисует педа с альфой ≠ 255 через отсортированный список полупрозрачных
  (`CVisibilityPlugins::RenderFadingClump`): альфа материалов × альфа клампа.

Порт:

- Ядро (`Population.h/.cpp`): `PopulationPed::alpha` (255 по умолчанию, как у `CreateInstance`; 0 у педов
  `Population::Update`), `StepPedClumpAlpha` (0x5E8E49), удаление в `ManagePed` при `fadeOut && alpha == 0`.
  Раньше `fadeOut` ставился, но пед на экране оставался навсегда.
- `ManagePed` пересчитан в порядке exe: расстояние × `m_fRemovalDistMultiplier`, −30 для банд, затем
  сравнение с `PedCreationDistMultiplier × m_fGenerationDistMultiplier × 65` (0x866C14) и × 54.5
  (0x858FF4) без `bCullExtraFarAway`, ближняя граница `× 25` (0x858FE8). Раньше расстояние делилось на
  множитель — другой порядок округления.
- Хост (`SaBootstrapGameModeStreaming.cpp`): шаг альфы в цикле педов на `Rate.Tick()` (раз в кадр 30 FPS).
  `DrawAmbientPedAlpha` (`SaBootstrapGameMode.cpp`): при 0 < альфа < 255 материалы меша заменяются
  `UMaterialInstanceDynamic` от `M_GtaPed_Alpha` с теми же `BaseColorTexture`/`BaseColorFactor` и
  `Fade = альфа/255`; при 255 — свои материалы; при 0 меш скрыт.
- Контент: `M_GtaPed_Alpha` строит `tools/ue_ped_import.py` (тот же граф, что `M_GtaPed`, translucent,
  opacity = альфа текстуры × альфа цвета × `Fade`). **В этой ветке контент не менялся** (у worktree нет
  `Content/`): координатору нужно один раз прогнать `tools/ue_ped_import.py` в основном checkout.
  Без материала хост один раз пишет `Population: M_GtaPed_Alpha is missing ...` и рисует педа непрозрачным
  (как раньше).

Не перенесено: альфа пассажиров/водителей машин (`CVehicle::UpdateClumpAlpha`, 0x6D2980) — у них 255;
машины трафика проявляются с `agent/car-grass-fade` (docs/notes/car-fade.ru.md), пассажиры — с альфой машины.
Смерть педа (`m_ePedState == DEAD`, 30 с → `bFadeOut`, 0x61201F) в популяции не учитывается: тела
обслуживает `SaBootstrapBodies.cpp`.

## 122: деревья резко появляются

`CRenderer::PreRender` → `CEntity::PreRender` поднимает альфу модели (`CBaseModelInfo::m_nAlpha`) на 16 за
кадр у первой видимой сущности модели; модель после загрузки начинает с 0 (0x40CAFA). В exe это 16 кадров
при 30 FPS — около 0,5 с. Порт строит рендер-список на каждом отрисованном кадре (так и надо: по камере
кадра), поэтому на 144–300 FPS проявление занимало 0,05–0,1 с, т.е. выглядело как «выскакивание».

Исправление: `RendererInputs::alphaFrames` — число начавшихся кадров 30 FPS с прошлого списка (хост:
разница `StepFrameCounter()`, не больше 16); `WorldRenderer::PreRender` поднимает альфу столько раз.
1 = поведение exe (по умолчанию для тестов и оракулов). Это не отклонение от формулы, а привязка
«кадра exe» к игровому времени (`docs/notes/sim-rate.ru.md`). Затухание по расстоянию
(`CalculateFadingAtomicAlpha`, 0x732500) от частоты кадров и так не зависело.

Проверено: `ped_alpha_behavior` — модель от 0 до 255 ровно за 16 кадров 30 FPS при 1, 3 и 0,5 списка на
кадр. Не проверено: кадры игры (ни порта, ни оригинала) — сравнение на экране за координатором.

## 127: на одних участках толпы, на других пусто

Найдено: хост не подключал `PopulationWorld::isPositionClearForPed`, и `AddToPopulation` ставил педа в
любую точку, в том числе в другого педа. На плотных узлах (порог `rand() & 15` против плотности узла
проходит чаще) педы копились один в другом.

`CPedPlacement::IsPositionClearForPed` (0x616860) из `AddToPopulation` (0x614C8F): радиус — радиус сферы
коллизии модели (у педов `ms_colModelPed1`, 1 м), до 2 найденных, машины, педы и объекты, 2D.
`CWorld::FindObjectsKindaColliding` (0x568B80) обходит списки секторов функцией 0x565000: сущность
мешает, если `sqrt(dx² + dy²) < её радиус + радиус`. Радиус −1 (0x858C1C) становится 0,75.

Порт: `sa::IsPositionClearForPed` (ядро), хост собирает педов популяции (центр сферы — позиция, радиус 1),
CJ (если не в машине), машины игрока и трафика (`matrix × sphereCentre`, `sphereRadius`) и объекты
повторяющихся секторов `CollisionWorld` в квадрате точки ± радиус.

Сверено с exe (без изменений): порог плотности узла (байт +0x1A & 0xF, меньший из двух) против
`rand() & 15`; `CPopulation::Update` вызывается раз в кадр с одной попыткой `AddToPopulation`.

Не перенесено и может давать «пустые» и «полные» участки иначе, чем в оригинале:
`CPopulation::GeneratePedsAtAttractors` (педы у остановок, скамеек, банкоматов — в оригинале там толпы),
группы (`CPedGroupPlacer::PlaceChatGroup`, `PlaceFormationGroup`, `PlaceCouple`). Измерения
распределения не было: нужен инструмент (headless-прогон `Population` по маршруту с гистограммой педов
по участкам или счётчик педов в кадре в сценарии), чтобы сравнить с записью оригинала.

## 115: никто ничего не говорит

Было: `CAEPedSpeechAudioEntity` только для CJ и голосов боли; у педов речи не было вовсе.

Перенесено (ядро `AudioSpeech.h/.cpp`, таблицы читаются из exe игрока при запуске, `ExeTables.h`, ADR 0134):

- Голоса моделей: `CFileLoader::LoadPedObject` (0x5B7420) → `GetAudioPedType` (0x4E3C60, имена по
  0x8C8108) и `GetVoice` (0x4E3CD0, 20-байтовые имена: GEN 0x8AE6A8 ×209, EMG 0x8BA0D8 ×46, PLY
  0x8BBD40 ×20, GNG 0x8BE1A8 ×52, GFD 0x8C4120 ×18) → `AudioPedVoice` (+0x3C..+0x42 модели).
  `sa::LoadPedVoices` читает PEDS.IDE (последние три поля). `CPedModelInfo::IncrementVoice` (0x4C7300).
- `Initialise` (0x4E68D0): голос модели, затем `IncrementVoice`; женский для типов 5 и 22.
  Спецпеды (тип 5, `GetVoiceAndTypeForSpecialPed` 0x4E4170) не перенесены — молчат.
- `GetSoundAndBankIDs` (0x4E5920): таблицы GEN (байты, 0x8AF8A8, 104×209, 255 — нет), EMG (0x8BA4D0,
  35×46), GANG (0x8BE620, 113×52), GFD (0x8C42B0, 121×18), банки голосов. Вынесены
  `LookupSpeechSound` и `PickSpeechSound` (выбор звука с памятью фраз, без изменений поведения).
- `AddSayEvent` (0x4E6550) для не-игроков: `IsGlobalContextImportantForWidescreen` (0x4E46B0: 13, 15,
  116), `IsGlobalContextImportantForStreaming` (0x4E4510: список контекстов), `CanWePlayGlobalSpeechContext`
  (0x4E5F10): свободный слот 0..4 от вращающегося начала (0xB61414, сдвигается даже при отказе по времени).
  Ветки с разговорами (зарезервированные слоты) не перенесены: разговоров нет.

Кто говорит (хост):

- `CCollisionEventScanner` (0x604500, из `CPedIntelligence::ProcessFirst`): пед, столкнувшийся с игроком
  (`m_pDamageEntity` = CJ, интенсивность ≠ 0), говорит `CTX_GLOBAL_BUMP` (0x1C) с вероятностью 1
  (0x604C4F). У CJ строки BUMP нет (−1 в таблице контекстов), так в exe.
  Отличие: хост проверяет запись столкновения перед `ProcessFrame` педа, т.е. по столкновению прошлого
  шага, как `ProcessFirst` в начале `ProcessControl`.
- `CTaskComplexWander::ControlSubTask` (0x674D1F): идущий к узлу пед раз в кадр — `Say(CHAT, 0, 0.1)`;
  `AddSayEvent` пропускает CHAT только на кадрах `frameCounter & 0x3F == 0`, повтор контекста 15 с.
- Контексты, которые ядро уже выдавало для педов и никто не озвучивал: `PedJumpContext::said`
  (падение 0x15A, крик бегства 0x15B — теперь с вероятностью 0.1 из 0x65C205 через `saidProbability`),
  `PedDamage::said` (боль).
- `FSaAudio::AddPedSpeech/PedSpeechState/PedSay/RemovePedSpeech`: сущность на педа популяции и тестовой
  толпы; лог `-SaAudioLog`: `Audio: ped N (type T voice V) says context 0x..`.

Не перенесено (115 закрыт частично): `CPedToPlayerConversations` (0x43B0F0, «приветствия» прохожих CJ
и ответы да/нет), `CAEPedSpeechAudioEntity::Request*Conversation` (разговоры педов), скриптовая речь,
лицевая анимация, реплики задач, которых нет в порте (кража машины, арест, бой и т.д. — они появятся с
задачами). Педы в машинах трафика пока без речи.

## Проверки

Headless (`cmake --build build/headless --config Release`):

- `ped_alpha_executable_comparison` (`tools/prepare_ped_alpha_oracle.py`, `SA_PED_ALPHA_EXE`): исходные
  инструкции 0x5E8E49..0x5E8E89, `ManagePed` 0x611FC0 с `PedCreationDistMultiplier` 0x6116C0 и
  обход 0x565000; 516 + 4000 + 3000 случаев совпали. Мутации (`tools/ped_alpha_mutations.json`): 10 из 10.
- `ped_speech_executable_comparison` (`tools/prepare_ped_speech_oracle.py`, `SA_PED_SPEECH_EXE`):
  `GetSoundAndBankIDs` с памятью фраз и `rand`, `CanWePlayGlobalSpeechContext`, `GetVoice`,
  `GetAudioPedType`, `IncrementVoice`; 728 + 500 + 8600 + 3000 случаев совпали. Только допустимые входы:
  exe не проверяет номер голоса и спецпедов в таблице боли и читает за границей массивов.
  Мутации (`tools/ped_speech_mutations.json`): 8 из 10; не пойманы две эквивалентные на данных exe
  (граница контекста GEN 0x67 недостижима ни из одного глобального контекста; «последний = 255» при
  первом ≠ 255 в таблице не встречается).
- `ped_alpha_behavior`, `audio_speech_behavior` (с `SA_AUDIO_GAME_DIR`: пед с голосом MALE01 говорит BUMP
  из свободного слота 0..4, звук загружается и слышен, повтор ждёт 7 с), `population_*`, `popcycle_*`,
  `renderer_behavior` — проходят.
- Сценарий `peds-speech` (`tools/scenarios.json`): толпа из 24 педов вокруг CJ, ждёт строку CHAT. Не
  запускался.

Не проверено: игра (ни без окна, ни на экране), вид проявления педов (нужен `M_GtaPed_Alpha` в контенте),
сравнение кадров с оригиналом для 109/122, распределение педов (127) — нужен инструмент измерения.
