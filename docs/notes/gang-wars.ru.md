# Территории банд и войны банд (CGangWars)

Источник истины — gta_sa.exe 1.0 US (x87 с PC=24: вся арифметика во `float`). gta-reversed
(`GangWars.cpp/.h`) — только карта имён; где он расходится с exe, порт следует exe (список ниже).

Ядро: `Source/SaGameCore/Public/GangWars.h`, `Private/GangWars.cpp`; радар —
`Radar::DrawRadarGangOverlay`/`DrawAreaOnRadar` (`Radar.cpp`); очередь сообщений —
`BriefMessages::AddMessageQ` (`CutsceneMgr.cpp`); команды скрипта — `ScriptCommandsMap.cpp`.
Хост: `Source/SaUnreal/Private/SaBootstrapGangWars.cpp`, лог-категория `LogSaGangWars`.

## Адреса

| Что | Адрес |
| --- | --- |
| InitAtStartOfGame (заглушка защиты 0x156B150) | 0x443920 |
| AddKillToProvocation (из CDarkel::RegisterKillByPlayer 0x43DEE9) | 0x443950 |
| DontCreateCivilians / GangWarGoingOn / GangWarFightingGoingOn | 0x4439C0 / 0x443AA0 / 0x443AC0 |
| DoesPlayerControlThisZone | 0x443AE0 |
| PickZoneToAttack (CCarCtrl::InitSequence 0x15616E0, FindSequenceElement 0x1565130) | 0x443B00 |
| TellStreamingWhichGangsAreNeeded | 0x443D50 |
| CalculateTimeTillNextAttack | 0x443DB0 |
| UpdateTerritoryUnderControlPercentage | 0x443DE0 |
| CanPlayerStartAGangWarHere (заглушка 0x15699C0) | 0x443F80 |
| Clear/SetSpecificZoneToTriggerGangWar (заглушка 0x156DD40) | 0x443FF0 / 0x444010 |
| StartDefensiveGangWar | 0x444300 |
| CreateAttackWave / CreateDefendingGroup / AttackWaveOvercome | 0x444810 / 0x4453D0 / 0x445B30 |
| MakePlayerGainInfluenceInZone / StrengthenPlayerInfluenceInZone (0x1565090) / MakeEnemyGainInfluenceInZone | 0x445E80 / 0x445F50 / 0x445FD0 |
| StartOffensiveGangWar | 0x446050 |
| DoStuffWhenPlayerVictorious / EndGangWar (State2 через 0x401473) | 0x446400 / 0x4464C0 |
| SetGangWarsActive / SwitchGangWarsActive | 0x446570 / 0x4465F0 |
| Update (из CGame::Process 0x53C122; блип через 0x40642E) | 0x446610 |
| CTheZones::FillZonesWithGangColours | 0x572440 |
| CRadar::DrawRadarGangOverlay / DrawAreaOnRadar / SetupRadarRect | 0x586650 / 0x5853D0 / 0x584A80 |
| CMessages::AddMessageQ | 0x69F0B0 |
| Глобалы CGangWars | 0x96AB28..0x96ABD0, ZoneInfoForTraining 0x8A5F40 |
| Цвета банд gaGangColorsR/G/B | 0x8D1344 / 0x8D1350 / 0x8D135C |
| Команды 0x0879, 0x087A, 0x08A3, 0x08AC, 0x08B3, 0x090C, 0x090D | 0x471A2D, 0x471A66, 0x474E88, 0x475085, 0x47520D, 0x476612, 0x476646 |
| Очистка миссии (часть войн банд) | 0x4685B9..0x468601 |

## Что перенесено

- Всё состояние CGangWars (`GangWarsState`, ширины как в exe) и все его функции, кроме
  создания волн: провокация (+1 за убийство Ballas/Vagos, −timeStep·0.0005 за кадр, война при
  > 2.1), три волны с паузой 10 с, захват зоны (−30 % у каждой не-Grove банды после волны,
  остаток < 4 → 0, после третьей — всё), бегство из зоны (> 50 м от границы: предупреждение через
  10 с, конец войны через 30 с), атаки на зоны Grove (таймер 648 000..1 620 000 мс; в LA полный
  шаг, вне LA шаг·0.06; не на миссии, не в самолёте/вертолёте), прибытие на защиту (< 70 м),
  поражение по таймеру (+30 плотности врагу или 3 на отпущенного педа, −30 respect), победа
  (+10 Grove до 55), мигание блипа, статистика (respect, захвачено/потеряно/удерживается).
- Плотности банд в зонах и их цвета на радаре: `FillZonesWithGangColours` с правом начать войну
  по `CanPlayerStartAGangWarHere`, `RadarGangAreas` (цикл зон DrawRadarGangOverlay; режим 2 —
  мигание альфы `(sin((t & 0x3FF)·0.0061359233) + 1)·0.5·alpha`), `Radar::DrawRadarGangOverlay`
  в `DrawRadarMap` после тайлов.
- Население: `PopCycle` получает `gangWarsActive` (UpdateDealerStrengths), выбор педов и машин —
  `GangWarFightingGoingOn` (нет копов во время войны), `AddToPopulation` — `DontCreateCivilians`
  (0x4439C0, нет гражданских во время наступления); полиция (`WantedWorld.gangWarFighting`).
- Команды скрипта SET_GANG_WARS_ACTIVE, IS_GANG_WAR_GOING_ON, CAN_TRIGGER_GANG_WAR_WHEN_ON_A_MISSION,
  SET_GANG_WARS_TRAINING_MISSION, SET_ZONE_FOR_GANG_WARS_TRAINING,
  SET/CLEAR_SPECIFIC_ZONE(S)_TO_TRIGGER_GANG_WAR, IS_GANG_WAR_FIGHTING_GOING_ON; часть очистки
  миссии; EndGangWar(false) при смерти игрока (CPlayerInfo::KillPlayer 0x56E5C3).
- Сообщения войн: `CMessages::AddMessageQ(text, 4500, 1, true)` + `AddToPreviousBriefArray`
  (exe кладёт в историю для GW_FLEE текст GW_WARN — сохранено); подсказка GW_ATK.

## Где exe расходится с gta-reversed (порт следует exe)

- StartOffensiveGangWar: сумма врагов без Grove; при пустой Ballas Gang1/Gang2 остаются прежними;
  WarFerocity = 0 в тренировочной миссии (gta-reversed: «на миссии»).
- DoStuffWhenPlayerVictorious: `TimeTillNextAttack = max(T − 240000, 30000)` (gta-reversed: min).
- EndGangWar: потеря зоны при любом State2 ≠ 0 (gta-reversed: только WAR_NOTIFIED).
- Update: шаг таймера атаки вне LA ·0.06 (gta-reversed: 0.6); ограничение снизу 30 000 при
  миссии/высоте > 950 (gta-reversed: min); территории пересчитываются при младшем байте счётчика
  кадров = 56, т. е. раз в 256 кадров.
- UpdateTerritoryUnderControlPercentage: зона Grove, если Grove ≥ Ballas+Vagos (ничья — Grove),
  иначе Ballas при Vagos < Ballas, иначе Vagos.
- PickZoneToAttack: перебирает все вражеские зоны по последовательности InitSequence; найденная,
  но слишком близкая (≤ 60) зона оставляет Gang1/PointOfAttack/зону записанными.
- MakeEnemyGainInfluenceInZone в exe не проверяет нулевой указатель; порт проверяет.

Попутно: `CarAIRoute.cpp` InitSequence берёт направление как `(rand / 4) % 2`, а exe (0x15616FB)
— бит 4 (`rand >> 4 & 1`). Порт войн использует exe; CarAI не трогал (follow-up).

## Не перенесено (логируется один раз)

- CreateAttackWave и CreateDefendingGroup: педы, машины, пикапы волн (хост возвращает «не
  создано»); поэтому наступление стоит в PRE_FIRST_WAVE, пока игрок не уйдёт (GW_FLEE), а при
  атаке на зону Grove таймер на месте не идёт, вне 70 м зона теряется. Ядро уже даёт таблицу
  оружия волн (`GangWarsAttackWaveWeapons`) и проверку `GangWarsAttackWaveOvercome`.
- ClearTheStreets, TellGangMembersTo, CheerVictory, StreamZoneModels_Gangs войны,
  TellStreamingWhichGangsAreNeeded в стриминге хоста.
- CDarkel::RegisterKillByPlayer: убийства игрока не регистрируются, войну пока начинает только
  `-SaGangWarsProvokeAt`. Точка входа — `ASaBootstrapGameMode::GangWarsKill`.
- Сохранение: блок GANGWARS (0x58 байт) и плотности зон в сейве, FillZonesWithGangColours после
  загрузки (DoGameSpecificStuffAfterSucessLoad 0x618F3B) — область сессии сейвов.
- Карта меню: вызов DrawRadarGangOverlay(true) из CMenuManager::PrintMap (0x5759E4) — функция
  готова, вызов не добавлен (FrontendMenu правит сессия карты). Переключатель «зоны банд» в
  легенде карты (FrontEndMenuManager +0x49) не перенесён: включён.
- InsertPlayerControlKeysInString в AddMessageQ; кооператив (IsCoopGameGoingOn = false).

## Отклонения

- Радар HUD: ClipRadarPoly обрезает по квадрату [−1, 1], а маска радара — трафарет; порт
  обрезает территорию тем же 24-угольником, что и тайлы радара (те же пиксели). На карте меню —
  квадрат, как в exe.

## Проверено

- Оракул `tools/prepare_gang_wars_oracle.py` (кэш `SA_GANG_WARS_EXE`, `SA_GANG_WARS_DATA` с
  map.zon/info.zon): в Unicorn исполняются сами функции CGangWars, CTheZones, CCarCtrl-последовательность,
  CStats get/set; хост-сервисы — только эффекты мира (волны, педы, сообщения, блипы, статы) со
  скриптованными ответами. 40 игр × 400 кадров (16 000 Update) плюс убийства, команды и
  граничные значения провокации; тест `gang_wars_executable_comparison` сравнивает каждый вызов
  мира по порядку и всё состояние (включая CRC таблицы ZoneInfo и rand) — совпадает бит в бит.
  Достигаются все 7 состояний наступления и все 3 обороны.
- Намеренные поломки (8): порог 2.1→2.0 и > → ≥, остаток < 4 → < 3, 0.06 → 0.6, max → min в
  победе, условие EndGangWar, бит направления InitSequence, коэффициент провокации — оракул
  поймал все 8 (первые два — после добавления кадров с провокацией около порога и шага 0).
- `gang_wars_behavior`: контроль зоны, диапазон таймера, AttackWaveOvercome, таблица оружия,
  цвет блипа, начало войны и захват/потеря/укрепление зоны на синтетических зонах.
- Не проверено: сборка Unreal, сценарии `gang-war-defend`, `gang-war-provoke`,
  `gang-territories-radar` не запускались; рисование территорий на радаре не сравнивалось с
  кадром оригинала.
