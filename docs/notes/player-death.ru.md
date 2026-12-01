# Смерть игрока: WASTED, затемнение, больница (баг 145)

Ветка `agent/wave4-death-ui`. Источник истины — gta_sa.exe 1.0 US (`sa-exe`); gta-reversed —
только карта имён (`GameLogic.cpp`, `Restart.cpp`, `Hud.cpp`, `Messages.cpp`).

## Как в exe

- `CTaskSimpleDie` по окончании анимации добавляет `CEventDeath`; ответ на него —
  `CTaskSimpleDead`, чей первый `ProcessPed` (0x630600) ставит `PEDSTATE_DEAD` (0x37).
- `CGameLogic::Update` (0x442AD0) в `CGame::Process` идёт после `CCamera::Process` и
  `CCamera::ProcessFade` (0x53C11D). При `CCutsceneMgr::ms_cutsceneProcessing` выходит сразу.
  Для игрока в состоянии `PLAYING` при `PEDSTATE_DEAD` (или `PEDSTATE_DIE` с `bIsDyingStuck`):
  `ClearAdrenaline`, `CPlayerInfo::KillPlayer` (0x56E580: состояние 1, `CMessages::AddBigMessage`
  текста `DEAD` на 4000 мс стилем 2, `STAT 0x87`), `GameState = 1`, `TimeOfLastEvent = now`.
- Состояние 1: `CWeaponEffects::ClearCrossHairs`; пока `now − TimeOfLastEvent ≤ 3000` — ничего; в первом
  кадре после 3 с (`prev − TimeOfLastEvent ≤ 3000`) `Fade(2.0, FADE_IN)` в чёрный; пока
  `TheCamera.m_bFading` — ждать. Затем штраф (`bPenaltyForDeathApplies` 0x8A5E48 = 1: −100 $ при
  положительных деньгах и `ClearWeapons`, если нет `m_bFreeHealthCare`), выход из машины, очистка
  сообщений и подсказки, `CRestart::FindClosestHospitalRestartPoint`, `PassTime(720)`,
  `RestorePlayerStuffDuringResurrection` (0x442060: здоровье `m_nMaxHealth`, броня 0, сброс
  розыска, `SetInitialState`, телепорт на точку +1 м, угол из градусов, камера за спину,
  `CHud::ResetWastedText`), затем `Fade(3.0, FADE_OUT)` — если `CRestart::bFadeInAfterNextDeath`,
  иначе флаг снова ставится и затемнение пропускается один раз.
- `CRestart::FindClosestHospitalRestartPoint` (0x460850): разовое `OverrideNextRestart`, точка
  базы миссии, «лишняя» больница с радиусом (по 2D), затем ближайшая из таблицы, у которой
  `STAT_CITY_UNLOCKED (0xB5) ≥ town`; если уровень точки игрока не 0 и уровень больницы другой,
  расстояние ×6. Начальное расстояние 1e7 (у полиции 99999.9). Если ничего не выбрано — выход
  ничего не пишет (у вызывающего остаётся мусор стека).
- `CGameLogic::PassTime` (0x4414C0): беззнаковые деления, по одному `IncrementStat(0x86, 1.0)` и
  дню недели (после 7 — 1) на каждый прошедший день, `CClock::SetGameClock`, `CPickups::PassTime`.
- `CMessages::Process` (0x69EE60): истёкшее (`time + created < now`) переднее сообщение каждого из 7
  стилей уступает место следующему в очереди из 4, у переднего `created = now`.
- `CHud::DrawBustedWastedMessage` (0x58CA50) — последний вызов `CHud::Draw`: при пустом
  `m_BigMessage[2]` сбрасывает «в работе»; в первый кадр сообщения — «в работе», альфа 0, ничего не
  рисует; дальше альфа += `ftol(timeStep · 0.02 · 1000) · 0.4` до 255, готический шрифт, масштаб
  `W/640·2.1`, `H/448·2.1`, по центру, край 3, тень (0,0,0,альфа), цвет HUD 4 (светло-серый),
  `PrintStringFromBottom(W/2, H/2 − H/448·30)`. x87 здесь в PC=24: каждый шаг округляется до float
  (1.0·0.02·1000 = 20, а не 19.99…) — оракул это поймал.

## Что перенесено

| Функция | Адрес | Где |
| --- | --- | --- |
| CRestart::Initialise, Add*RestartPoint, OverrideNextRestart, Cancel, Set/ClearRespawnPoint | 0x460630..0x460840 | `sa::Restart` (`GameLogic.h`) |
| CRestart::FindClosestHospitalRestartPoint / Police | 0x460850 / 0x460A50 | `Restart::FindClosest*` |
| CGameLogic::PassTime | 0x4414C0 | `sa::PassTime` |
| CGameLogic::Update, путь WASTED | 0x442AD0 | `GameLogic::Update` → `GameLogicActions` |
| CPlayerInfo::KillPlayer | 0x56E580 | `GameLogic::KillPlayer` + хост |
| CMessages::AddBigMessage, Process (большие) | 0x69F2B0, 0x69EE60 | `sa::ui::BigMessages` (`Hud.h`) |
| CHud::DrawBustedWastedMessage, ResetWastedText | 0x58CA50, 0x589070 | `Hud::DrawBustedWastedMessage` |
| RestorePlayerStuffDuringResurrection (часть) | 0x442060 | `ResurrectPlayer` (`SaBootstrapPlayerDeath.cpp`) |

Хост: `StepGameLogic` после скриптов на каждом шаге: `PEDSTATE_DEAD` на шаге после `CEventDeath`,
`CCamera::ProcessFade` (затемнение TheCamera теперь одно на игру: `DO_FADE` скриптов и смерть
пользуются `FSaPlayerDeath::Fader`), `GameLogic::Update`, большие сообщения → `FSaInterface`.
Скрипты: `ADD_HOSPITAL_RESTART`, `ADD_POLICE_RESTART`, `OVERRIDE_NEXT_RESTART` идут в
`sa::Restart`; `DoDeathArrestCheck` видит состояние игрока (`PlayerRestarting`).

## Отклонения и не перенесено

- Нет точки больницы (без скриптов или ни одна не открыта) — exe читает мусор стека; порт
  оставляет игрока на месте смерти и пишет предупреждение один раз.
- `AddHospitalRestartPoint` в exe не проверяет число точек (11-я пишет за таблицу); порт не
  добавляет больше 10.
- Не перенесено: арест (`PEDSTATE_ARRESTED`, состояние 2, `BUSTED`), провал/успех миссии (3, 4),
  кооператив, `bIsDyingStuck`, выход из машины при воскрешении (смерть в машине в порту не
  наступает; лог один раз), `CStats::UpdateStatsOnRespawn`, `CPickups::PassTime`, вход/выход интерьера
  (`m_pEnex`), `ClearExcitingStuffFromArea`, `CTheScripts::ClearSpaceForMissionEntity`, одежда,
  `CDarkel`/`CGangWars`, очереди больших сообщений (`AddBigMessageQ`).
- Камера после воскрешения не ставится «за спину» (`SetCameraDirectlyBehindForFollowPed`):
  сбрасывается только интерполяция.

## Проверки

- Оракул `tools/prepare_player_death_oracle.py` → `tests/player_death_comparison.cpp`
  (`-DSA_PLAYER_DEATH_EXE`): 4000 случаев `FindClosest*` (обе таблицы), 2000 `PassTime`, 3000
  `CMessages::Process`, 11 809 кадров `DrawBustedWastedMessage` — 0 расхождений.
  Поломки: 4 из 6 пойманы (×6 → ×5, `> 7` → `>= 7` у дня недели, `>=` → `>` у срока сообщения,
  0.4 → 0.41); две не пойманы и эквивалентны на этих данных (`radius > 0` → `>= 0`: при нулевом
  радиусе 2D-расстояние не меньше нуля; `<` → `<=` у расстояний: равных расстояний нет).
- Поведение: `player_death_behavior` (тайминг 3 с, ожидание затемнения, штраф, бесплатное
  лечение, пропуск затемнения, кат-сцена, точки и город, `PassTime`).
- Сценарии за кадром на exe ветки (cb06f30): `wasted-fall` (без скриптов, `-SaPedDropAt=5,150`):
  смерть 9.9 с, WASTED, затемнение в 12.9 с, точки нет — воскрешение на месте со здоровьем 100.1;
  `wasted-hospital` (со скриптами, падение на 40 с): скрипт `intro` завершён DoDeathArrestCheck,
  воскрешение у County General (2027.77, −1420.52, 16.99, угол 137), часы 19:12. Оба прошли.
- Опция `-SaPedDropAt=<с>,<м>` поднимает игрока на высоту в момент игрового времени (для сценариев).
- Опция `-SaArrestAt=<с>` ставит игроку PEDSTATE_ARRESTED в момент игрового времени: путь BUSTED без копа
  (`police.ru.md`).
- Кадром с оригиналом не сверялось.
