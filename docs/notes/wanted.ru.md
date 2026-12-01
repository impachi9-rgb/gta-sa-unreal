# Розыск (CWanted)

Ядро: `Source/SaGameCore/Public/Wanted.h`, `Private/Wanted.cpp`. Состояние на игрока
(`WantedState`), статики исполняемого файла (`MaximumWantedLevel` 0x8CDEE4,
`MaximumChaosLevel` 0x8CDEE8) — явная `WantedLimits`, которой владеет вызывающий.
Всё, что функция читает из игры, приходит в `WantedWorld`; побочные эффекты (статистика,
сканер полиции, проверка запретных территорий) копятся в `WantedEvents`.

## Портировано (адреса gta_sa.exe 1.0 US)

- `Initialise` 0x562390, `UpdateWantedLevel` 0x561C90, `SetMaximumWantedLevel` 0x561E70;
- `AreSwatRequired` 0x561F40, `AreFbiRequired` 0x561F60, `AreArmyRequired` 0x561F80,
  `NumOfHelisRequired` 0x561FA0;
- очередь преступлений: `ClearQdCrimes` 0x561FE0, `AddCrimeToQ` 0x562000,
  `UpdateCrimesQ` 0x562760, `RegisterCrime` 0x562410, `RegisterCrime_Immediately` 0x562430;
- `ReportCrimeNow` 0x562120 с таблицей множителей (jump table 0x5622A0);
- `SetWantedLevel` 0x562470, `CheatWantedLevel` 0x562540;
- `Update` 0x562C90: таймер погони на 5+ звёздах, сброс условного срока через 20 с,
  спад хаоса раз в 1000 мс, обработка очереди, пересчёт при смене флагов «отстать».

## Где исполняемый файл расходится с gta-reversed

- `Update`, условие спада (0x562D66): выше одной звезды звёзды падают только в погодном
  регионе 0 или 4 (по умолчанию / пустыня) **и** вне интерьера (`CGame::currArea == 0`);
  иначе лишь обновляется таймер. gta-reversed описывает это иначе («уклоняющаяся зона»
  с машиной). Полицейская машина, вертолёт или самолёт игрока останавливают спад на любом
  уровне. Шаг спада −2 в регионах 0/4, иначе −1, с обрезкой снизу нулём (signed).
- `ReportCrimeNow`: «полиции всё равно» — умножение на 0.333f (0x864E30), а не деление на 3.
  Сумма считается на x87: `FMUL`, `FIADD` хаоса, `_ftol`. В игре FPU в 24-битной точности,
  поэтому каждый шаг округляется до float (как в остальных оракулах, FPCW 0x7F).
  Отрицательный множитель обнуляется, NaN проходит (FCOMP с 0.0).
- `UpdateCrimesQ`: сравнения беззнаковые `now > start + 500` и `now > start + 10000`
  (у gta-reversed разность), при переполнении таймера поведение другое.
- `AddCrimeToQ` возвращает true только если преступление уже стоит в очереди и уже сообщено.

## Не портировано

- Список полицейских в погоне (`m_CopsInPursuit`, `CanCopJoinPursuit`, `SetPursuitCop`,
  `RemovePursuitCop`, `RemoveExcessPursuitCops`, `ComputePursuitCopToDisplace`, `IsClosestCop`)
  и его починка в конце `Update`.
- `WorkOutPolicePresence` (0x5625F0): нужны пулы педов и машин — хост передаёт результат.
- Порождение полиции, дорожные блоки, вертолёты, SWAT/FBI/армия — вне задачи.
- `ClearWantedLevelAndGoOnParole`, `SetWantedLevelNoDrop`, `UpdateEachFrame` (новостной вертолёт).
- Звук сканера полиции: только счётчик события.
- `CCrime::ReportCrime` (0x532010): решает, игрок ли преступник, дальность обнаружения
  (`FindImmediateDetectionRange`), немецкую версию, «GOODBOY», `SetWantedLevelNoDrop`.
  Не портирован, поэтому преступления хоста (выстрел, наезд, убийство) розыск пока не дают.
- Звёзды HUD (`CHud::DrawWanted`): уровень доступен как `PlayerWantedLevel()`, но не рисуется.

## Хост

`SaBootstrapWanted.cpp` (лог `LogSaWanted`): один `FSaWantedState` на игрока в game mode;
`StepWanted()` на каждом шаге 30 Гц после пикапов вызывает `WantedUpdate` и пишет уровень
в лог при каждой смене; читы розыска (`FSaCheats::CheatWantedLevel`) идут в
`WantedCheatWantedLevel`. В мир передаются время шага и погодный регион. Не передаются
(сообщение в логе один раз): присутствие полиции (0), интерьер (0), класс машины игрока,
чит «делаю что хочу», бешенство, войны банд.

## Проверено

- Оракул `tools/prepare_wanted_oracle.py` гоняет функции исполняемого файла в Unicorn:
  120 случайных последовательностей, 4155 шагов (преступления, очередь, Update, Set/Cheat,
  внешние записи множителя/флагов/хаоса). `tests/wanted_comparison.cpp` сравнивает всё
  состояние, лимиты и события побитово: 0 расхождений. CMake: `SA_WANTED_EXE`.
- Мутации (`tools/wanted_mutations.json`, `tools/mutation_check.py`): 10 из 10 пойманы.
- `SaUnreal Win64 Development` собирается. Игра не запускалась.
- Остаток: сумма в `ReportCrimeNow` считается через double и затем float; при очень
  малом произведении и большом хаосе возможно двойное округление (оракул не нашёл).
