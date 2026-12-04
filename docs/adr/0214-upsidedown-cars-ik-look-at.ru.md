# ADR 0214: перевёрнутые машины скриптов и IK взгляда в игре

- **Статус:** предложено
- **Дата:** 2026-12-04
- **Группа:** отклонение от exe

## Контекст

`tools/core_host_usage.py` (ADR 0211) показал, что `CUpsideDownCarCheck` (ядро
`VehicleCheckTransmission`) и `CTaskSimpleIKLookAt` с `BoneNodeManager_c` (ядро `IkLookAt`,
`BoneNodeManager`) доказаны оракулами, но хост их не вызывает. Команды 0x018F
`IS_CAR_STUCK_ON_ROOF`, 0x0190/0x0191 `ADD/REMOVE_UPSIDEDOWN_CAR_CHECK` не были перенесены
вовсе (скрипт на них останавливался), головы педов не поворачивались никогда.

## Решение

- `ScriptVm::upsideDownCars` — `CTheScripts::UpsideDownCars`: три команды, `UpdateTimers`
  (0x4655E0) первым в `CTheScripts::Process` (0x46A000, `ms_fTimeStep`), очистка в
  `CMissionCleanup::Process`. Вопрос «перевёрнута ли машина» — новый
  `ScriptVehicles::IsCarUpsideDown`: хост отвечает `sa::IsCarUpsideDown` (0x463830) по базовому
  типу, `up.z`, колёсам на земле и `CanPedStepOutCar(false)` машины скрипта.
- `IkLookAtTask::ProcessPed`/`BlendOut` — планировщик `CTaskSimpleIKChain::ProcessPed` (0x633C80)
  и `BlendOut` (0x633C40) для взгляда (те же выражения, что `IkPointArmTask::ProcessPed`);
  `IkLookAtRequest` — `IKChainManager_c::LookAt` (0x618970) после `CanAcceptLookAt`;
  `AvoidOtherPedWhileWandering::SetUpIk` — 0x66A850. Хост (`SaBootstrapIkLookAt.cpp`) даёт
  `IkLookAtServices` над клампом педа: `IkChain::Init` (голова 5 под шеей 4), узлы из
  `BoneNodeManager` (128), не больше 32 цепей, и накладывает цепь на кадры позы после анимации,
  до снимка позы. Кто просит: камера `FollowPedSA` (0x523DD4) и `TaskUseGun` (0x61ED10) у игрока,
  `TaskAvoidOthPed` у пешеходов толпы.

Отклонения от exe (каждое записано в заметке):

1. `IKChain_c::SetupBones` берёт узлы из `g_boneNodeMan` без проверки: пустой пул уронил бы exe.
   Порт отказывает в цепи и пишет предупреждение один раз.
2. Отрицательный handle в слоте перевёрнутых машин не спрашивается у хоста: `CPool::GetAt`
   прочитал бы байт перед массивом флагов пула; такие слоты — пустые (-1).
3. `CanAcceptLookAt` не читает `bDontAcceptIKLookAts`, флаг `CPedIK` 0x10 и анимации
   «пьёт/курит» банды: этих состояний в хосте нет (лог один раз). «На экране» пешехода —
   сфера 1 м в пирамиде камеры последнего кадра.
4. Цепи рук (`IkPointArmTask`) держат свои узлы и не считаются в общем пуле 32 цепей и 128 узлов.
5. Машина скрипта без своего актёра (класс, которого хост не рисует, или поезд) считается
   стоящей на колёсах.

## Отвергнутые варианты

- Перенести `CTaskSimpleIKManager` целиком (все четыре слота) и перевести на него руки — больше
  изменений в проверенном коде рук без пользы для взгляда; слот рук остался как был.
- Отдельный планировщик для взгляда в хосте — тогда 0x633C80 жил бы вне ядра без тестов.
- Тест 0x018F в игре через миссию — неизвестно, когда до неё дойдёт прогон; сценарий
  `-SaUpsideDownCarAt` делает то же, что `ADD_UPSIDEDOWN_CAR_CHECK`, на машине скрипта.

## Измеренный результат

Ядро: `script_vm_behavior` (команды 0x018F/0x0190/0x0191, таймер, очистка; поймал 2 из 2
намеренных поломок: шаг таймера ×0,5, пропущенная очистка), `ik_look_at_behavior` (планировщик и
`LookAt`), `ped_avoid_ped_behavior` (`SetUpIk`). Игра офскрин (`-nullrhi`, пакет ветки):
`upsidedown-car-check` — машина на крыше «stuck» через 2013 мс; `ik-look-at-aim` — цепь игрока,
голова до 10,3°; `ik-look-at-crowd` — 30 цепей `TaskAvoidOthPed`, до 18 одновременно, голова до
73,9°, все 128 узлов вернулись. Подробности — `docs/notes/core-host-usage.ru.md`.

## Как вернуть поведение exe / выключить

`-SaNoUpsideDownCarCheck` — все машины скриптов «на колёсах»; `-SaNoIkLookAt` — ни одного
запроса взгляда. Отклонения 1–5 не переключаются: у exe там падение или состояния, которых нет.

## Где код

- Файлы: `Source/SaGameCore/Private/ScriptVm.cpp`, `ScriptCommandsMap.cpp`, `IkLookAt.cpp`,
  `PedAvoidOtherPed.cpp`; `Source/SaUnreal/Private/SaBootstrapUpsideDownCars.cpp`,
  `SaBootstrapIkLookAt.cpp`, `SaIkLookAt.h`; тесты `tests/script_vm_behavior.cpp`,
  `tests/ik_look_at_behavior.cpp`, `tests/ped_avoid_ped_comparison.cpp`
- Заметка `docs/notes/core-host-usage.ru.md`
