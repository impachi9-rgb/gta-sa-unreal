# ADR 0146: проверка интерфейса DLL ядра в headless-сборке

- **Статус:** предложено
- **Дата:** 2026-12-01
- **Группа:** инструменты

## Контекст

Цель `SaUnreal` (игра) монолитная: SaGameCore линкуется статически, `SA_CORE_API` пуст. Цель
`SaUnrealEditor` собирает SaGameCore как DLL (`SaGameCore.Build.cs` задаёт `SA_CORE_SHARED` и
`SA_CORE_BUILD`), и `SA_CORE_API` становится `__declspec(dllexport)`. MSVC для экспортируемого
класса инстанцирует все специальные члены, включая неявное копирование, и отвергает все
объявители списка `static constexpr T a = 1, b = 2;` кроме первого (C2487).

После переписывания AnimBlendAssociation (ADR 0136–0140), аудиоядра (ADR 0141) и других систем
редактор на `main` перестал собираться: C2280 в `std::list<AnimBlendAssociation>`
(`AnimBlendClump`), `std::vector<std::unique_ptr<Train>>` (`Trains`), `std::deque<CutsceneObject>`
(`CutsceneManager`) и C2487 в `AudioSpeech.h`, `FrontendMenu.h`, `Hud.h`, `PedDecision.h`,
`PopulationGroups.h`. В основной копии этого не заметили: её бинарники редактора старые, а
пакет и сессии собирают только игру. Нашла проверка шага 0 из чистого клона
(`tools\setup_content.ps1`), которому редактор нужен.

## Решение

- Классы `AnimBlendClump`, `Trains`, `CutsceneManager` получили явные `= default` конструктор по
  умолчанию и перемещение и `= delete` копирование. Копировать их и раньше было нельзя (контейнер
  некопируем), поэтому поведение не меняется; списки `static constexpr` разбиты по одному
  объявителю.
- `cmake/CoreDllInterface.cmake`: объектная библиотека `sa_core_dll_interface_check` (только MSVC)
  компилирует одну единицу трансляции со всеми `Source/SaGameCore/Public/*.h` и определениями
  `SA_CORE_SHARED=1 SA_CORE_BUILD=1`, то есть как интерфейс DLL редактора. Она входит в обычную
  `cmake --build build/headless`, которую делает каждая сессия, и занимает секунды. Линковки нет:
  внешние члены классов живут в исходниках ядра.
- Линковка редактора нашла 27 неэкспортированных символов. Ядро: `SA_CORE_API` получили
  `stencil::Pool`, `PedWander`, `scm::RunningScript`, `GoToPointTask`, `LineUpPedWithCar`, `Pickup`,
  `fx::FxWorld`, `CameraCullZoneCheck`, `CameraFade` и функции `scriptcar::` из
  `ScriptCarCommands.h`. Движок: `FSimpleElementPS` (тени-трафареты, марево) не экспортирован
  из Engine, игра линкуется с ним только потому, что монолитна. Для редактора добавлен модуль
  `SaEditorShaders` (UncookedOnly, PostConfigInit — типы шейдеров регистрируются до сборки
  глобальной карты) с `FSaSimpleElementPS`: тот же `SimpleElementPixelShader.usf`, та же точка
  входа `Main`, то же окружение компиляции и та же привязка параметров, то есть тот же байткод.
  `SaElementPixelShader.h` выбирает тип: в редакторе (`SA_EDITOR_SHADERS`) копию, в игре движковый.
  Игра и её cook не меняются.
- `tools\build_branch.ps1 -Target` принимает несколько целей (`-Target SaUnreal,SaUnrealEditor`),
  путь UHT для повторной сборки выбирается по цели (`UnrealEditor` или `UnrealGame`), у каждой
  цели свой лог. AGENTS.md: проверка партии собирает обе цели.

## Отвергнутые варианты

- Только режим `build_branch.ps1 -Editor` у координатора: ловит ошибку раз в ~50 слияний, после
  того как она уже на `main`; полная сборка редактора в слоте занимает минуты, а headless-проверка
  ловит те же ошибки в каждой сессии до коммита.
- Собирать всё ядро в CMake как вторую, SHARED-библиотеку: компилирует каждый исходник дважды
  ради ошибок, которые живут в заголовках.
- Свой шейдер и в игре: новый тип глобального шейдера требует полного cook (`-Full`), иначе
  пакет без кода шейдера; копия нужна только редактору.
- Искать `FSimpleElementPS` в карте шейдеров по имени: тип находится, но его параметры
  привязываются неэкспортированными членами, задать их нечем.
- Убрать `SA_CORE_API` с классов и экспортировать функции поштучно, или собирать редактор
  монолитно: меняет устройство модулей ради обхода, а не исправления.

## Измеренный результат

Проверка на заголовках до исправления падает с C2487 (`kPlayerSlot`, `kFirstBankSlot`,
`kPhraseMemory`, `CarGroupCount`) и, при возврате одного `AnimBlendClump.h`, с C2280 у
`AnimBlendAssociation::operator=`; она же нашла `CutsceneManager`, которого не было в логе чистого
клона (сборка остановилась раньше). Неэкспортированные символы проверка не ловит (она не
линкует), их ловит только сборка `SaUnrealEditor` — поэтому проверка партии собирает обе цели.
Сборки целей Unreal и ctest — в отчёте сессии. Редактор не запускался: что копия шейдера
компилируется и рисует так же, не проверено.

## Как вернуть поведение exe / выключить

Поведение игры не меняется. Проверку можно убрать строкой `include(cmake/CoreDllInterface.cmake)`
в `CMakeLists.txt`.

## Где код

- Файлы: `cmake/CoreDllInterface.cmake`, `CMakeLists.txt`, `tools/build_branch.ps1`,
  `Source/SaGameCore/Public/{AnimBlendClump,Train,Cutscene,AudioSpeech,FrontendMenu,Hud,PedDecision,PopulationGroups}.h`,
  `Source/SaEditorShaders/`, `Source/SaUnreal/Private/SaElementPixelShader.h`,
  `Source/SaUnreal/SaUnreal.Build.cs`, `SaUnreal.uproject`
- Коммиты: ветка `claude/optimistic-pasteur-c3ef49`
