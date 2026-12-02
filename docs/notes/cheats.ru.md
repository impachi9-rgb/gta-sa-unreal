# Читкоды (CCheat)

Ветки `agent/cheats` (распознавание, первые эффекты) и `claude/modest-fermat-b443a5` (эффекты
других систем). Источник истины — дизассемблер gta_sa.exe 1.0 US (`tools/exe_disasm.py`);
gta-reversed (`source/game_sa/Cheat.cpp`) — только карта имён, и в трёх местах она расходится с
exe (см. «Расхождения gta-reversed с exe»).

Файлы: ядро `Source/SaGameCore/Public/Cheat.h`, `Private/Cheat.cpp`; хост
`Source/SaUnreal/Public/SaCheats.h`, `Private/SaBootstrapCheats.cpp`; оракул
`tools/prepare_cheat_oracle.py`; тест `tests/cheat_comparison.cpp`.

## Как в exe

| Что | Адрес |
|---|---|
| `CCheat::AddToCheatString(char)` | 0x438480 |
| вход скриптов (функция строки или переключение флага) | 0x438370 |
| `CCheat::ResetCheats` | 0x438450 (тело 0x1560F40) |
| `CCheat::DoCheats` | 0x439AF0 (тело 0x1566D70), вызов из `CGame::Process` 0x53BFB8 |
| `CCheat::HandleSpecialCheats(row)` | 0x439A10 |
| `CCheat::VehicleCheat(model)` | 0x43A0B0 |
| `HealthCheat` | 0x438D60 |
| `IsZoneStreamingAllowed` | 0x407410 (тело 0x1563A60) |
| `CKeyGen::GetKey` | 0x53CF00, таблица CRC-32 0x8CD068 |
| `m_aCheatFunctions[92]` | 0x8A5B58 |
| `m_aCheatHashKeys[92]` | 0x8A5CC8 |
| `m_CheatString[30]` | 0x969110 |
| `m_aCheatsActive[92]` | 0x969130 |
| `m_bHasPlayerCheated` | 0x96918C |
| клавиши: новые / прошлого кадра (`int16[256]`) | 0xB731A8 / 0xB72F38 |

- **DoCheats** идёт в `CGame::Process` только без пауз CTimer, перед `CClock::Update`,
  `CWeather::Update` и `CTheScripts::Process`: для клавиш 0..255 по возрастанию, если клавиша
  нажата сейчас и не была нажата кадром раньше — `AddToCheatString(код)`.
- **AddToCheatString**: при `CCutsceneMgr::ms_running` (0xB5F851) — выход. Строка сдвигается на
  байт вверх, новая клавиша пишется в `[0]` (самая новая — первая), `[29] = 0`. Если длина ≥ 6:
  копия строки хешируется целиком, затем с отрезанной самой старой клавишей и так до длины 6.
  Хеш — `CKeyGen::GetKey`: CRC-32 от 0xFFFFFFFF без финального инвертирования и без приведения
  регистра (поэтому коды — заглавные буквы, как их даёт клавиатура). Берётся **первая** строка
  таблицы с таким ключом. Затем: `CHud::SetHelpMessage(TheText.Get(флаг уже стоит ? "CHEAT8" :
  "CHEAT1"), true, false, false)`, `CStats::IncrementStat(137, 1.0)`, `m_bHasPlayerCheated = 1`,
  функция строки (или, если её нет, переключение флага), `m_CheatString[0] = 0` (остальные байты
  остаются и вдвигаются обратно следующими клавишами).
- **ResetCheats**: 92 флага в 0, `CWeather::ReleaseWeather`, `ms_fTimeScale = 1`, строка и
  `m_bHasPlayerCheated` в 0.
- Строки 19, 34, 59, 90, 91 имеют ключ 0. Код `JQNTDMH` даёт ключ 0 и попадает в первую из них —
  19 (Rancher). Строки 34 (машины по воде), 59 (пустая функция), 90, 91 с клавиатуры недостижимы;
  90 и 91 переключают скрипты через 0x438370.
  Охраны ключа 0 в exe нет: 0x438510 сравнивает ключ со всеми 92 строками подряд, так что любая
  строка из 6+ клавиш с CRC 0 (известна одна — `JQNTDMH`) запускает строку 19; строка короче 6
  клавиш не хешируется вовсе (0x4384D3), пустая — тоже. Порт делает то же самое; оракул держит
  явные случаи `JQNTDMH` (целиком, после других клавиш, с включёнными флагами 34/59/90/91,
  дописанный последней клавишей) и неполные `JQNTDM`, `QNTDMH`, `JQNTD`; поломку «пропускать
  ключ 0» он ловит (134 расхождения). Сценарий `cheat-jqntdmh`.

## Что сделано в ядре

`sa::Cheats` — состояние одного игрока (без синглтонов): строка, 92 флага, признак «читерил».
`AddToCheatString`, `ApplyCheat`, `ResetCheats`, `DoCheats` и все 65 функций таблицы перенесены
по дизассемблеру. Всё, что функции вызывают или пишут вне CCheat, — методы интерфейса
`sa::CheatGame` (по одному на вызов exe, с адресами в комментариях). Строки названы по тому, что
делает их функция в exe (`sa::cheat::Id`).

Не выполняются в ядре, а отданы хосту целиком: `VehicleCheat` (0x43A0B0, создание машины),
`SuicideCheat` (0x438FF0), `JetpackCheat` (0x439600), обходы пулов в Mayhem (0x439B20),
EverybodyAttacksPlayer (0x439C70) и BlowUpCars (0x439D80), создание прицепа в 0x43A570.
Формула места машины из `VehicleCheat` — `sa::PlaceCheatVehicle` (позиция игрока + forward ×
(радиус + 2), курс + π/2); оракулом она **не** сверена (только тест по дизассемблеру).

## Таблица «чит — состояние»

Итог (2026-12-02, баг 218, квадроцикл): из 92 строк таблицы exe **перенесено 71**, **частично 15**,
**заблокировано 2** (нет системы: EveryoneArmed, AggressiveDrivers), **4** с клавиатуры недостижимы (34, 59 — ключ 0; 90, 91 — только
скрипты). Первая волна (2026-11-23) дала 57 / 15 / 16, до бага 218 было 50 / 14 / 24. Вторая волна:
CarsFly, BoatsFly, EverybodyAttacksPlayer — перенесены; Mayhem, Riot — частично.
Распознавание (строка, CRC, первая строка с ключом, сообщение `CHEAT1`/`CHEAT8`, стат 137,
`m_bHasPlayerCheated`) перенесено для всех и сверено оракулом.

Состояния: «перенесён» — эффект exe есть в игре; «частично» — часть эффекта, остальное названо;
«заблокирован X» — чит распознаётся и ставит флаг, а системы X в порте нет: в лог идёт одно
предупреждение `Cheats: <имя> (row N) recognised, system not ported: ...`. «Проверено»: О — оракул
(`cheat_executable_comparison`: функция строки и все её вызовы наружу), Т — тест ядра
(`cheat_behavior`), С — сценарий за кадром (имя), «сборка» — эффект хоста только собран.

| № | Коды | Имя | Функция exe / читатель флага | Состояние в порте | Проверено |
|---|---|---|---|---|---|
| 0 | LXGIWYL, THUGSARMOURY | WeaponSet1 | 0x4385B0 | перенесён (слоты, патроны) | О, Т, С `cheat-weapons` |
| 1 | KJKSZPJ, PROFESSIONALSKIT | WeaponSet2 | таблица 0x8A5B58 | перенесён | О, Т |
| 2 | UZUMYMW, NUTTERSTOYS | WeaponSet3 | таблица | перенесён | О, Т |
| 3 | HESOYAM, INEEDSOMEHELP | MoneyArmourHealth | 0x438D60 | перенесён: деньги, броня, здоровье, `Fix` машины, байка, вертолёта и самолёта (`CHeli::Fix`, `CPlane::Fix`, aircraft.ru.md) | О, Т, С `cheat-hesoyam-money` |
| 4 | OSRBLHH, TURNUPTHEHEAT | WantedLevelUp | `CheatWantedLevel(min(уровень + 2, 6))` | перенесён (уровень берётся из CWanted порта; полиции нет — `wanted.ru.md`) | О, Т, С `cheat-wanted` |
| 5 | ASNAEB, TURNDOWNTHEHEAT | WantedLevelDown | `CheatWantedLevel(0)` | перенесён | О, Т |
| 6–10 | AFZLLQLL, ICIKPYH, ALNSFMZO, AUIFRVQS, CFVFGMJ | погода | `ForceWeatherNow(1, 0, 4, 16, 9)` | перенесены (5) | О, Т, С `cheat-weather-time` |
| 11 | YSOHNUL, TIMEJUSTFLIESBY | FasterClock | флаг, `CClock::Update` | перенесён | О, Т |
| 12 | PPGWJHT, SPEEDITUP | FastTime | timeScale ×2 до 4 | перенесён | О, Т |
| 13 | LIYOAAY, SLOWITDOWN | SlowTime | timeScale ×0.5 до 0.25 | перенесён | О, Т |
| 14 | AJLOJYQY, ROUGHNEIGHBOURHOOD | Mayhem | 0x439B20; `CPopulation::AddPed` 0x612B5E | частично: типы 4..22 ненавидят 0xFFFFF, каждый пед — типы 4..22, событие ненависти (задача 1000) против ближайшего педа сканера; новые педы — против ближайшего педа пула. Против игрока пед дерётся; драка педа с педом не перенесена (реакции разрешают только педа игрока, бой хоста — только с игроком), оружие гражданских — см. 16 | О (флаг, вызов), Т (`ped_reactions_behavior`), сборка |
| 15 | BAGOWPG, STOPPICKINGONME | EverybodyAttacksPlayer | 0x439C70; конструктор `CPed` 0x5E857C | перенесён: каждый пед-не-игрок ненавидит тип 0 и получает `CEventAcquaintancePedHate(игрок)` с задачей 1000 → `ComputePedThreatResponse` → `CTaskComplexKillPedOnFoot` (или бегство, если драка неуместна); новые педы при включённом флаге — то же. Вооружённой атаки (1002) в порте нет — пед с огнестрелом не стреляет (`ped-combat.ru.md`) | О (флаг, вызов), Т, сборка |
| 16 | FOOOXFT, SURROUNDEDBYNUTTERS | EveryoneArmed | флаг, `CPopulation::AddPed` 0x612779 | заблокирован: выбор оружия перенесён (`sa::CheatCivilianWeapon`: типы 4/5, `rand() % 5` → 22, 5, 25, 31, 35, хост берёт `rand()`), но выдать его некуда — у случайных педов хоста нет оружия, и атаки с огнестрелом (`CTaskComplexKillPedOnFootArmed`) нет; хост пишет это в лог | О, Т |
| 17 | AIWPRTON, TIMETOKICKASS | Tank | `VehicleCheat(432)` | частично: создаётся как автомобиль; башня и пушка Rhino не перенесены | О, Т |
| 18–21 | CQZIJMB, JQNTDMH, PDNEJOH, VPJTQWV | StockCar 1–4 | `VehicleCheat(504, 505, 502, 503)` | перенесены (4) | О, Т |
| 22–25 | AQTBCODX, KRIJEBR, UBHYZHQ, RZHSUEW | Hearse, Lovefist, Trashmaster, Golfcart | `VehicleCheat(442, 409, 408, 457)` | перенесены (4) | О, Т |
| 26 | CPKTNWT, ALLCARSGOBOOM | BlowUpCars | 0x439D80 | перенесён: `BlowUpCar(nullptr, false)` каждой машине (порядок — см. отклонения) | О (вызов), сборка |
| 27 | XICWMD, WHEELSONLYPLEASE | InvisibleCars | флаг | перенесён: `sa::InvisibleCarsRender` — у автомобиля (не вертолёта и не самолёта) рисуются только колёса (рамы 2..7, `CAutomobile::Render` 0x6A2B4B), у лодки ничего (`CBoat::Render` 0x6F0226); хост прячет меши (`ASaVehicle::ApplyHiddenMeshes`) | Т, сборка не проверялась |
| 28 | PGGOMOY, STICKLIKEGLUE | PerfectHandling | флаг; `CAutomobile::ProcessControl` 0x6B1FD4, 0x6B278A, 0x6B2838, 0x6B288A, `ProcessAI` 0x6B498F, `CBike::ProcessControl` 0x6BA5EC | перенесён: центр масс под передней подвеской (у машины игрока его сбрасывает 0x6B4E05), режим 1 `CalculateDriveAcceleration` (и у байка), сцепление ×4, чужим машинам ×1.2/×1.3 и ускорение ×1.4/×1.4, прыжок по гудку (`BoostJumpControl` 0x6A3A60); ветка Vortex (539) и `ProcessSirenAndHorn` не перенесены | О (`vehicle_physics_executable_comparison`, сцены с флагом; ветка чужих машин оракулом не покрыта), сборка |
| 29 | SZCMAWO, GOODBYECRUELWORLD | Suicide | 0x438FF0 | перенесён | О (вызов), сборка |
| 30 | ZEIIVG, DONTTRYANDSTOPME | GreenLights | флаг; `LightForCars1/2` (тела 0x156E5B0, 0x15620D0) | перенесён: оба светофора для машин зелёные (`CarAI::ShouldCarStopForLight`); бунты (`LaRiotsActiveHere`, строка 69) хост подаёт туда же, отрисовка светофоров (`*_Visual`) в порте отсутствует | О, Т |
| 31 | YLTEICZ, ALLDRIVERSARECRIMINALS | AggressiveDrivers | флаг | заблокирован: `CCarCtrl::GenerateOneRandomCar` | О |
| 32 / 33 | LLQPFBN / IOWDLAC | PinkCars / BlackCars | флаги; `CVehicleModelInfo::ChooseVehicleColour` 0x4C8500 | перенесены: `sa::CheatVehicleColour`, новые машины 126 / 0 | О (флаги), Т (цвет), сборка |
| 34 | — | CarsOnWater | ключ 0 | недостижим с клавиатуры | Т |
| 35 | AFSNMSMW, FLYINGFISH | BoatsFly | флаг; `CBoat::ProcessControl` 0x6F1FBA | перенесён: после `ProcessBoatControl` лодка, кроме Skimmer, летит `FlyingControl(FLIGHTMODEL_PLANE_GLIDER, −9999.99…)` — ручки с pad водителя, тяга ×0.1, без ветки «колёса на земле» (`sa::BoatFlyingControl`); полёт самого Skimmer (`FlyingControl(PLANE)`) в порте лодки не перенесён | О (флаг), Т (`vehicles_other_behavior`), сборка |
| 36–38 | BTCDBCB, JYSDSOD, KVGYZQK | Fat, Muscle, Skinny | `SetStatValue(21/23)`, `RebuildPlayer` | перенесены (3): статы и перестройка тела CJ (`RebuildCjBody`) | О, Т, сборка |
| 39 | ASBHGRB, BLUESUEDESHOES | ElvisLives | флаг, педы 82–84 | перенесён: `PedStreaming::StreamPedsIntoRandomSlots` (0x15703E0), зона перестаёт грузить педов (`IsZoneStreamingAllowed` в `StreamZoneModels`, `PedIsAcceptableInCurrentZone`, `ChooseCivilianOccupationForVehicle`) | О, Т, сборка |
| 40 | BGLUAWML, ATTACKOFTHEVILLAGEPEOPLE | VillagePeople | флаг, 5 моделей, строки 15, 16 | частично: педы темы и нападение на игрока (строка 15); оружие у всех — строка 16 (заблокирована) | О, Т, сборка |
| 41 | CIKGCGX, LIFESABEACH | BeachParty | флаг, педы, одежда, погода 0 | перенесён: погода, одежда CJ и тело, педы темы, машины темы — группа читов в трафике (`sa::CheatCarGroup`, см. «Машины тем») | О, Т |
| 42 | MROEMZH, ONLYHOMIESALLOWED | Gangs | флаг, 8 моделей банд | перенесён: 8 моделей банд в слоты педов (как ElvisLives) | О, Т, сборка |
| 43 | BIFBUZZ, BETTERSTAYINDOORS | GangLand | флаг, `m_bOnlyCreateRandomGangMembers` | частично: флаг читают `StreamZoneModelsGangs`, `PickGangToCreateMembersOf` и теперь выбор машин трафика (`ChooseModel` 0x424D49); `CPopulation::m_bOnlyCreateRandomGangMembers` не перенесён | О |
| 44 | AFPHULTL, NINJATOWN | Ninja | флаг, педы, чёрные машины, катана | перенесён: катана, чёрные машины, педы темы, машины темы — группа читов в трафике (`sa::CheatCarGroup`, см. «Машины тем») | О, Т |
| 45 | BEKKNQV, LOVECONQUERSALL | LoveConquersAll | флаг, педы, одежда gimpleg | перенесён: одежда, тело, педы темы | О, сборка |
| 46 / 47 | BGKGTJH / GUSNHDE | AllCarsAreShit / Great | флаг, `ReclassifyLoadedCars` | перенесены (2): группа 30 / 31 в `StreamOneNewCar` и в выборе загруженных машин (см. «Машины тем») | О, Т |
| 48 | RIPAZHA, CHITTYCHITTYBANGBANG | CarsFly | флаг; `CAutomobile::ProcessFlyingCarStuff` 0x6A8500 | перенесён: автомобиль со статусом 0/3/8, который движется, летит `FlyingControl(FLIGHTMODEL_PLANE, −9999.99…)` с ручками pad (`sa::AutomobileFlyingCarStuff`), handling полёта — `GetFlyingPointer` его строки (первая строка `$` для обычной машины); трафик летит с нулевыми ручками, как в exe | О (`vehicle_physics_executable_comparison`, 8 сцен с флагом 0x969160), Т, сборка |
| 49 | JHJOECW, CJPHONEHOME | HugeBunnyHop | флаг, `CBmx::LaunchBunnyHopCB` | перенесён | О |
| 50 | JUMPJET | Flyboy | `VehicleCheat(520)` | частично: Hydra создаётся (класс plane); веток модели 520 (вертикальная тяга) в порте самолёта нет | О, Т, сборка |
| 51 | KGGGDKP, IWANTTOHOVER | Vortex | `VehicleCheat(539)` | частично: создаётся как самолёт; веток Vortex (ховеркрафт) в порте самолёта нет | О, Т, сборка |
| 52 | JCNRUAD | SmashNBoom | флаг, `CAutomobile::VehicleDamage` | перенесён: `CarDamageWorld::smashNBoom` | О, сборка |
| 53 | COXEFGU | AllCarsHaveNitro | флаг; `CAutomobile::ProcessControl` 0x6B19B7 | частично: `bNosInst` и 101 заряд, `NitrousControl` 0x6A3EA0 (огонь/ИИ включает, -1 за ~1000 шагов, перезарядка), ускорение ×2; пламя (`DoNitroEffect`) не рисуется | О (сцены с флагом), сборка |
| 54 | BSXSGGC | CarsFloatAwayWhenHit | флаг; `CPhysical::ApplyCollision` 0x54A155 | перенесён: машина (не миссионная), столкнувшаяся с машиной игрока, теряет `bApplyGravity`; только машины под своей физикой (`Body::car`); «миссионные» — машины скриптов хоста | О (флаг), сборка |
| 55 | XJVSNAJ, NIGHTPROWLER | Midnight | флаг, 00:00:00 | перенесён | О, Т, С `cheat-weather-time` |
| 56 | OFVIAC, DONTBRINGONTHENIGHT | Dusk | флаг, 21:00:00 | перенесён | О, Т |
| 57 | MGHXYRM, SCOTTISHSUMMER | Storm | погода 16, Rain = Wind = 1 | перенесён | О, Т |
| 58 | CWJXUOC, SANDINMYEARS | Sandstorm | погода 19 | перенесён | О, Т |
| 59 | — | Predator | `ret`, ключ 0 | недостижим | Т |
| 60 | LFGMHAL, KANGAROO | MegaJump | флаг, `CTaskSimpleJump::Launch` | перенесён | О |
| 61 | BAGUVIX, NOONECANHURTME | InfiniteHealth | флаг, `ComputeWillKillPed` | перенесён | О, Т |
| 62 | CVWKXAM, MANFROMATLANTIS | InfiniteOxygen | флаг, `HandlePlayerBreath` | перенесён | О |
| 63 | AIYPWZQP, LETSGOBASEJUMPING | Parachute | `GiveWeapon(46)` | частично: парашют выдаётся; прыжок ведут скрипты `player_parachute.scm` — их команды перенесены в VM, хост отвечает только за педа игрока, объект парашюта — умолчания (aircraft.ru.md) | О |
| 64 | YECGAA, ROCKETMAN | Jetpack | 0x439600 | портирован: `CTaskSimpleJetPack` (`JetPack.h`, оракул `jetpack`), хост `SaBootstrapJetPack.cpp`; чего нет — docs/notes/jetpack.ru.md | О (вызов) |
| 65 | AEZAKMI, IDOASIPLEASE | NotWanted | `CheatWantedLevel(0)`, флаг | перенесён: флаг — `WantedWorld::doAsIPleaseCheat` (`SetWantedLevel` 0x562470 выходит) | О, С `cheat-toggle-not-wanted` |
| 66 | LJSPQK, BRINGITON | Wanted | `CheatWantedLevel(6)` | перенесён | О, С `cheat-toggle-not-wanted` |
| 67 | IAVENJQ, STINGLIKEABEE | MegaPunch | флаг | перенесён | О |
| 68 | AEDUWNV, IAMNEVERHUNGRY | NeverGetHungry | флаг | перенесён: флаг читает `Stats::WorkOutEnergyFromHunger` (0x56E610, docs/notes/stats.ru.md) | О |
| 69 | IOJUFZN, STATEOFEMERGENCY | Riot | флаг, `CGameLogic::LaRiotsActiveHere` 0x441C10 | частично: `sa::LaRiotsActiveHere` (игрок не выше z 950 — чит; бунты скриптов 0xB72958 в порте не ведутся) читают светофоры трафика (`LightForCars1/2`), `CPopCycle::UpdatePercentages` (плотность и банды, свет бунта), огни сущностей (корона `ProcessLightsForEntity`) и бантер радио; не перенесены читатели в сканере знакомств (0x606CC2: драки бунта), `AddToPopulation`, `PlaceCouple`, `GenerateRandomCars`, `CPlane` (генерация), `CFireManager::Update`, эмбиент, вид светофоров, `LookForChatPartners` | О, Т, сборка |
| 70 | PRIEBJ, CRAZYTOWN | Funhouse | флаг, педы, одежда, погода 0, heat haze | перенесён: погода, одежда и тело, марево (`HeatHazeRenderInputs::scriptHeatHaze`), педы темы, машины темы — группа читов в трафике (`sa::CheatCarGroup`, см. «Машины тем») | О, Т, сборка |
| 71 | MUNASEF, TAKEACHILLPILL | Adrenaline | флаг; пикап адреналина / сброс бита | перенесён: `GivePlayerGoodiesWithPickUpMI(адреналин)` порта пикапов; при выключении — бит 2 `m_nPlayerFlags` | О, сборка |
| 72 | WANRLTW, FULLCLIP | InfiniteAmmo | флаг, `CWeapon::Fire` | перенесён | О |
| 73 | OUIQDMW, IWANNADRIVEBY | Driveby | флаг, `GiveDelayedWeapon(28, 150)` | частично: Micro SMG через `CPed::GiveDelayedWeapon` порта пикапов; свободный прицел водителя (`CTaskSimpleGangDriveBy`) не перенесён | О, сборка |
| 74 | THGLOJ, GHOSTTOWN | ReducedTraffic | флаг; `CCarCtrl::ChooseModel` 0x424D0C, `AddToPopulation` 0x614783 | перенесён: машина трафика — 1 из 100 (`PopCycle::ChooseCarModel` emptyStreets), пешеходов нет | О, Т |
| 75 | FVTMNBZ, HICKSVILLE | CountrysideInvasion | флаг, педы, одежда | перенесён: одежда, тело, педы темы, машины темы — группа читов в трафике (`sa::CheatCarGroup`, см. «Машины тем») | О, Т |
| 76–78 | SJMAHPE, BMTPWHR, ZSOXFSQ | WannaBeInMyGang, NoOneCanStopUs, RocketMayhem | флаги; 0x609380, `MakeThisPedJoinOurGroup` 0x60C840, `GiveWeaponWhenJoiningGang` 0x5E8BE0 | частично (3): вербовка любого педа под прицелом мыши (`ProcessGroupBehaviour` 0x60D350), до семи сверх лимита уважения, оружие при вступлении 30 / 35 / 22 по 200 патронов, следование и места в машине (`player-group.ru.md`); не перенесены захват цели без мыши (`m_pTargetedObject`), бой последователей с педом (они бегут к цели), блип, `CEventNewGangMember` | О, Т (оракул `player_group`) |
| 79 / 80 | OGXSDAG / EHIBXQS | MaxRespect / MaxSexAppeal | флаги CStats | перенесены (2): `UpdateRespectStat`, `UpdateSexAppealStat` | О |
| 81–83 | VKYPQCF, NCSGDAG, VQIMAHA | Stamina, WeaponSkills, VehicleSkills | `SetStatValue(...) = 1000` | перенесены (3) | О, Т |
| 84 | OHDUDE | Apache | `VehicleCheat(425)` | перенесён: Hunter создаётся (класс heli) | О, Т, С `cheat-vehicle-heli` |
| 85 | AKJJYGLC, FOURWHEELFUN | Quad | `VehicleCheat(471)` | перенесён (2026-12-02): `CQuadBike` — автомобиль со строкой байка, его `ProcessControl`, `ProcessControlInputs`, `ProcessAI` сверены оракулом (`quad-bike.ru.md`); анимации седока и руль не перенесены | О, Т, О `--quad-scenes`, С `cheat-quad-weapons-weather`, `quad-drive` (не запускались) |
| 86 | AMOMHRER, HITTHEROADJACK | Tanker | `VehicleCheat(514)` + 0x43A570 | частично: тягач; прицеп `CTrailer` (584) не перенесён | О, Т |
| 87 | EEGCYXT, ITSALLBULL | Dozer | `VehicleCheat(486)` | перенесён | О, Т |
| 88 | URKQSRK, FLYINGTOSTUNT | StuntPlane | `VehicleCheat(513)` | перенесён (класс plane) | О, Т |
| 89 | AGBDLCID, MONSTERMASH | MonsterTruck | `VehicleCheat(556)` | частично: `CMonsterTruck` создаётся как `CAutomobile` (отклонение) | О, Т, С `cheat-monstermash` |
| 90, 91 | — | Script90/91 | флаги скриптов | только через `ApplyCheat` | Т |

Строки «заблокирован» — материал для багов координатора: система, которой нет в порте, названа в
каждой.

## Хост

- Клавиши: каждый кадр `FSaCheats::PollKeys` собирает нажатые буквы (кодами заглавных), цифры
  и пробел; на игровом шаге (`SimulationStep`, перед `Clock.Update`, как в `CGame::Process`) они
  уходят в `AddToCheatString`. Пока открыто меню паузы, клавиши не берутся.
- Сообщение «Cheat activated» / «Cheat deactivated» (GXT `CHEAT1` / `CHEAT8`) — окно подсказки
  `CHud::SetHelpMessage(text, true, false, false)` порта (`Interface->Help`); стат 137
  (`STAT_TIMES_CHEATED`) — `IncrementPlayerStat` (CStats порта).
- `VehicleCheat` создаёт классы `car`, `heli`, `plane`, `quad` (и `mtruck` как автомобиль): в exe
  (0x43A162) вертолёт, самолёт и квадроцикл создаются своими конструкторами и ставятся на дорогу
  как автомобиль (`PlaceOnRoadProperly` 0x6AF420, тип 0); `trailer` (`CTrailer`) отказывается с
  предупреждением.
- Флаги, которые хост подаёт в перенесённый код других систем: `WantedWorld::doAsIPleaseCheat`
  (65), `CarDamageWorld::smashNBoom` (52; машина спрашивает `SaCheatActive`), цвета PinkCars и
  BlackCars в `ASaVehicle` (`sa::CheatVehicleColour`), `HeatHazeRenderInputs::scriptHeatHaze`
  (`FunhouseCheat`), `MaxRespect`/`MaxSexAppeal` в статах, `GangLand` в потоковой загрузке банд.
- Одежда (`SetPlayerClothes`) пишет `CPedClothesDesc` мира магазинов, `RebuildPlayer` вызывает
  `RebuildCjBody` (тело по одежде и статам 21/23). Отложенное оружие и адреналин — через
  `PickupGiveDelayedWeapon`, `PickupGiveAdrenaline`, `PickupClearAdrenaline`
  (`SaBootstrapPickups.cpp`); без `-SaContentRoot` — предупреждение.
- `-SaCheat=<код>[,<код>]` вводит код по одной клавише за шаг начиная с `-SaCheatAt=<секунды>`
  (3 по умолчанию). Лог: `LogSaCheats`.
- Флаги в перенесённый код: `megaJumpCheat`, `infiniteOxygenCheat`, `infiniteHealthCheat`,
  `megaPunchCheat` (поля между шагами), `adrenalineCheat`, `infiniteAmmoCheat`, `hugeBunnyHop`
  (по строке в местах, где собираются входы), три флага часов в `Clock.Update`.
- Вставки в общие файлы: `SaBootstrapGameMode.h/.cpp` (член `Cheats`, 5 мест), по одной строке в
  `SaBootstrapWeapons.cpp`, `SaBootstrapVehicle.cpp`, `SaInterface.h/.cpp` (деньги в HUD),
  `SaScriptWorld.h/.cpp` (`Money`, `AddMoney`), `Weather.h` (`SetRainAndWind`).

## Баг 218: системы, которые разблокировали читы

Заблокированные строки сгруппированы по недостающей системе; перенесены группы по числу читов и
размеру.

- **Трафик и светофоры.** `CTrafficLights::LightForCars1/2` возвращают зелёный при флаге 30
  (`CarAIInputs::greenLights`, `ShouldCarStopForLight`). ReducedTraffic: машины — уже перенесённая
  ветка `emptyStreets` в `PopCycle::ChooseCarModel` (хост теперь её подаёт), педы —
  `PopulationInputs::reducedTraffic` в начале `AddToPopulation`. Хост подаёт и GangLand в выбор
  машин трафика (0x424D49), чего раньше не делал.
- **Физика автомобиля.** PerfectHandling и AllCarsHaveNitro — флаги `VehicleFrameInput`;
  `BoostJumpControl` (0x6A3A60, exe четыре раза проверяет сжатие колеса 0 — сохранено) и
  `NitrousControl` (0x6A3EA0, `tireTemperature` = `m_fNitroValue`) перенесены в
  `VehiclePhysicsControl.cpp`. `VehiclePadInput` получил `hornJustDown`, `carGunFired`,
  `lookBehind`. CarsFloatAwayWhenHit — `VehiclePhysicsWorld::carsFloatAwayWhenHit` в
  `ApplyCollisionTwo`; `VehiclePhysicsState::playerVehicle/missionVehicle` берутся из входа шага
  (`notPlayerVehicle` у трафика и машин скриптов, `missionVehicle` у машин скриптов — это меняет
  и ветер у вертолётов и самолётов скриптов, как в exe).
- **Педы темы.** `PedStreaming::StreamPedsIntoRandomSlots` (0x15703E0) и запрет
  `StreamZoneModels` при теме (0x40A575). Хост подаёт `IsZoneStreamingAllowed` в
  `CivilianOccupationInputs::zoneStreamingAllowed` и `TrafficOccupantInputs`. **Поведение без
  читов тоже меняется:** поле по умолчанию было `true` и хост его не задавал, поэтому фильтр рас
  зоны (`PedIsAcceptableInCurrentZone`) не действовал никогда; теперь он действует, как в exe.
- **Оракул.** `prepare_vehicle_oracle.py` добавляет 12 сцен (`--cheat-scenes`) с флагами
  0x96914C/0x969165 и гудком/огнём раз в 47 кадров; `NitrousControl` больше не пропускается
  (пропускаются `DoNitroEffect` и `RemoveUpgrade`). Машина оракула — машина игрока, ветка «чужим
  машинам ×1.2» оракулом не покрыта.

Осталось заблокированным (6; Jetpack перенесён, docs/notes/jetpack.ru.md): EveryoneArmed (у случайных педов нет оружия, нет атаки с
огнестрелом); WannaBeInMyGang, NoOneCanStopUs и RocketMayhem теперь частично (вербовка в
`player-group.ru.md`);
AggressiveDrivers (ветка «безрассудного водителя»
`GenerateOneRandomCar` 0x430921/0x431DEF: старт на дальнем узле, физика, стиль 2, круиз +10,
флаг водителя 0x800, `CreatePoliceChase`); InvisibleCars (`CAutomobile::Render` 0x6A2B4B, лодки);
AllCarsAreShit/Great (`ReclassifyLoadedCars`); Quad (`CQuadBike`). NeverGetHungry с
переносом голода (`Stats::WorkOutEnergyFromHunger`) больше не заблокирован.

- **Полёт машин и лодок (CarsFly, BoatsFly).** Обе ветки зовут уже перенесённую модель самолёта
  `FlyingControl` (`PlaneFlyingControl`) с маркерами −9999.99: ручки читаются с pad водителя
  (`PlaneFlyingControlsFromPad`: руль /128, тангаж /128 или `−GetCarGunUpDown`/128 при |ган| > 1,
  `(газ − тормоз)/255`), крен берёт масштабированный руль (0x6D9377). `PlaneFlyingInputs` получил
  `plane` (счётчик сваливания и подъём с выпущенным шасси только у `IsSubPlane`, 0x6D96DE,
  0x6D974F), `automobile` (ветка «на земле» только у `m_nVehicleType == 0`, 0x6D8E05) и `glider`
  (тяга ×0.1, 0x6D8FC6). `VehiclePadInput::carGunUpDown` — `CPad::GetCarGunUpDown` (0x53FC10).
  Хост кладёт `GetFlyingPointer` каждой машины и лодки в `plane.handling` (у exe —
  `m_pFlyingHandlingData` конструктора) и подаёт флаги 0x969160 / 0x969153 игроку, трафику и
  машинам скриптов. Оракул `prepare_vehicle_oracle.py --fly-scenes` (8 сцен, `GetCarGunUpDown`
  подменён) — совпадение полное; три поломки (флаг игнорируется, газ /256, крен от `roll`) он
  поймал все три. Полёт лодок оракулом не сверен (оракула лодок с флагом нет), только тестом.

- **Педы (Mayhem, EverybodyAttacksPlayer, Riot, EveryoneArmed).** Ядро: `PedCheats.h`
  (`SetAsAcquaintance` 0x608DA0, `CheatPedAttacksPlayer`, `MayhemPedTypes`, `CheatPedMayhem`,
  `CheatCivilianWeapon`), событие `CEventAcquaintancePedHate` (тип 36, приоритет 26 — 0x420FD0,
  не временное, `AffectsPed` 0x4AFA30: знакомый есть, пед не горит, оба живы, не в одной группе;
  `TakesPriorityOver` 0x4AF8F0: против своего типа побеждает только знакомый-игрок) в группе
  событий педа, ответ `ComputePedThreatResponse` 0x4C19A0 (`PedCombat.h`: 1000 — драка или
  бегство как у урона, 412/413 — `Cower`/`HandsUp(5000)`, 911 — бегство, остальные задачи —
  `NotPorted`), `GameLogic.h::LaRiotsActiveHere`. Задача 1000 ставится до `CEventGroup::Add`,
  поэтому `ComputeResponseTaskType` (0x4B56C4: только при 200) решение не спрашивает, а три
  `ComputeResponseTaskOfType` берут свои `rand()`. Хост: `SaBootstrapPedCheats.cpp` — обход
  случайных педов (в exe — пул с последнего слота; у порта порядок `TMap`, он меняет только
  порядок `rand()`), ближайший пед сканера берётся в момент чита в радиусе max(15, зрение) —
  период сканера (`CEntityScanner` 0x5FFA20) не перенесён; ветки нового педа идут после
  `SetupAmbientPedReactions` (в exe ветка конструктора `CPed` — до выбора decision maker).
  `PedThreatState` получил `alive`, `group`; `PedReactionProfile` — `onFire`, `group`,
  `wantedByPolice` (хост их пока не заполняет: по умолчанию живой, вне группы, не горит).

## Отклонения от exe (явные)

- Клавиши: в строку идут только буквы, цифры и пробел; в exe — все 256 «стандартных» клавиш
  (прочие могут лишь разорвать код).
- `m_nMaxHealth` — из статов (`GetFatAndMuscleModifier(9)`), `m_nMaxArmour` — 100: CPlayerInfo не
  перенесён.
- Деньги в HUD набегают как в exe (баг 89, `docs/notes/money.ru.md`); сам `m_nMoney` хоста
  (скрипты, читы) пределом 999999999 не ограничивается.
- MONSTERMASH (баг 84): exe создаёт `CMonsterTruck` (0x6C8D60; свои `ProcessSuspension` 0x6C83A0,
  `SetupSuspensionLines` 0x6C7FB0, `ProcessEntityCollision` 0x6C8AE0, `PreRender` 0x6C7DE0). Класс не
  перенесён, поэтому модель класса `mtruck` создаётся как `CAutomobile` со своей строкой handling
  (MTRUCK_A) — подвеска и колёса обычной машины. Лог один раз:
  `CMonsterTruck is not ported ... made as a CAutomobile`; `-SaNoMonsterTruckAsCar` отказывает, как
  раньше. Раньше чит молча не создавал ничего: класс `mtruck` отсекался проверкой `car`, а загрузчик
  glb (`SaLoadVehicleModel`) — тип `monsterTruck`. Та же опция действует и на `CREATE_CAR` скриптов
  с моделями 444/556/557. Сценарий `cheat-monstermash` за кадром: `vehicle monstera (556) at 0.00
  5.97 3.62` (exe ветки); езда на нём не проверялась.
  Баг 98: подтип 1 (`VEHICLE_MTRUCK`) теперь задан (`VehiclePhysicsState::subTypeOverride`) — колёса
  шириной с радиус (`UpdateWheelMatrix` 0x6AA5A8) и двери у дороги (`GetPositionToOpenCarDoor`
  0x64E94F); сценарий `monster-enter` за кадром не запускался; `vehicle-bugs-98.ru.md`.
- `VehicleCheat`: машина создаётся как припаркованная машина скриптов (`ScriptSpawnCar`), только
  классы `car`, `heli`, `plane` из VEHICLES.IDE (и `mtruck` — см. выше); вместо `CAutomobile::PlaceOnRoadProperly` — земля под точкой плюс
  глубина бокса коллизии; `ClearSpaceForMissionEntity`, статус ABANDONED и замок дверей не
  выставляются; предел «больше 50 машин в пуле» считается по машинам хоста.
- Запросы CStreaming (`RequestModel`, `LoadAllRequestedModels`, `SetModelIsDeletable`) в хосте
  пустые: модели оружия хост грузит сам.
- Второй игрок не поддержан.
- BlowUpCars: exe идёт по пулу машин с последнего слота; у порта пула нет, машины взрываются в
  порядке акторов мира (`TActorIterator`) — меняется только порядок взрывов и звуков.
- PinkCars/BlackCars действуют на машины, чей цвет выбирается по модели (`ColourIndex < 0`);
  машина с заданным цветом (сохранение, парковка) берёт свой. В exe цвет чита получает каждая
  новая машина, а скрипт перекрашивает её уже после конструктора.
- Шаг читов стоит перед часами, но после шага мира (порядок `SimulationStep` хоста), а не до
  него: флаг начинает действовать со следующего шага.

## Расхождения gta-reversed с exe

- Поиск строки таблицы: в exe первая совпавшая, в gta-reversed — последняя.
- `eCheats`/таблица gta-reversed сдвинуты относительно таблиц exe в строках 43..89.
- FunhouseCheat, NinjaCheat, VillagePeopleCheat: ветки «включён / выключен» в gta-reversed
  перевёрнуты; AdrenalineCheat при выключении в exe снимает бит 2 флагов CPlayerPedData.

## Проверка

```powershell
cmake -S . -B build/headless -A x64 "-DSA_CHEAT_EXE=<gta_sa.exe 1.0 US>"
cmake --build build/headless --config Release --target cheat_comparison
ctest --test-dir build/headless -C Release -R cheat --output-on-failure
```

- `cheat_behavior` — без exe: каждая известная строка-код (173 строк) запускает свою строку
  таблицы; порядок клавиш, первая строка с ключом 0, сообщения, сброс, зависимости тем.
- `cheat_executable_comparison` — оракул Unicorn: 4007 случаев (4000 случайных: флаги, строка, состояние
  игрока; 7 явных для `JQNTDMH`), 204885 клавиш, 8113 срабатываний, 36644 вызова наружу; сравниваются сработавшая
  строка, все 92 флага, 30 байт строки, timeScale, часы, Rain/Wind, деньги, здоровье, броня,
  здоровье машины и порядок вызовов. Совпадение полное.
- В игре без окна: `... -RenderOffscreen -SaPed -SaContentRoot=<content> -SaCheat=HESOYAM`,
  в логе строки `Cheats: MoneyArmourHealth (row 3) ran`, `Cheats: money 250000`.

- `cheat_behavior` проверяет и `sa::CheatVehicleColour`; три намеренные поломки (ширина счётчика
  цветов, порядок чёрный/розовый, цвет 126) тест поймал все три.
- Сценарии за кадром (`tools/scenarios.json`, `covers` `Source/*Cheat*`): `cheat-hesoyam-money`,
  `cheat-wanted`, `cheat-monstermash`, `cheat-weapons`, `cheat-weather-time`, `cheat-vehicle-heli`,
  `cheat-toggle-not-wanted`; у новых `nogpu` не замерялся.

Не проверено в игре (только сборка): SmashNBoom, BlowUpCars, Adrenaline, Driveby, одежда тем,
FAT/MUSCLE/SKINNY с перестройкой тела, розовый/чёрный трафик, марево Funhouse; полёт
Hunter/Hydra/Vortex/Stunt после создания; ввод с клавиатуры.

## Машины тем, невидимые машины (сессия авиации и читов)

- **Машины тем** (`CarCtrl.h`): `sa::CheatCarGroup` — порядок проверок тела
  `CStreaming::StreamOneNewCar` (0x1563B41..0x1563BAD) и `IsCarModelNeededInCurrentZone`
  (0x15704AF..0x1570549): BeachParty → группа 4, CountrysideInvasion → 3, AllCarsAreShit → 30,
  AllCarsAreGreat → 31, Ninja → 32, Funhouse → 33. С группой `StreamOneNewCar` грузит только
  `ChooseCarModelToLoad(группа)` (0x1563CBB). `sa::CarGroupHasModel` =
  `CPopulation::DoesCarGroupHaveModelId` (0x406F50, тело 0x15642E0). `ReclassifyLoadedCars` в exe
  переносит загруженные машины не из группы в «неподходящие», и `ChooseModel` берёт только
  подходящие; хост вместо перестройки списков отбирает загруженные машины группы на каждом выборе
  трафика (`SaBootstrapTraffic.cpp`) в порядке своего `LoadedCars`. Без темы «подходящие для зоны»
  по-прежнему не ведутся (все загруженные). Оракулом не сверено (тела в защищённой части exe),
  только тест `cheat_behavior` (`FlagReaders`).
- **InvisibleCars** (`Cheat.h`): `sa::InvisibleCarsRender`; хост — `SetHiddenInGame` вместе с
  альфой затухания. «Только первый атомик» колеса не различается (у колёс хоста один меш).
- Осталось заблокированным (2): EveryoneArmed, AggressiveDrivers — см. таблицу и раздел ниже.
  Quad перенесён 2026-12-02 (`quad-bike.ru.md`).

### EveryoneArmed (16): что нужно (передача, 2026-12-02)

Выбор оружия есть (`sa::CheatCivilianWeapon`), не хватает стрельбы педов. Ветка 1002
`CTaskComplexKillPedOnFoot::CreateSubTask` (0x625E70) ведёт в `CTaskComplexKillPedOnFootArmed`:
`CreateFirstSubTask` 0x62BF00 (укрытие `CCover::FindAndReserveCoverPoint`, утка
`SetTaskDuckSecondary(6000)`, выбор между 0x3FC — `CTaskSimpleGunControl` или
`CTaskSimpleThrowControl` для метательного, 0x38B — сближение `CTaskComplexSeekEntity`, 0xCA/0xCB —
стоять), `CreateSubTask` 0x626FC0 (обход цели по `GetIsLineOfSightClear` слева/справа на 0x858CE8),
`ControlSubTask` 0x62CCE0 (утка по шансу, стрейф `ControlGunMove` 0/1/2/3 раз в 2.5 с, дистанция
`CWeaponInfo` +4 ×0x858B8C, повтор через 4..8 с), `LineOfSightClearForAttack` 0x621500,
`IsPedInLeaderFiringLine` 0x621300. Плюс стрельба ИИ: `CTaskSimpleGunControl` (0x61F3A0…) и
`CTaskSimpleUseGun` для чужого педа, выстрел `CWeapon::Fire` от педа по игроку с уроном игроку —
сейчас хост стреляет только за игрока, пули педов не доставляются (`ped-combat.ru.md`). Пока этого
нет, выдача оружия случайным педам ухудшила бы бой: `weaponMelee` стал бы ложным, и задача 1002
кончалась бы `NotPorted` вместо драки. Поэтому чит по-прежнему пишет одно предупреждение.

### AggressiveDrivers (31): что нужно (передача)

Флаг 0x96914F читают три места `CCarCtrl::GenerateOneRandomCar` (0x430050), и все ведут в ветку,
которой в порте нет (`CarCtrl.cpp` пропускает её намеренно, комментарий у 0x430943):
- 0x43091E..0x43093B: машина не полиция (тип ≠ 13) и не из особых флагов — при
  `GetRandomNumberInRange(0, 200)` = 0 (BMX 50, тип 2 — 10) **или флаге** старт у дальнего
  узла (`[ESP+0x47] = 1`, доля 1.0); со флагом — всегда;
- 0x431D09: с флагом `CreatePoliceChase` (0x42C2B0) не ждёт таймера 0x9690BC; при успехе таймер
  = 240..480 (бунт) или 600..1200;
- 0x431D7D..0x431E4F (машина «с дальнего узла»): у моделей 463/461/521/522/581/586 без бунта
  1 из 7 — `CreateConvoy`; иначе водитель и пассажиры, статус физики (0x36 = 3), стиль
  вождения 2 (+0x3B9), круиз + 10 (+0x3D0, ftol), скорость вдоль курса (0x41CCB0, 0.02); у
  0x431E90 — флаг водителя 0x800.
Нужны: старт не на рельсах (`CarRails::PlaceNewCar` даёт только рельсы), колонна, погоня.
