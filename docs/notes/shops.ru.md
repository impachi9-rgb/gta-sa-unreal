# Магазины, меню скриптов, точки сохранения

Ветка `agent/world-shops`. Источник истины — дизассемблер `gta_sa.exe` 1.0 US; gta-reversed —
карта имён (в `MenuSystem.cpp` и `Shopping.cpp` у него есть расхождения с exe, ниже).

## Что перенесено

### CShopping (`Source/SaGameCore/Public/Shopping.h`)

- `Init` 0x49C290, `LoadStats` 0x49B6A0, `LoadPrices` 0x49B8D0, `LoadShop` 0x49BBE0 (включая
  магазин `bought`), `GetKey` 0x49AB30 (тело 0x1561A10), `FindSection` 0x49AE70 (0x15659E0),
  `GetNextSection` 0x49AF10, `GetPrice` 0x49AD50 (множитель уровня `gPriceMultipliers` 0x8A6204:
  1, 1, 1, 1.2), `GetExtraInfo`, `GetNameTag`, `HasPlayerBought`, `IncrementStat` 0x49BE70
  (уважение и сексуальность ×10), `UpdateStats` 0x49BEF0, `Buy` 0x49BF70, `AddPriceModifier`
  0x49BDD0, `RemovePriceModifier` 0x49ACD0 (0x156AC70), `StoreClothesState` 0x49B200,
  `RestoreClothesState` 0x49B240 (0x1565320), `Save` 0x5D3DE0 / `Load` 0x5D3E40.
- Разбор `data/shopping.dat` — как `CFileLoader::LoadLine` (управляющие символы и запятые —
  пробелы, ведущие пробелы срезаются) и `strtok` с разделителями `" \t,"` / `" \t"`.
- Расхождения gta-reversed с exe, которые порт повторяет за exe: `LoadPrices` не занимает слот
  цены на комментарии; модификатор цены применяется каждый совпавший (последний выигрывает);
  `AddPriceModifier` меняет и уже загруженную цену; `RestoreClothesState` копирует сохранённую
  одежду обратно (в gta-reversed — ничего не делает); `GetChangingStatIndex` (0x1565360) отдаёт
  −1 для `-` и неизвестных имён.
- Особенность exe: ключ, которого нет в `ms_keys` (индекс −1), читает модификаторы статов из
  четырёх байт перед массивом — последних флагов `ms_bHasBought` (0xA974CC). Порт делает так
  же (`ModifiersAt`); оракул это ловил.
- Покупка (`ShoppingPlayer`): деньги, статы через `CStats::ModifyStat`, одежда/стрижка/тату в
  `CPedClothesDesc` (старый предмет той же части снимает свои статы), оружие (`GiveWeapon` +
  текущий слот), броня = максимум игрока, еда (стат 200 «съедено» и бюджет еды), подарок (цветы).

### CMenuSystem (`Source/SaGameCore/Public/MenuSystem.h`)

- `CreateNewMenu` 0x582300, `SwitchOffMenu` 0x580750, `ActivateItems` 0x581990,
  `ActivateOneItem` 0x581B30, `HighlightOneItem` 0x581C10, `InsertMenu` 0x581E00,
  `InsertOneMenuItemWithNumber` 0x581D70, `SetActiveMenuItem`, `SetColumnOrientation`,
  `SetColumnWidth`, `CheckForAccept`/`CheckForSelected`, `InputStandardMenu` 0x580800 с
  `CPad::GetAnaloguePadUp/Down/Left/Right` (0x540950…; порог ±15, «отпущено» в ±5),
  `InputGridMenu` 0x580BD0 (по gta-reversed), `Process` 0x582630, раскладка
  `DisplayStandardMenu` 0x580E00 (смещения колонок и строк — 16-битные целые через `_ftol`, как в
  exe) и `DisplayGridMenu` 0x5816E0 (по gta-reversed).
- Расхождения gta-reversed с exe: число строк — индекс последней непустой строки колонки 0
  плюс 1 (gta-reversed считает непустые), `InsertMenu` сбрасывает числа только своей колонки,
  `InsertOneMenuItemWithNumber` пересчитывает строки при любой колонке, `Process` рисует
  неактивное меню по его номеру (у gta-reversed — по −99), заголовок колонки выравнивается по
  своему выравниванию.
- Рисование — `DrawScriptMenus` портированным `CFont` и `DrawMenuWindow`; цвета `CHudColours`
  1/3/8/12, номера `~1~` — как `CMessages::InsertNumberInString` 0x69DE90.

### Команды SCM (`ScriptCommandsShops.cpp`, интерфейс `ScriptShops` в `ScriptWorldShops.h`)

03D8 ACTIVATE_SAVE_MENU, 03D9 HAS_SAVE_GAME_FINISHED, 0624/0626/0A1F изменение float-стата
(с сообщением/без), 0653 GET_FLOAT_STAT, 075D LOAD_PRICES, 075E LOAD_SHOP, 075F, 0760, 0761,
0781 GET_WEAPONTYPE_MODEL, 0782 GET_WEAPONTYPE_SLOT, 0783 GET_SHOPPING_EXTRA_INFO,
0784 GIVE_PLAYER_CLOTHES, 078C GET_NAME_OF_ITEM, 0790 BUY_ITEM, 0793/0794 STORE/RESTORE_CLOTHES_STATE
(0793 перенесена сюда из `ScriptCommandsCharacters`), 07B0 GET_LOADED_SHOP, 08C8/08C9 модификаторы
цены, 08F7 GET_CLOTHES_ITEM, 0942 HAS_PLAYER_BOUGHT_ITEM, 094B GET_NAME_OF_ENTRY_EXIT_CHAR_USED,
08D4 CREATE_MENU, 08D6, 08D7, 08D8, 08D9, 08DA, 08DB SET_MENU_COLUMN (метка `DUMMY` — пусто),
08EE/08EF, 090E, 09DB SET_MENU_COLUMN_WIDTH, 0A23. Координаты меню — в единицах 640×448,
умноженных на размер экрана (`RsGlobal`) в одинарной точности, как в обработчике.

### Хост (`Source/SaUnreal/Private/SaBootstrapShops.cpp`)

- `ScriptShops` хоста: меню сохранения открывает фронтенд (`FSaInterface::RequestSaveMenu`, не в
  машине, игрок останавливается), HAS_SAVE_GAME_FINISHED ждёт закрытия меню; покупка меняет
  деньги скриптов, статы игрока (`ApplyPlayerStats`), броню, оружие (`PedWeaponSlots`), описание
  одежды игрока; модель по имени — `WorldStreaming::ModelIndexByName` (как
  `CModelInfo::GetModelInfo`; еда в `shopping.dat` — настоящие модели, например `burgerlow`).
- Ввод меню — раз в шаг 30 Гц из `PedPad` (края кнопок шага), рисование — каждый кадр после HUD
  и до справки (`CHud::Draw` 0x58FCDA). Отклонение по устройству хоста: в exe ввод и рисование
  идут в одном `Process` каждый кадр; при 30 FPS это то же самое.
- Сохранение: блок 22 SHOPPING пишется и читается из `CShopping` (`SaveGame::SaveShopping` /
  `LoadShopping`); одежда игрока в блоке педа — из описания одежды магазинов, при загрузке
  возвращается в него.
- Вход/выход: имя последнего маркера, через который прошёл игрок, для 094B.

### Тир Ammu-Nation, SHRANGE (`ScriptCommandsRange.cpp`, баг 205)

Вход в AMMUN1 запускает миссию 113 `SHRANGE` (тир). Команды, на которых она останавливалась:
0376 CREATE_RANDOM_CHAR (0x48332A), 03C4 DISPLAY_ONSCREEN_COUNTER_WITH_STRING (0x484CB3, строка 0),
03D6 CLEAR_THIS_BIG_PRINT (0x4853AC), 065C REMOVE_DECISION_MAKER (0x494767; снятие со списка
очистки миссии типа 9), 0736 IS_PS2_KEYBOARD_KEY_JUST_PRESSED (0x46DE0E: в PC-exe 0x571970
всегда 0, условие ложно — в ядре), 0750 SET_OBJECT_VISIBLE (0x46E802), 082A/0992
SET_PLAYER_DUCK/CYCLE_WEAPON_BUTTON (0x474261/0x478DC7: флаги CPad +0x11A/+0x11D = !on).
Хост: кнопки — флаги `PedPad` (только pad 0); CLEAR_THIS_BIG_PRINT — `BigMessages::ClearThisBigPrint`;
CREATE_RANDOM_CHAR — педа модели 7 (CIVMALE), запасной модели exe: `CPopulation::ChooseCivilianOccupation`
для скрипта не перенесён (пишется в лог). Не реализованы хостом (лог): счётчики на экране
(OnscnTimer), SET_OBJECT_VISIBLE, выгрузка менеджеров решений. Безголово
(`script_vm_main --live --launch 113@4500`) SHRANGE идёт без неперенесённых команд.

Цепочка запуска меню Ammu-Nation (баг 205): INTMAN (main.scm 0x25CF6) берёт зону игрока 09E8
GET_CHAR_AREA_VISIBLE (хост отвечал 0 — теперь зона игрока = CGame::currArea, у скриптовых педов —
из SET_CHAR_AREA_VISIBLE), имя входа 094B, затем 0846/08F9 (длинные текстовые метки, перенесены),
GET_LOADED_SHOP 07B0 и запускает ammu.scm (`AMUNAT`), который сразу завершается при пустом
загруженном магазине. Магазин загружает `CEntryExit::TransitionFinished` (0x4409E5): у точки
появления с bUsedRewardEntrance — `CShopping::RemoveLoadedShop`, иначе с bRewardInterior —
`CShopping::LoadShop(имя входа)`; раньше хост только писал в лог. Также перенесены 01C0
STORE_WANTED_LEVEL, 02D8 IS_CURRENT_CHAR_WEAPON (56 — любое оружие ближнего боя, `CWeapon::IsTypeMelee`),
09F2 DOES_DECISION_MAKER_EXIST (хост не ведёт менеджеры решений: ложь, лог).

Дальше по цепочке (найдено трассой `-SaScriptTrace=amunat`, прогоны 2026-11-24):
- Продавец сразу враждебен: `GetLastWeaponDamage` без хоста давал 0 (кулак), и
  HAS_CHAR_BEEN_DAMAGED_BY_WEAPON 57 был истиной. В exe `CPed::CPed` (0x5E83F2) пишет −1 —
  теперь умолчание −1. С этим меню открывается (`shop-ammu-menu` прошёл на 32ce6c5).
- IS_BUTTON_PRESSED: у хоста не было `GetPadState`; теперь слова 0..19 `NewState` пада 0
  (`sa::ScriptPadState`, 0x485B10). Отклонение хоста: при SET_PLAYER_CONTROL off он гасит клавиши
  шага, а в exe `NewState` читается с устройств всегда; скриптам отдаётся отдельное
  `ScriptPadState` с устройств (на 5a19bfc нажатие Space закрыло меню категорий — кнопка доходит).
- Покупка ждёт, пока продавец доиграет `SHP_G_LIFT_IN` до 1.0: порт читал имена анимаций по 8 байт
  (exe: имя 24, блок 16 — `PlayAnimScriptCommand` 0x1569460, 0x4916CA, 0x491794), а
  GET_CHAR_ANIM_CURRENT_TIME отдавал секунды вместо `currentTime / totalLength`. У модели 179
  (WMYAMMO, её создаёт ammu.scm) не запускалось чтение скина: `SpawnAmbientPed` заводит запись до
  `StartPedSkinRead`. Исправлено в 4a8aeda — в игре НЕ проверено (прогон по просьбе координатора
  не делался): покупка, списание денег и выдача оружия ждут прогона партии
  (`shop-ammu-menu` с `-SaCheat=HESOYAM -SaCheatAt=30 -SaKeyPress=80:32,84:32,88:32,92:32`,
  в журнале ожидается `Shops: bought weapon`).

## Что не перенесено (пишется в лог один раз)

- Запуск скриптов магазинов, мозги объектов, недостающие команды скриптов магазинов и пересборка
  тела CJ — в `docs/notes/script-brains.ru.md` (ветка `agent/brain-scripts`): магазины запускает поток
  MAIN `INTMAN` по входу в интерьер, а не мозги объектов.
- 0627/0628 (0x55C410) и 0964 CREATE_MENU_GRID не перенесены.
- `CWanted::ClearWantedLevelAndGoOnParole` после одежды и стрижки (нет в ядре `CWanted`).
- Тюнинг (`IsValidModForVehicle`, `AddVehicleUpgrade` 0x49B0E0, команды 06E5…, 096B…), сетка
  цветов `FillGridWithCarColours`, Pay'n'Spray (`CGarages`), фронтенд-звуки меню
  (`ReportFrontendAudioEvent`), `InsertPlayerControlKeysInString` в строках меню, затенение
  заголовка окна неактивного меню.

## Отклонения

- `CMenuSystem` выделяет меню `operator new` без очистки, и циклы выбора строки читают байт до
  массивов (`m_szTitle[9]`, `m_anUsedCarColors`). Порт читает их как ноль (оракул тоже выдаёт
  обнулённую память); с мусором в куче exe может оставить выбранной строку −1.
- Больше 20 модификаторов цены exe пишет поверх `ms_prices`; порт держит 20.
- Часть тату с `-` (−1) exe пишет рядом с массивом текстур; в `shopping.dat` такой нет, порт
  пропускает.

## Проверки

- `shops_behavior`: поведение на маленьком `shopping.dat` и меню.
- `shops_executable_comparison` (`SA_SHOPS_EXE`, `SA_SHOPS_DATA`; `tools/prepare_shops_oracle.py`):
  настоящие функции exe в Unicorn на `shopping.dat` игрока — 400 случаев магазинов (Init,
  LoadShop/LoadPrices всех магазинов, цены на 4 уровнях, модификаторы, 535 покупок с одеждой,
  сохранённой одеждой и оружием, флаги купленного) и 600 последовательностей меню (3174 вызова
  ввода с клавишами, стиком и паузой). 116 869 строк совпадают. Заглушки: файл (fgets),
  `strtok`/`_stricmp`/`atol`/`toupper` (CRT читает TLS), имя модели → индекс (детерминированный,
  записан в фикстуру), защищённая вставка разделителей в `GetNextSection` (0x156B978).
- Мутации: ×10 только для уважения, подсчёт строк «непустые», стик без «отпускания» — пойманы;
  `break` на первом модификаторе — не наблюдается (дубликатов ключей не бывает). 3 из 4.
- Не проверено: игра (меню на экране, сохранение с диска сохранения из мира), сборка в пакете.
