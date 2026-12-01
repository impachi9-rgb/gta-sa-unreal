# N0: аудит минимального SA-MP-клиента 0.3.7-R1 и локального сервера

Дата: 2026-11-09. Ветка `agent/n0-audit` от `main` 8ce9cd8. Этап N0 из
`docs/roadmap.ru.md` («Ранняя сетевая ветка», пункт 7 первого пакета задач).
Сетевого кода в `Source/` нет; добавлен только инструмент чтения
`tools/samp_dll_refs.py`.

Ничего не запускалось (ни samp-server, ни клиент, ни игра) и ничего не
скачивалось. Локальные бинарники читались статически. Тексты исходников open.mp
прочитаны через GitHub API в scratchpad сессии и в проект не скопированы.

## Метки происхождения

| Метка | Значение |
| --- | --- |
| **[bin]** | проверено дизассемблером по локальному R1 `samp.dll` или `samp-server.exe` (адрес указан) |
| **[bin-R3]** | проверено по R3-1 `samp.dll`, потому что в R1 этот код скрыт протектором (см. §1.3) |
| **[omp]** | open.mp: `openmultiplayer/open.mp` 72bf89ce4c81 (MPL-2.0), RakNet-форк `openmultiplayer/RakNet` 64d8ddb14d33 (лицензия RakNet 2.52, см. риски), `open.mp-network` dc3eac9d5dc3 (MIT), `open.mp-sdk` 08cc69a32d96 |
| **[sapi]** | SAMP-API (BlastHack), `%SA_REFS_DIR%\SAMP-API` 6d4db99ab41f, MIT |
| **[mod_sa]** | mod_s0beit_sa, `%SA_REFS_DIR%\mod_sa-master`, GPLv3: только справка, код не переносить |
| **[gr]** | gta-reversed afbc26d7: только имена адресов gta_sa.exe |

Всё без метки [bin]/[bin-R3] не сверено с бинарником и требует проверки в N1
на живом локальном сервере.

## 1. Ревизия и хэши

### 1.1 Клиент

| Файл | SHA-256 | Размер | Примечание |
| --- | --- | --- | --- |
| `samp.dll` 0.3.7-R1 | `7e30f3c9cd99d5e2932410f486e8139affa2dad19bd65ad9c328f6a4071943f7` | 2 199 552 | PE timestamp 2015-05-01 03:35:22 UTC; ImageBase 0x10000000; entry RVA 0x31DF13 (в `.poop2`) |
| `samp.dll` 0.3.7-R3-1 (сравнение) | `9c9b2cc31a4ced6967420b1880c096b5c4e7630e227aa379be4019c21b6fddc1` | 1 204 224 | 2018-12-08; entry 0xCC4D0; без протектора |
| `samp.dll` 0.3.7-R5-1 (сравнение) | `b72b5dbe725f81864ca3f78bc7063bda56cc05fc7188af822fa7a754432553a2` | 1 204 224 | 2022-11-14; entry 0xCBC90 |
| `samp.exe` (лаунчер) | `f7c4372c8545121938230ae0c9f1d9bd297836e8ad37afa710ee93f2c4791ade` | 412 672 | `modpacks\samp` |
| `samp_debug.exe` | `f64d11680442cea5940614177b5ecff866e1e45c07a95cd5564327a94e8101d3` | 147 456 | `modpacks\samp` |
| `samp.saa` | `596895c61a70f558a9ad6b9b44cb5c9ac4b374e95ee2266ac9c88585898f8ae7` | 2 689 408 | одинаков в `modpacks\samp` и `perf lab glb` |
| `SAMP\SAMP.img` | `7755badde82981616e6cdfe7f4be37ded413979f7c881e35ad63b758ca787d2f` | 47 261 696 | модели SA-MP-объектов |
| `SAMP\SAMP.ide` | `dd66aa822943526dffe0f80af88547615672c9bb6e9f3fcfde6d6f8b860f93f5` | 89 347 | |
| `SAMP\SAMP.ipl` | `a0c31a4593de2ffe6dc734eae06c3794dcec985f53a4e985f6b895789847a26d` | 2 291 | |
| `SAMP\SAMPCOL.img` | `aa6dabfb4b38e3b79949bbb3aa4f90c7e4fd3909feed37335b2d656e73089490` | 3 305 472 | |
| `SAMP\custom.img` | `20de16a9abe3b2bf6f9fa415d855230a9c5487433b3c77037c2ee84d5f35df38` | 8 192 | `CUSTOM.ide` пуст |
| `SAMP\samaps.txd` | `d7a10e2d6497865377f61061abc13c5b7d1c81f8471410c80191640e04948285` | 656 040 | |
| `SAMP\blanktex.txd` | `724eff1b323771153a172abb35fcf7fbfaa88af7bab906b51181a94e08ef2e67` | 33 320 | |

Копии R1 `samp.dll` с тем же хэшем: `dev\_refs\samp-clients\R1-1`,
`modpacks\perf lab glb`, `modpacks\samp`, `modpacks\samp vulkan`. Других
вариантов R1 у пользователя нет. Во всех трёх модпаках `gta_sa.exe` один:
`237dcd1b…0e059` (эталон 1.0 US).

Признаки ревизии R1 **[bin]**: entry RVA 0x31DF13 и секции `.poop0..2`
(у R3/R5 их нет); строка версии в R1 — `"0.3.7"` без суффикса, она лежит в
`.rdata` сразу после константы RPC-ID 25 (RVA 0xD3B80 = 0x19, 0xD3B84 =
`"0.3.7"`). У R3 тот же макет: 0xE5B88 = 0x19, 0xE5B8C = `"0.3.7-R3"`.

### 1.2 Сервер

| Файл | SHA-256 | Размер | Примечание |
| --- | --- | --- | --- |
| `samp-server.exe` | `62f846ce73ec301125c2eb896cf24ce6a5d02c0be6e897cdd358bc84287fe320` | 950 272 | `v0.3.7-R2` (строка 0x4B9780 и `server_log.txt`), PE 2017-09-01 |
| `samp-npc.exe` | `a6d912e93d0b3569bd228106e678c46227c90faf360b6fee24b9027b021605e7` | 282 624 | PE 2015-07-07 |

Две одинаковые установки: `<archived server>` (bare, grandlarc,
rivershell, `renderbench` + filterscript `renderstress`, npcmodes с
recordings) и `<sa-perf-lab checkout>\server` (`perflab`, до 160 NPC).
В обеих `lanmode 1`, порт 7777, `onfoot_rate 40`, `stream_distance 300`.
Есть pawno для сборки тестовых gamemode. Сервера open.mp (`omp-server`)
локально нет. Сервер 0.3.7-R2 принимает клиентов R1 (общая netgame-версия 4057,
см. §3.4).

### 1.3 Протектор R1

Часть кода R1 перенесена в исполняемые секции `.poop0..2` (энтропия `.poop2`
7.8) и статически не читается: построитель `ClientJoin`, генерация auth/gpci,
регистрация RPC-обработчиков, часть синхронизации. Ссылки на константы этих
мест ведут в 0x102xxxxx. Поэтому такие пункты проверены по R3-1, где тот же код
открыт, а их совпадение с R1 подтверждается только одинаковыми данными
(ID 25 + строка версии, таблица шифра) и будет подтверждено на живом сервере.

## 2. Зависимости клиента от gta_sa.exe

### 2.1 Метод

`python tools/samp_dll_refs.py <samp.dll> <gta-reversed> --plugin-sdk <plugin-sdk>`
проходит `.text` линейным дизассемблером и выписывает все immediate и
абсолютные адреса в диапазоне 0x400000..0xD00000 с именами из gta-reversed
(`RH_Scoped*Install`, `StaticRef`) и plugin-sdk. Результат на R1: 606 разных
адресов, 473 названы. Это эвристика:

- в `.poop*` код не виден (флаг `--all-sections` добавляет их, но это шум);
- константы, похожие на адреса, тоже попадают;
- имя «Функция+смещение» обычно означает пропатченный call site, но мелкие
  функции exe, которых нет в gta-reversed, получают имя ближайшей соседней.
  Пример: 0x424160 помечен как `CCarCtrl::FindSpeedMultiplierWithSpeedFromNodes+0x30`,
  а samp+0xAD1B0 вызывает его с `this = *ms_pVehiclePool`, т. е. это
  вспомогательная функция пула (GetAt/GetIndex). То же для 0x465040 с
  `ms_pObjectPool`.

Отдельно выписаны SCM-опкоды, которые R1 исполняет через свой
`ScriptCommand` (samp+0xABCD0, `OpcodeInfo` = u16 opcode + строка параметров;
флаг `--opcodes`). Пары `push handler / push &id` регистрации RPC выписаны
разовым скриптом: в R3 это 141 вызов vtable+0x58, в R1 они в `.poop*`.

### 2.2 Что проверено по коду

| Механизм | Адреса exe | Наблюдение | Метка |
| --- | --- | --- | --- |
| SCM-мост | `CRunningScript::ProcessOneCommand` 0x469EB0 | указатель лежит в samp+0x1023C4; R1 исполняет 124 разных опкода через свой фиктивный `CRunningScript` | [bin] |
| Свои обработчики опкодов | 0x47BF2B, 0x47BF54, 0x47BF88 (внутри диспетчера опкодов), `CRunningScript::CollectParameters` 0x464080, `UpdateCompareFlag` 0x4859D0, `ScriptParams` 0xA43C78.. | обработчики samp+0x1C40..0x20E1 читают параметры и прыгают обратно в 0x47BF2B | [bin] |
| Обёртка `CPlayerPed::ProcessControl` | 0x60EA90 | samp+0x9DB00 вызывает оригинал под SEH для педа из samp+0x13D0D8, затем обрабатывает `pNetGame` (samp+0x21A0F8) | [bin] |
| Обёртка `CTaskSimplePlayerOnFoot::ProcessPed` | 0x688810 | samp+0x9E370: для удалённого игрока сохраняет и подменяет `CStats::StatTypesFloat[69..79]` (0xB79380+0x114..0x13C, навыки оружия; указатель на 0xB79380 лежит в samp+0xF1594, поэтому сканер §2.1 этот адрес не видит; 11 float на слот, шаг 0x2C в samp+0x132AD0), вызывает оригинал, восстанавливает | [bin] |
| Остальной блок обёрток | `CTaskSimpleUseGun::ProcessPed` 0x62A380, `CAutomobile::ProcessControl` 0x6B1880, `CTaskSimplePlayerOnFoot::MakeAbortable` 0x6857E0, `CPad::UpdatePads` 0x541DD0, `CPad::UpdateMouse`+0x57..0xF3, `CCamera::Process` 0x52B730, `CWorld::ProcessPedsAfterPreRender` 0x563430 | ссылки из того же блока samp+0x9B000..0x9E400; по смыслу — подмена контекста (клавиши/камера) для удалённых игроков. Каждую обёртку отдельно не разбирал | частично [bin] |
| Пулы и игроки | `ms_pPedPool` 0xB74490, `ms_pVehiclePool` 0xB74494, `ms_pBuildingPool` 0xB74498, `ms_pObjectPool` 0xB7449C, `ms_pDummyPool` 0xB744A0, `CWorld::Players` 0xB7CD98 | обёртки samp+0xAD1B0..0xAD260 переводят handle ↔ указатель через функции пулов exe | [bin] |
| Каталог пользователя | `gta_user_dir_path` 0xC92368 | R3 строит auth-ключ (gpci) из строки с 0xC9236C и множителя 0x3E9 (samp+0x5F860) | [bin-R3] |
| Главный цикл и рендер | `CGame::Process` 0x53BEE0 и +0x48/+0x18A/+0x224, `Idle` +0x10/+0x61/+0x1F3, `RenderScene` +0x9D/+0xDE, `Render2dStuff` 0x53E230 | call-site патчи: MP-обновление и 2D встраиваются в кадр игры | адреса [bin], назначение по смещениям |
| Запуск и меню | `gGameState` 0xC8D4C0, `FrontEndMenuManager` +0x21/+0x2C/+0x33, `RsGlobal`, `psInitialize`, `__MainWndProc`, `SetVideoMode` 0x745C70 | пропуск меню/заставок, оконный режим | адреса [bin] |
| Отключение одиночной игры | `CCarCtrl::GenerateRandomCars`+0xB2, `CPopulation::AddPed`, `CCheat::AddToCheatString`+0xF6.., `CShopping`, `CGarage`, `CIplStore`/`CFileLoader` | гипотеза: патчи выключают трафик, читы, магазины, часть загрузки | адреса [bin], назначение не проверено |
| Модели и текстуры | `CStreaming::RequestModel` 0x4087E0, `RemoveModel` 0x4089A0, `LoadAllRequestedModels` 0x40EA10, `CTxdStore::*` 0x7316A0.., `CFileLoader::LoadCollisionFile` 0x5B4E60 | загрузка скинов/объектов и `SAMP.img` | [bin] |

Сводка `.text` R1 по классам (адресов): CFont 30, CWeapon 22, CVehicle 20,
CPed 17, CPad 13, CGame 11, CEntity 10, CWorld 9, CTxdStore 9, CAutomobile 9,
CStreaming 8, CPlayerPed 8, Idle 7, CRenderer 7, CCamera 7, CPools 6,
CPhysical 6, CModelInfo 6, CBulletInfo 6; функций RenderWare названо 13
(ещё десятки адресов 0x7C0000..0x812000 без имени), всего без имени 133.

SCM-опкоды R1 (124, из них 73 без собственного обработчика в gta-reversed):
`0053 CREATE_PLAYER`, `009A CREATE_CHAR`, `00A5/00A6` машины, `00C0
SET_TIME_OF_DAY`, `0107/0108` объекты, `015F/0160` фиксированная камера,
`016A DO_FADE`, `0172/0173` heading педа, `01B4 SET_PLAYER_CONTROL`, `01B9
SET_CURRENT_CHAR_WEAPON`, `01F5 GET_PLAYER_CHAR`, `0213..0215` пикапы, `0245
SET_ANIM_GROUP_FOR_CHAR`, `0247/0248/0249/038B` модели, `02CE
GET_GROUND_Z_FOR_3D_COORD`, `0362/036A/0430` пересадки в машину, `0373
SET_CAMERA_BEHIND_PLAYER`, `03FE SET_CHAR_MONEY`, `04BB/077E` area visible,
`04D7 FREEZE_CHAR_POSITION`, `04ED..04EF` анимации, `052C SET_PLAYER_DRUNKENNESS`,
`05C4..05CD` задачи входа/выхода, `0611 IS_CHAR_PLAYING_ANIM`, `0681..069B`
прикрепление объектов, `06D5..06D8/07BD/07C7` чекпоинты и поезда, `06E7..06ED`
тюнинг, `0812 TASK_PLAY_ANIM_NON_INTERRUPTABLE`, `0860 SET_CHAR_AREA_VISIBLE`,
`08D4..08DB/09DB` меню, `0920..0936` камера, `09BA DISPLAY_ZONE_NAMES` и др.
Полный список: `tools/samp_dll_refs.py <samp.dll> <gta-reversed> --opcodes ABCD0`
(§8).

### 2.3 Что требует оригинальной симуляции, а что только протокола

`samp-npc.exe` — полноценный SA-MP-клиент без игры: подключается, спавнится
и шлёт on-foot/in-car синхронизацию из записей (в нём та же таблица шифра,
§3.2 **[bin]**). Значит, для «зайти, заспавниться, ходить» со стороны сервера
симуляция не нужна: достаточно протокола и правдоподобных координат.

Симуляция нужна клиенту, чтобы:

1. **Свой игрок.** Позиция, кватернион, скорость, клавиши, здоровье/броня,
   оружие, special action, ID анимации и surfing берутся из `CPlayerPed`,
   `CPad`, `CTaskSimplePlayerOnFoot`, текущей анимации. Это этап P4.
2. **Чужие игроки.** R1 создаёт их как `CPlayerPed` (опкод 0053 в слот игрока)
   и прогоняет оригинальные `CPlayerPed::ProcessControl` и
   `CTaskSimplePlayerOnFoot::ProcessPed`, подставляя клавиши из сети и
   навыки оружия этого игрока. Позиция корректируется сетью. Для порта это
   означает: несколько `CPlayerPed` одновременно и ввод/статы не синглтоны,
   а данные конкретного педа. Первая версия может двигать чужих игроков
   кинематически (интерполяция позиции/поворота + анимация по скорости),
   но это явное отклонение, которое документируется и потом заменяется.
3. **Мир сервера.** SetPlayerPos/FindZ (`GET_GROUND_Z_FOR_3D_COORD`),
   интерьеры (area visible), время/погода (CClock/CWeather — уже в ядре),
   стриминг моделей скинов, камера класса-селектора и «за спиной».

### 2.4 Порядок портирования для MP-клиента

| Шаг | Подсистема exe | Нужна для | Состояние в ядре |
| --- | --- | --- | --- |
| 1 | CTimer, CClock, CWeather | время кадра, SetWorldTime/SetPlayerTime/SetWeather | есть (GameTimer, GameClock, Weather) |
| 2 | Мир и коллизия: CWorld/CColStore, ProcessLineOfSight, ground Z | SetPlayerPos, FindZ, спавн без падения | частично (CollisionWorld, TestLineOfSight wip) |
| 3 | Модели педов и стриминг скинов (CStreaming/CModelInfo, peds.ide) | скин класса и чужих игроков | нет (UE-хост грузит GLB) |
| 4 | CPed/CPlayerPed + CPad + CTaskSimplePlayerOnFoot + анимации (P4) | свой игрок, поля on-foot sync | начато в хосте (ходьба WALK_player) |
| 5 | Несколько CPlayerPed с собственным вводом и навыками | чужие игроки как в R1 | нет |
| 6 | CCamera: behind player, fixed position/look at | класс-селектор, SetCameraBehind | нет |
| 7 | Интерьеры (area code, `currArea` 0xB72914), CEntryExit | SetPlayerInterior | нет |
| 8 | Оружие (CWeapon/CWeaponInfo), здоровье/броня, смерть | GivePlayerWeapon, death RPC | нет; для минимального сценария можно отложить |
| 9 | Транспорт (P5), объекты, пикапы, чекпоинты, меню, textdraw | матрица дальше «ходить» | нет |

Шаги 1–4 уже стоят в roadmap (P1–P4); MP добавляет требование шага 5 и
доступ к состоянию через данные педа, а не глобалы.

## 3. Минимальный протокол «зайти и походить»

### 3.1 Транспорт

UDP, сервер по умолчанию 7777. Сетевой слой — модифицированный RakNet 2.x:
в R1 есть строки `PlayerID`, `RakNetTime`, `RakNetTransport`, статистика
«Reliable messages resent» **[bin]**; форк open.mp прямо называет основу
«RakNet 2.52» и собирается с `RAKNET_LEGACY` **[omp]**. Приоритеты и надёжность
в SA-MP смещены на 6 **[omp]**: `UNRELIABLE=6`, `UNRELIABLE_SEQUENCED=7`,
`RELIABLE=8`, `RELIABLE_ORDERED=9`, `RELIABLE_SEQUENCED=10`; приоритет
`HIGH=1`. R1 шлёт on-foot как (HIGH, 7, канал 1), RequestClass как
(HIGH, 8, канал 0) **[bin]**. Каналы open.mp: 0 internal, 1 sync packet,
2 sync RPC **[omp]**.

### 3.2 Шифрование датаграмм клиент → сервер

**[bin]** R1:

- ключ: samp+0x1BC20 хранит `(port ^ 0xCCCC)` как u16 в samp+0x1049CC,
  используется младший байт `k = (port & 0xFF) ^ 0xCC`;
- samp+0x1BB40: `checksum = XOR(plain[i] & 0xAA)` по открытым байтам;
- samp+0x1BBC0 + samp+0x1BB70: `out[0] = checksum`, затем для каждого байта
  `j`: `out[1+j] = T[plain[j]]`, а для нечётных `j` ещё `^= k`;
- таблица `T` (256 байт, перестановка) — samp+0xEC4D8, начинается с
  `27 69 FD 87 60 7D 83 02`. Она же в R3 (RVA 0xFE4E8), R5 (RVA 0xFE500) и
  `samp-npc.exe` (VA 0x441FD8); обратная таблица — в `samp-server.exe`
  VA 0x4C88E0 и совпадает с таблицей `Decrypt` в open.mp.

Сервер (open.mp `SAMPRakNet::Decrypt`) делает обратное и сверяет checksum
**[omp]**, это согласуется с кодом R1. Ответы сервера клиенту идут открытыми
(в open.mp шифруются только для собственного клиента open.mp, если включено)
**[omp]**; приём в R1 не сверял.

### 3.3 Установление соединения

ID пакетов RakNet в варианте SA-MP **[omp]** (у mod_sa часть ID ошибочна,
например `ID_RPC=22`):

| ID | Имя | ID | Имя |
| --- | --- | --- | --- |
| 6 | INTERNAL_PING | 24 | OPEN_CONNECTION_REQUEST |
| 7 | PING | 25 | OPEN_CONNECTION_REPLY |
| 11 | CONNECTION_REQUEST | 26 | OPEN_CONNECTION_COOKIE |
| 12 | AUTH_KEY | 32 | DISCONNECTION_NOTIFICATION |
| 20 | RPC | 33 | CONNECTION_LOST |
| 23 | DETECT_LOST_CONNECTIONS | 34 | CONNECTION_REQUEST_ACCEPTED |
| 36 | CONNECTION_BANNED | 37 | INVALID_PASSWORD |
| 40 | TIMESTAMP | 200–212 | синхронизация SA-MP (§3.6) |

Последовательность **[omp]**, кроме отмеченного:

1. Клиент → `[24][u16 c ^ 0x6969]` (сырой UDP, 3 байта; в первый раз `c` не
   известен).
2. Сервер → `[26][u16 cookie]`; cookie зависит от IP клиента.
3. Клиент → `[24][u16 cookie ^ 0x6969]`; сервер → `[25][0]`.
4. Клиент → `[11]` через слой надёжности (RELIABLE).
5. Сервер → `[12][u8 len][challenge-строка с NUL]`, len включает NUL.
6. Клиент → `[12][u8 len][ответ]`. В open.mp таблица из 256 пар
   (challenge → ответ) `SAMPRakNet` AuthTable; клиент R1 вычисляет ответ
   функцией в защищённом коде. `"NPC"` — ответ samp-npc. В `samp-server.exe`
   строки ответов открытым текстом не найдены **[bin]**, т. е. совпадение
   набора challenge у R2 с open.mp проверить на живом сервере.
7. Сервер → `[34][u32 ip][u16 port][u16 playerIndex][u32 token]`.
8. Клиент → RPC 25 `ClientJoin` (ниже) с `challengeResponse = token ^ 4057`
   (**[bin-R3]**: samp+0xAB02 `xor edx, 0xFD9`).
9. Сервер → RPC 139 `InitGame`, затем RPC 137 на каждого игрока на сервере.

### 3.4 Слой надёжности и RPC-кадр

Датаграмма после расшифровки **[omp]**: `bool hasAcks`; если есть —
RangeList подтверждённых номеров; затем подряд внутренние пакеты:

```text
u16 messageNumber
4 бита reliability (RAKNET_LEGACY)
если UNRELIABLE_SEQUENCED / RELIABLE_SEQUENCED / RELIABLE_ORDERED:
    5 бит orderingChannel, u16 orderingIndex
bit isSplit; если 1: u16 splitPacketId, compressed u32 index, compressed u32 count
compressed u16 длина данных в битах
выравнивание до байта, данные
```

RPC: `[20][u8 rpcId][compressed u32 numberOfBits][биты параметров]` **[omp]**.
Числа little-endian; биты внутри байта пишутся от старшего (RakNet BitStream).
`WriteCompressed(float)` в [-1, 1] → u16. `ClientJoin` в R3 вызывает
`RakClient::RPC` через vtable+0x64 с указателем на ID 25 **[bin-R3]**; R1
делает тот же вызов для RequestClass (samp+0x56A0) **[bin]**.

### 3.5 RPC минимального сценария

Размеры без заголовка RPC. Строки `str8` = u8 длина + байты, `str32` = u32
длина + байты. Направление C→S клиент→сервер, S→C обратно.

| ID | Имя | Напр. | Поля | Байт | Метка |
| --- | --- | --- | --- | --- | --- |
| 25 | ClientJoin | C→S | u32 netgame=4057; u8 modded=1; str8 name; u32 challengeResponse; str8 gpci; str8 версия (`"0.3.7"` у R1) | 17+имя+gpci | порядок полей [bin-R3], строка R1 [bin], поля [omp] |
| 139 | InitGame | S→C | биты: zoneNames, usePedAnims, interiorWeapons, limitChatRadius; f32 chatRadius; бит stuntBonus; f32 nameTagDistance; биты disableEnterExits, nameTagLOS, manualEngine; u32 spawnsAvailable; u16 playerId; бит showNameTags; u32 showPlayerMarkers; u8 worldTime; u8 weather; f32 gravity; бит lanMode; u32 deathDropMoney; бит instagib; u32 onfootRate, incarRate, weaponRate, multiplier, lagCompensation; str8 hostname; u8[212] модели транспорта; u32 vehicleFriendlyFire | 395 бит, затем 1+имя+212+4 | [omp] |
| 137 | ServerJoin | S→C | u16 playerId; u32 цвет RGBA; u8 isNPC; str8 name | 8+имя | [omp] |
| 138 | ServerQuit | S→C | u16 playerId; u8 reason | 3 | [omp] |
| 128 | RequestClass | C→S | i32 classId | 4 | [bin] (32 бита); open.mp читает u16 — совместимо для LE |
| 128 | RequestClass (ответ) | S→C | u8 selectable; u8 team; u32 skin; u8 unk; f32[3] spawn; f32 angle; u32[3] weapons; u32[3] ammo | 47 | [omp] |
| 68 | SetSpawnInfo | S→C | как ответ 128 без `selectable` | 46 | [omp] |
| 129 | RequestSpawn | C→S | — | 0 | [omp] |
| 129 | RequestSpawn (ответ) | S→C | u32 allow (2 — спавнить сразу) | 4 | [omp] |
| 52 | Spawn | C→S | — | 0 | [omp]; ID в [sapi] |
| 32 | WorldPlayerAdd | S→C | u16 id; u8 team; u32 skin; f32[3] pos; f32 angle; u32 цвет; u8 fightingStyle; u16[11] skills | 50 | [omp]; 11 навыков = stats 69..79 (§2.2, [bin]) |
| 163 | WorldPlayerRemove | S→C | u16 id | 2 | [omp] |
| 12 | SetPlayerPos | S→C | f32[3] | 12 | [omp] |
| 13 | SetPlayerPosFindZ | S→C | f32[3] | 12 | [omp] |
| 19 | SetPlayerFacingAngle | S→C | f32 | 4 | [omp] |
| 14 / 66 | SetPlayerHealth / Armour | S→C | f32 | 4 | [omp] |
| 153 | SetPlayerSkin | S→C | u32 playerId; u32 skin | 8 | [omp] |
| 156 | SetPlayerInterior | S→C | u8 | 1 | [omp] |
| 15 | TogglePlayerControllable | S→C | u8 | 1 | [omp] |
| 162 | SetCameraBehindPlayer | S→C | — | 0 | [omp] |
| 157 / 158 | SetPlayerCameraPos / LookAt | S→C | f32[3] (/ + u8 cut) | 12/13 | [omp] |
| 29 / 94 / 152 | SetPlayerTime / SetWorldTime / SetWeather | S→C | u8 h, u8 m / u8 / u8 | 2/1/1 | [omp] |
| 93 | ClientMessage | S→C | u32 RGBA; str32 | 8+текст | [omp] |
| 73 | GameText | S→C | u32 style; u32 time; str32 | 12+текст | [omp] |
| 155 | UpdateScoresPings | C→S / S→C | — / {u16 id; i32 score; u32 ping}* | 0 / 10·N | [omp] |
| 103 | ClientCheck | S→C / C→S | u8 type; u32 addr; u16 offset; u16 count / u8 type; u32 addr; u8 result | 9 / 6 | [omp]; см. риски |

R3 регистрирует 141 входящий RPC (ID 11..178), включая все S→C ID таблицы
**[bin-R3]**. В R1 регистрация скрыта протектором.

### 3.6 Пакеты синхронизации

ID: 200 vehicle, 203 aim, 204 weapons, 205 stats, 206 bullet, 207 player
(on-foot), 208 markers, 209 unoccupied, 210 trailer, 211 passenger,
212 spectator **[omp]**, совпадает с [mod_sa]/[sapi].

**207 клиент → сервер** **[bin]**: R1 samp+0x4D10 пишет байт 0xCF и ровно 68
байт структуры, затем `Send(HIGH, UNRELIABLE_SEQUENCED, канал 1)`; перед
отправкой сравнивает с прошлым пакетом (`repe cmpsd`). Раскладка [sapi]/[omp]:

| Смещение | Поле | Тип |
| --- | --- | --- |
| 0 | leftRight keys | i16/u16 |
| 2 | upDown keys | i16/u16 |
| 4 | keys | u16 |
| 6 | позиция | f32[3] |
| 18 | кватернион (порядок w,x,y,z — проверить) | f32[4] |
| 34 | здоровье | u8 |
| 35 | броня | u8 |
| 36 | оружие (6 бит) + доп. клавиша (2 бита) | u8 |
| 37 | special action | u8 |
| 38 | скорость | f32[3] |
| 50 | surfing offset | f32[3] |
| 62 | surfing id (0 нет; < 2000 транспорт; дальше объект−2000) | u16 |
| 64 | ID анимации | u16 |
| 66 | флаги анимации | u16 |

Сервер open.mp отбрасывает пакет, если |x|,|y| ≥ 20000, z вне (−1000, 200000),
|v| > 100 или кватернион не конечен **[omp]**. Частота — `onfoot_rate` из
InitGame (40 мс в локальных server.cfg).

**207 сервер → клиент** (чужой игрок) **[omp]**, с R1 не сверено:
`u8 207; u16 playerId; бит + [u16 lr]; бит + [u16 ud]; u16 keys; f32[3] pos;
normquat (4 бита знаков w,x,y,z + u16 |x|,|y|,|z|·65535); u8 здоровье/броня
(по 4 бита: ceil(v/7), 15 при ≥100); u8 оружие|доп.клавиша; u8 special;
сжатая скорость (f32 модуль, и если больше ε — три WriteCompressed);
бит + [u16 surfId; f32[3] offset]; бит + [u16 anim; u16 flags]`.

**205 stats** C→S: i32 money; i32 drunk. **208 markers** S→C в open.mp:
u32 count; на каждого u16 id, бит «есть маркер» и при нём i16 x, y, z.
204 weapons и 203 aim для минимального сценария не обязательны.

## 4. Сценарий «зашёл, заспавнился, ходишь, видишь других»

```text
C: 24 cookie-запрос          S: 26 cookie
C: 24 cookie^0x6969          S: 25 reply
C: 11 connection request     S: 12 auth challenge
C: 12 auth response          S: 34 accepted (token)
C: RPC 25 ClientJoin         S: RPC 139 InitGame, RPC 137 × N игроков
C: RPC 128 RequestClass(0)   S: RPC 128 класс (скин, точка, оружие)
                             (камера класса: RPC 157/158 из gamemode)
C: RPC 129 RequestSpawn      S: RPC 129 allow
C: RPC 52 Spawn              S: RPC 32 WorldPlayerAdd для игроков в радиусе
C: 207 каждые onfoot_rate    S: 207 от каждого видимого игрока,
C: 205 stats, RPC 155 изредка   RPC 163 при выходе из радиуса, 138 при выходе
```

Пинги RakNet (6/7/9/39) и ack-и идут параллельно; без них сервер отключит
клиента по таймауту.

## 5. План N1: клиент в ядре

### 5.1 Модули

Переносимый C++ без Windows-заголовков; сокет инъецируется интерфейсом.

| Модуль | Содержимое | Зависит от |
| --- | --- | --- |
| `Net/BitStream` | RakNet 2.x порядок бит, compressed int/float, normquat, сжатые векторы | — |
| `Net/SampCipher` | шифр §3.2, checksum | таблица (решение в §6) |
| `Net/Reliability` | датаграмма §3.4: message numbers, 4-битная надёжность, каналы, split, ack RangeList, повторы, пинг | BitStream |
| `Net/Handshake` | cookie, auth, accept, ClientJoin; машина состояний и таймауты | Reliability |
| `Net/SampPackets` | кодеки RPC/пакетов §3.5–3.6 с проверками границ | BitStream |
| `Mp/Session` | состояния Disconnected → Joined → ClassSelection → Spawned; реестр игроков 0..999, стриминг, очередь событий для игры | Packets |
| `Mp/LocalPlayerSync` | снимок своего педа → 207/205 с частотой onfoot_rate | P4 (`CPlayerPed`, `CPad`) |
| `Mp/RemotePlayers` | приём 207 → целевое состояние педа; сначала кинематически (явное отклонение), затем ввод в `CPlayerPed` как R1 | P4, шаг 5 §2.4 |
| Хост `SaUnreal` | UDP через `FSocket`, показ чужих педов, UI чата/GameText | UE |

`LegacyNetworkAdapter` из архитектуры roadmap — это `Net/*` + `Mp/Session`.

### 5.2 Тесты

1. Headless-юниты: BitStream (векторы из описанных форматов), шифр (round-trip
   с независимой реализацией расшифровки; проверка `T` на перестановку),
   RangeList/split/ordering, кодеки всех пакетов §3.5–3.6 на эталонных байтах,
   машина рукопожатия против скриптового фейкового сервера.
2. Локальный интеграционный тест (opt-in, CMake-опция вроде
   `SA_SAMP_SERVER_DIR`, по образцу оракулов): пользовательский
   `samp-server.exe` 0.3.7-R2 из `archive\server` (копия во временный каталог
   build/, `bare`/своя тестовая gamemode через pawno, только 127.0.0.1).
   Критерии: подключение, класс, спавн, лог сервера с OnPlayerSpawn, 30 с
   on-foot без отключения; два headless-клиента видят друг друга (137, 32,
   207 в обе стороны); выход даёт 138. NPC из `npcmodes` — источник «других
   игроков» с известными траекториями.
3. open.mp-сервер: сначала пользователь решает, ставить ли его (сейчас нет).
4. Эталонная трасса оригинального клиента: по согласию пользователя — запись
   loopback-сессии R1-клиента с локальным сервером (pcap) для побайтового
   сравнения handshake и 207. Это запускает оригинальную игру и не делается
   без отдельного разрешения.

Внешние серверы в N1 не используются (roadmap).

### 5.3 Критерий завершения N1

Headless-клиент ядра на локальном R2-сервере проходит §4 целиком; UE-хост
показывает свой спавн в точке класса и второго клиента/NPC, двигающегося по
207; все отклонения (кинематические чужие игроки, неполный набор RPC)
перечислены в отчёте.

## 6. Риски и решения для пользователя

1. **Протектор R1.** Handshake, auth и регистрация RPC в R1 статически не
   видны; проверка — R3 + open.mp + живой локальный сервер, позже трасса
   оригинального клиента.
2. **Лицензии.** Лицензия SA-MP (`samp-license.txt`) запрещает производные
   работы от пакета; RakNet 2.52 — лицензия Jenkins Software, у форка open.mp
   нет SPDX. Предлагаемый путь: собственная реализация протокола по
   описанию форматов, без кода SA-MP, RakNet-форка и mod_sa (GPLv3).
   Открытый вопрос — 256-байтная таблица шифра и таблица auth: либо брать
   из open.mp (MPL-2.0, с уведомлением), либо извлекать на сборке из
   пользовательского `samp.dll`/`samp-server.exe` как оракулы. Это решение
   пользователя; здесь не юридическая оценка.
3. **ClientCheck (RPC 103) и античиты серверов.** Сервер может запросить
   контрольные суммы памяти `gta_sa.exe`/`samp.dll` по адресам. Без
   оригинального процесса ответы придётся вычислять из байтов
   пользовательских файлов (производный кеш, не в репозитории). Для
   локального сервера не нужно; для существующих серверов — отдельное
   исследование.
4. **Поведение чужих игроков.** Точное соответствие R1 требует, чтобы
   `CPlayerPed`/задачи/анимации работали с вводом из сети (P4 + шаг 5).
   Кинематическая версия будет заметно отличаться (прыжки, приседание,
   прицеливание).
5. **Глобальное состояние ввода.** `CPad`, статы навыков, камера в exe —
   синглтоны; R1 подменяет их вокруг вызовов. Ядро должно с самого начала
   держать их в данных педа/игрока, иначе MP потребует переделки P4.
6. **Не проверено на сервере R2:** набор auth-challenge, порядок
   кватерниона, точная раскладка InitGame и 207 S→C у R1. Всё это первый
   пункт интеграционного теста.
7. **Модели SA-MP.** Объекты 18631+ из `SAMP.img`/`SAMPCOL.img` нужны для
   CreateObject; их надо пропустить через Resource System. В минимальном
   сценарии не нужны.
8. **Координаты.** Протокол в координатах и единицах GTA; преобразование в
   UE только в хосте.

## 7. Матрица совместимости (старт)

| Область | Протокол известен | Проверено по бинарнику | Нужна симуляция | N1 |
| --- | --- | --- | --- | --- |
| handshake / cookie / auth | да [omp] | шифр [bin], ClientJoin [bin-R3] | нет | да |
| класс / спавн | да [omp] | RequestClass [bin] | камера, ground Z | да |
| on-foot sync | да [omp]/[sapi] | 207 C→S [bin] | P4 | да |
| чужие игроки | да [omp] | обёртки ProcessControl/OnFoot [bin] | P4 + несколько CPlayerPed | кинематически |
| vehicle / passenger / unoccupied | ID [omp] | нет | P5 | нет |
| objects / pickups / checkpoints | ID [omp] | опкоды [bin] | модели SA-MP | нет |
| dialogs / textdraws / menus | ID [omp] | опкоды меню [bin] | UI хоста | нет |
| interiors | RPC 156 [omp] | опкоды area [bin] | CEntryExit, area | частично |
| камера | RPC 157/158/162/82 [omp] | опкоды камеры [bin] | CCamera | частично |
| streaming | RPC 32/163 [omp] | нет | стриминг моделей | да |
| reconnect | RakNet [omp] | нет | нет | да (повторный handshake) |

## 8. Воспроизведение

```text
python tools/samp_dll_refs.py "%SA_REFS_DIR%/samp-clients/R1-1/samp.dll" ^
    "%SA_REFS_DIR%/gta-reversed" --plugin-sdk "%SA_REFS_DIR%/plugin-sdk"
python tools/samp_dll_refs.py <тот же samp.dll> <gta-reversed> --summary
python tools/samp_dll_refs.py <тот же samp.dll> <gta-reversed> --opcodes ABCD0
python tools/exe_disasm.py <samp.dll> 1001BB70 40   # шифр; exe_disasm читает любой PE
```

Адреса samp.dll в этом документе — VA при ImageBase 0x10000000 (samp+RVA).
