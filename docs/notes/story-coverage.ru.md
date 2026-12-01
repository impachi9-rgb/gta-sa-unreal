# Покрытие сюжетных миссий командами SCM

Сгенерировано `python tools/story_coverage.py` (не править руками; перегенерировать после
переноса команд). Миссии — блоки `main.scm` пользователя, разобранные линейно по раскладкам
параметров exe; streamed scripts, которые миссия запускает, не учитываются. Порядок —
сюжетный для Лос-Сантоса (список `STORY` в инструменте), дальше — порядок массива миссий.

Состояние команды: **VM** — интерпретатор, миру ничего не нужно; **хост** — все методы
ScriptWorld, которые она зовёт, переопределены в `Source/SaUnreal` (полнота самого метода — в
заметке системы); **пусто** — хост переопределил методы пустым телом или константой (верно,
если системы нет и не нужно, например стриминг при загруженном уровне; иначе — тихая
заглушка, см. список ниже); **частично** — часть методов только нейтральные умолчания;
**умолчание** — в интерпретаторе есть, но мир отвечает умолчанием ядра (в логе хоста — «not
implemented by the host») или заглушкой NotPorted; **нет** — в интерпретаторе нет (скрипт
останавливается на ней).

«Готово» — доля различных команд миссии в состоянии VM или хост; «в VM» — доля, которую
интерпретатор хотя бы исполняет. Названия — текст ключа REGISTER_MISSION_PASSED в american.gxt.

| # | Миссия | Название | Команд | Готово | В VM | Нет в VM | Умолч./частично | Пусто |
|---|---|---|---|---|---|---|---|---|
| 1 | INTRO (2) |  | 148 | 78 % | 100 % | 0 | 22 | 10 |
| 2 | INTRO1 (11) | Big Smoke | 197 | 77 % | 100 % | 0 | 27 | 18 |
| 3 | INTRO2 (12) | Ryder | 193 | 73 % | 100 % | 0 | 35 | 17 |
| 4 | SWEET1 (13) | Tagging up Turf | 174 | 77 % | 100 % | 0 | 21 | 19 |
| 5 | SWEET1B (14) | Cleaning the Hood | 175 | 66 % | 100 % | 0 | 41 | 18 |
| 6 | SWEET3 (15) | Drive-thru | 165 | 75 % | 100 % | 0 | 24 | 17 |
| 7 | SWEET2 (16) | Nines and AK's | 185 | 71 % | 100 % | 0 | 35 | 18 |
| 8 | SWEET4 (17) | Drive-By | 207 | 63 % | 86 % | 30 | 28 | 19 |
| 9 | HOODS5 (18) | Sweet's Girl | 234 | 61 % | 81 % | 45 | 33 | 14 |
| 10 | SWEET6 (19) | Cesar Vialpando | 244 | 62 % | 76 % | 59 | 25 | 9 |
| 11 | SWEET7 (20) | Los Sepulcros | 202 | 65 % | 87 % | 26 | 28 | 17 |
| 12 | TWAR7 (27) | OG Loc | 241 | 59 % | 81 % | 46 | 35 | 17 |
| 13 | SMOKE2 (28) | Running Dog | 184 | 70 % | 92 % | 15 | 24 | 16 |
| 14 | SMOKE3 (29) | Wrong Side of the Tracks | 221 | 57 % | 81 % | 43 | 36 | 17 |
| 15 | DRUGS1 (30) | Just Business | 261 | 61 % | 80 % | 51 | 31 | 19 |
| 16 | GUNS1 (24) | Home Invasion | 269 | 57 % | 81 % | 51 | 49 | 15 |
| 17 | RYDER3 (25) | Catalyst | 262 | 56 % | 76 % | 62 | 35 | 18 |
| 18 | RYDER2 (26) | Robbing Uncle Sam | 327 | 54 % | 71 % | 95 | 44 | 13 |
| 19 | MUSIC1 (31) | Life's a Beach | 214 | 61 % | 80 % | 42 | 30 | 12 |
| 20 | MUSIC2 (32) | Madd Dogg's Rhymes | 148 | 66 % | 86 % | 20 | 17 | 13 |
| 21 | MUSIC3 (33) | Management Issues | 222 | 57 % | 77 % | 51 | 29 | 15 |
| 22 | MUSIC5 (34) | House Party | 178 | 62 % | 83 % | 31 | 21 | 15 |
| 23 | CPRACE (35) | High Stakes, Low-rider | 276 | 57 % | 73 % | 74 | 31 | 15 |
| 24 | CRASH1 (22) | Burning Desire | 260 | 52 % | 74 % | 68 | 46 | 12 |
| 25 | DRUGS3 (23) | Gray Imports | 208 | 58 % | 78 % | 45 | 31 | 12 |
| 26 | CRASH4 (21) | Doberman | 111 | 62 % | 86 % | 15 | 16 | 11 |
| 27 | CESAR1 (36) |  | 111 | 74 % | 94 % | 7 | 11 | 11 |
| 28 | DRUGS4 (37) | Reuniting the Families | 318 | 53 % | 73 % | 85 | 47 | 17 |
| 29 | LA1FIN2 (38) | The Green Sabre | 239 | 64 % | 81 % | 45 | 25 | 16 |
| 30 | DUAL (4) |  | 109 | 72 % | 83 % | 19 | 11 | 1 |
| 31 | SHTR (5) |  | 89 | 66 % | 85 % | 13 | 15 | 2 |
| 32 | GRAV (6) |  | 114 | 73 % | 87 % | 15 | 14 | 2 |
| 33 | OTB (7) |  | 79 | 65 % | 78 % | 17 | 10 | 1 |
| 34 | POOL2 (8) |  | 243 | 53 % | 70 % | 72 | 34 | 7 |
| 35 | LOWR (9) |  | 187 | 63 % | 76 % | 44 | 17 | 8 |
| 36 | ZERO5 (10) |  | 91 | 57 % | 74 % | 24 | 10 | 5 |
| 37 | BCRASH1 (39) | Badlands | 163 | 67 % | 82 % | 29 | 20 | 5 |
| 38 | CATALIN (40) |  | 95 | 80 % | 97 % | 3 | 9 | 7 |
| 39 | CAT1 (41) | Local Liquor Store | 260 | 63 % | 79 % | 54 | 30 | 13 |
| 40 | CAT2 (42) | Small Town Bank | 267 | 57 % | 78 % | 58 | 43 | 14 |
| 41 | CAT3 (43) | Tanker Commander | 187 | 67 % | 84 % | 29 | 21 | 12 |
| 42 | CAT4 (44) | Against All Odds | 203 | 55 % | 80 % | 40 | 36 | 15 |
| 43 | CATCUT (45) |  | 55 | 84 % | 100 % | 0 | 4 | 5 |
| 44 | TRUTH1 (46) | Body Harvest | 167 | 64 % | 84 % | 26 | 23 | 11 |
| 45 | TRUTH2 (47) | Are you going to San Fierro? | 187 | 63 % | 81 % | 36 | 20 | 14 |
| 46 | BCESAR4 (48) | Wu Zi Mu | 77 | 84 % | 94 % | 5 | 4 | 3 |
| 47 | GARAG1 (49) | Wear Flowers in your Hair | 194 | 60 % | 86 % | 28 | 36 | 14 |
| 48 | DECON (50) | Deconstruction | 250 | 60 % | 78 % | 54 | 34 | 11 |
| 49 | SCRASH3 (51) | 555 WE TIP | 232 | 62 % | 83 % | 39 | 35 | 15 |
| 50 | SCRASH2 (52) | Snail Trail | 183 | 71 % | 83 % | 32 | 14 | 7 |
| 51 | WUZI1 (53) | Mountain Cloud Boys | 260 | 58 % | 80 % | 53 | 41 | 15 |
| 52 | FARLIE4 (54) | Ran Fa Li | 135 | 71 % | 87 % | 17 | 14 | 8 |
| 53 | DRIV6 (55) | Lure | 161 | 72 % | 89 % | 17 | 19 | 9 |
| 54 | WUZI2 (56) | Amphibious Assault | 228 | 68 % | 82 % | 41 | 26 | 7 |
| 55 | WUZI5 (57) | The Da Nang Thang | 218 | 59 % | 77 % | 50 | 27 | 13 |
| 56 | SYN1 (58) | Photo Opportunity | 169 | 67 % | 88 % | 20 | 23 | 12 |
| 57 | SYN2 (59) | Jizzy | 286 | 60 % | 77 % | 65 | 32 | 17 |
| 58 | SYN3 (60) | Outrider | 193 | 67 % | 87 % | 25 | 25 | 14 |
| 59 | SYND4 (61) | Ice Cold Killa | 191 | 63 % | 82 % | 35 | 24 | 12 |
| 60 | SYN6 (62) | Toreno's Last Flight | 167 | 65 % | 84 % | 27 | 18 | 13 |
| 61 | SYN7 (63) | Yay Ka-Boom-Boom | 199 | 63 % | 84 % | 31 | 32 | 10 |
| 62 | SYN5 (64) | Pier 69 | 245 | 52 % | 76 % | 58 | 41 | 18 |
| 63 | DRIV2 (65) | T-Bone Mendez | 199 | 64 % | 82 % | 36 | 29 | 7 |
| 64 | DRIV3 (66) | Mike Toreno | 184 | 65 % | 83 % | 31 | 19 | 15 |
| 65 | STEAL1 (67) | Zeroing In | 168 | 75 % | 88 % | 20 | 11 | 11 |
| 66 | STEAL2 (68) | Test Drive | 206 | 63 % | 83 % | 34 | 28 | 14 |
| 67 | STEAL4 (69) | Customs Fast Track | 256 | 58 % | 78 % | 57 | 40 | 11 |
| 68 | STEAL5 (70) | Puncture Wounds | 162 | 60 % | 81 % | 30 | 22 | 12 |
| 69 | DSKOOL (71) | Back to School | 223 | 53 % | 75 % | 55 | 41 | 9 |
| 70 | ZERO1 (72) | Air Raid | 197 | 57 % | 76 % | 47 | 26 | 11 |
| 71 | ZERO2 (73) | Supply Lines... | 149 | 64 % | 83 % | 25 | 15 | 14 |
| 72 | ZERO4 (74) | New Model Army | 212 | 56 % | 71 % | 62 | 25 | 6 |
| 73 | TORENO1 (75) | Monster | 145 | 68 % | 86 % | 20 | 18 | 9 |
| 74 | TORENO2 (76) | Highjack | 201 | 59 % | 79 % | 42 | 24 | 16 |
| 75 | DES3 (77) | Interdiction | 269 | 60 % | 76 % | 64 | 33 | 10 |
| 76 | DESERT4 (78) | Verdant Meadows | 42 | 90 % | 100 % | 0 | 4 | 0 |
| 77 | DESERT6 (79) | N.O.E. | 156 | 63 % | 81 % | 29 | 18 | 10 |
| 78 | DESERT9 (80) | Stowaway | 265 | 59 % | 79 % | 56 | 36 | 16 |
| 79 | MAF4 (81) | Black Project | 196 | 59 % | 79 % | 41 | 26 | 14 |
| 80 | DES10 (82) | Green Goo | 111 | 66 % | 85 % | 17 | 14 | 7 |
| 81 | DESERT5 (83) | Learning to Fly | 248 | 59 % | 79 % | 53 | 37 | 11 |
| 82 | CASINO1 (84) | Fender Ketchup | 174 | 70 % | 84 % | 27 | 16 | 10 |
| 83 | CASINO2 (85) | Explosive Situation | 206 | 62 % | 83 % | 34 | 34 | 10 |
| 84 | CASINO3 (86) | You've had your Chips | 168 | 60 % | 85 % | 26 | 29 | 12 |
| 85 | CASINO7 (87) | Fish in a Barrel | 37 | 89 % | 100 % | 0 | 2 | 2 |
| 86 | CASINO4 (88) | Don Peyote | 220 | 61 % | 82 % | 39 | 34 | 13 |
| 87 | CASINO5 (89) | Intensive Care | 188 | 73 % | 88 % | 23 | 20 | 8 |
| 88 | CASINO6 (90) | The Meat Business | 260 | 62 % | 79 % | 54 | 36 | 9 |
| 89 | CASINO9 (91) | Freefall | 224 | 68 % | 83 % | 38 | 25 | 9 |
| 90 | CASIN10 (92) | Saint Mark's Bistro | 219 | 66 % | 84 % | 35 | 23 | 16 |
| 91 | VCRASH1 (93) | Misappropriation | 159 | 69 % | 79 % | 33 | 12 | 5 |
| 92 | VCR2 (94) | High Noon | 142 | 70 % | 88 % | 17 | 16 | 9 |
| 93 | DOC2 (95) | Madd Dogg | 175 | 62 % | 82 % | 31 | 25 | 11 |
| 94 | HEIST1 (96) | Architectural Espionage | 203 | 58 % | 79 % | 42 | 30 | 14 |
| 95 | HEIST3 (97) | Key to her Heart | 197 | 69 % | 91 % | 18 | 29 | 15 |
| 96 | HEIST2 (98) | Dam and Blast | 211 | 60 % | 82 % | 37 | 33 | 14 |
| 97 | HEIST4 (99) | Cop Wheels | 187 | 62 % | 83 % | 32 | 23 | 16 |
| 98 | HEIST5 (100) | Up, Up and Away! | 197 | 64 % | 80 % | 39 | 22 | 9 |
| 99 | HEIST9 (101) | Breaking the Bank at Caligula's | 285 | 55 % | 77 % | 66 | 44 | 17 |
| 100 | MANSIO1 (102) | A Home In The Hills | 275 | 59 % | 80 % | 54 | 47 | 12 |
| 101 | MANSIO2 (103) | Vertical Bird | 263 | 59 % | 76 % | 62 | 33 | 14 |
| 102 | MANSIO3 (104) | Home Coming | 158 | 68 % | 87 % | 20 | 16 | 14 |
| 103 | MANSON5 (105) | Cut Throat Business | 182 | 70 % | 88 % | 22 | 24 | 9 |
| 104 | GROVE1 (106) | Beat Down on B Dup | 173 | 63 % | 82 % | 31 | 21 | 12 |
| 105 | GROVE2 (107) | Grove 4 Life | 130 | 69 % | 91 % | 12 | 16 | 12 |
| 106 | RIOT1 (108) | Riot | 116 | 73 % | 95 % | 6 | 12 | 13 |
| 107 | RIOT2 (109) | Los Desperados | 199 | 58 % | 79 % | 41 | 30 | 12 |
| 108 | FINALEA (110) |  | 231 | 55 % | 79 % | 48 | 39 | 16 |
| 109 | FINALEB (111) |  | 140 | 65 % | 84 % | 23 | 15 | 11 |
| 110 | FINALEC (112) | End Of The Line | 252 | 63 % | 81 % | 49 | 26 | 18 |
| 111 | SHRANGE (113) |  | 140 | 66 % | 84 % | 22 | 21 | 5 |
| 112 | GYMLS (114) |  | 97 | 63 % | 88 % | 12 | 13 | 11 |
| 113 | GYMSF (115) |  | 90 | 67 % | 91 % | 8 | 13 | 9 |
| 114 | GYMLV (116) |  | 93 | 67 % | 91 % | 8 | 13 | 10 |
| 115 | TRUCK (117) |  | 130 | 68 % | 79 % | 27 | 7 | 7 |
| 116 | QUARRY (118) |  | 191 | 58 % | 73 % | 51 | 22 | 7 |
| 117 | BOAT (119) |  | 178 | 56 % | 77 % | 41 | 28 | 9 |
| 118 | BSKOOL (120) |  | 164 | 59 % | 77 % | 38 | 23 | 6 |
| 119 | TAXIODD (121) |  | 150 | 65 % | 77 % | 34 | 13 | 5 |
| 120 | AMBULAN (122) |  | 128 | 66 % | 77 % | 29 | 12 | 3 |
| 121 | FIRETRU (123) |  | 138 | 62 % | 77 % | 32 | 15 | 5 |
| 122 | COPCAR (124) |  | 174 | 60 % | 69 % | 54 | 11 | 5 |
| 123 | BURGJB (125) |  | 144 | 61 % | 77 % | 33 | 19 | 4 |
| 124 | FREIGHT (126) |  | 86 | 72 % | 81 % | 16 | 5 | 3 |
| 125 | PIMP (127) |  | 132 | 67 % | 83 % | 23 | 14 | 6 |
| 126 | BLOOD (128) |  | 178 | 54 % | 84 % | 29 | 43 | 10 |
| 127 | KICKSTA (129) |  | 120 | 68 % | 86 % | 17 | 11 | 11 |
| 128 | TRIA (130) |  | 177 | 62 % | 76 % | 42 | 20 | 5 |
| 129 | BCOUR (131) |  | 147 | 63 % | 84 % | 24 | 22 | 9 |
| 130 | MTBIKER (132) |  | 179 | 64 % | 78 % | 40 | 20 | 5 |
| 131 | STUNT (133) | BMX | 79 | 80 % | 89 % | 9 | 6 | 1 |
| 132 | BUYPRO1 (134) |  | 36 | 75 % | 94 % | 2 | 5 | 2 |

Всего различных пар «миссия — команда»: 24169; умолчание 3107, хост 8147, нет 4351, пусто 1443, частично 86, VM 7035

## Недостающее в первых миссиях

Команды не в состоянии VM/хост, с числом использований в миссии и методами мира без хоста.

### INTRO — 

- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×1: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×2: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E8` SWITCH_ROADS_OFF ×34: умолчание — game.SwitchRoadsOff
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×1: умолчание — game.SetCarDensityMultiplier
- `022B` SWITCH_PED_ROADS_OFF ×4: умолчание — game.SwitchPedRoads
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×19: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×6: пусто — game.UnloadSpecialCharacter (пусто)
- `02B9` DEACTIVATE_GARAGE ×6: умолчание — game.DeactivateGarage
- `033E` DISPLAY_TEXT ×4: умолчание — text.DisplayText
- `033F` SET_TEXT_SCALE ×4: умолчание — text.SetTextScale
- `0340` SET_TEXT_COLOUR ×4: умолчание — text.SetTextColour
- `0342` SET_TEXT_CENTRE ×4: умолчание — text.SetTextCentre
- `0343` SET_TEXT_WRAPX ×4: умолчание — text.SetTextWrapX
- `0349` SET_TEXT_FONT ×1: умолчание — text.SetTextFont
- `0373` SET_CAMERA_BEHIND_PLAYER ×1: пусто — camera.SetCameraBehindPlayer (пусто)
- `0395` CLEAR_AREA ×3: умолчание — game.ClearArea
- `03DE` SET_PED_DENSITY_MULTIPLIER ×1: умолчание — game.SetPedDensityMultiplier
- `03E0` SET_TEXT_DRAW_BEFORE_FADE ×1: умолчание — text.SetTextDrawBeforeFade
- `040D` CLEAR_MISSION_AUDIO ×6: пусто — audio.ClearMissionAudio (пусто)
- `041D` SET_NEAR_CLIP ×1: пусто — camera.SetNearClip (пусто)
- `04E4` REQUEST_COLLISION ×1: пусто — game.RequestCollision (пусто)
- `0560` CREATE_RANDOM_CHAR_AS_DRIVER ×1: умолчание — peds.CreateRandomAsDriver
- `060D` SET_TEXT_DROPSHADOW ×4: умолчание — text.SetTextDropShadow
- `0776` REQUEST_IPL ×2: умолчание — game.RequestIpl
- `07FB` SWITCH_ENTRY_EXIT ×31: умолчание — game.SwitchEntryExit
- `091E` SWITCH_PED_ROADS_BACK_TO_ORIGINAL ×4: умолчание — game.SwitchPedRoads
- `092F` CAMERA_PERSIST_TRACK ×10: пусто — camera.PersistTrack (пусто)
- `0930` CAMERA_PERSIST_POS ×10: пусто — camera.PersistPos (пусто)
- `099C` CAMERA_SET_SHAKE_SIMULATION_SIMPLE ×2: умолчание — camera.ShakeSimulationSimple
- `09B2` GET_RANDOM_CAR_MODEL_IN_MEMORY ×1: умолчание — game.GetRandomCarModelInMemory
- `09BA` DISPLAY_ZONE_NAMES ×2: умолчание — game.DisplayZoneNames
- `09C8` ARE_SUBTITLES_SWITCHED_ON ×1: умолчание — game.AreSubtitlesSwitchedOn

### INTRO1 — Big Smoke

- `00BA` PRINT_BIG ×2: умолчание — text.PrintBig
- `0169` SET_FADING_COLOUR ×3: пусто — camera.SetFadingColour (пусто)
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×5: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×6: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×6: умолчание — game.SetCarDensityMultiplier
- `0229` CHANGE_CAR_COLOUR ×2: пусто — vehicles.ChangeColour (пусто)
- `022A` SWITCH_PED_ROADS_ON ×1: умолчание — game.SwitchPedRoads
- `022B` SWITCH_PED_ROADS_OFF ×1: умолчание — game.SwitchPedRoads
- `0245` SET_ANIM_GROUP_FOR_CHAR ×4: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×12: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×4: пусто — game.UnloadSpecialCharacter (пусто)
- `02C1` GET_CLOSEST_CAR_NODE ×2: умолчание — game.GetClosestCarNode
- `0373` SET_CAMERA_BEHIND_PLAYER ×3: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×3: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×11: умолчание — game.ClearArea
- `039F` TURN_CAR_TO_FACE_COORD ×2: умолчание — vehicles.TurnToFaceCoord
- `03CF` LOAD_MISSION_AUDIO ×14: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×3: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×4: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×3: пусто — audio.HasMissionAudioFinished (пусто)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×6: умолчание — game.SetPedDensityMultiplier
- `040D` CLEAR_MISSION_AUDIO ×10: пусто — audio.ClearMissionAudio (пусто)
- `041D` SET_NEAR_CLIP ×3: пусто — camera.SetNearClip (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `047A` IS_CHAR_ON_ANY_BIKE ×1: умолчание — peds.IsOnAnyBike
- `04C4` GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS ×6: умолчание — peds.GetOffsetInWorldCoords
- `04EF` REMOVE_ANIMATION ×2: пусто — game.RemoveAnimation (пусто)
- `0574` FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION ×13: пусто — vehicles.FreezePositionAndDontLoadCollision (пусто)
- `0575` FREEZE_CHAR_POSITION_AND_DONT_LOAD_COLLISION ×13: умолчание — peds.FreezePositionAndDontLoadCollision
- `060A` LOAD_CHAR_DECISION_MAKER ×1: умолчание — game.LoadCharDecisionMaker
- `070C` EXPLODE_CAR_IN_CUTSCENE ×2: умолчание — vehicles.ExplodeInCutscene
- `0732` SUPPRESS_CAR_MODEL ×1: умолчание — game.SuppressCarModel
- `0733` DONT_SUPPRESS_CAR_MODEL ×1: умолчание — game.SuppressCarModel
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×1: умолчание — game.IsPs2KeyboardKeyPressed
- `077A` SET_CHAR_RELATIONSHIP ×2: умолчание — peds.SetRelationship
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×2: умолчание — game.SetNextDesiredMoveState
- `07FB` SWITCH_ENTRY_EXIT ×2: умолчание — game.SwitchEntryExit
- `092F` CAMERA_PERSIST_TRACK ×3: пусто — camera.PersistTrack (пусто)
- `0930` CAMERA_PERSIST_POS ×3: пусто — camera.PersistPos (пусто)
- `0967` START_CHAR_FACIAL_TALK ×11: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×13: умолчание — peds.StopFacialTalk
- `09D2` ENABLE_AMBIENT_CRIME ×2: умолчание — game.EnableAmbientCrime
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×2: умолчание — peds.ShutUpForScriptedSpeech

### INTRO2 — Ryder

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `0107` CREATE_OBJECT ×2: умолчание — objects.Create
- `0108` DELETE_OBJECT ×1: умолчание — objects.Delete
- `014C` SWITCH_CAR_GENERATOR ×2: умолчание — game.SwitchCarGenerator
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×1: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×3: умолчание — game.SetCarDensityMultiplier
- `0229` CHANGE_CAR_COLOUR ×1: пусто — vehicles.ChangeColour (пусто)
- `0245` SET_ANIM_GROUP_FOR_CHAR ×2: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×8: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×3: пусто — game.UnloadSpecialCharacter (пусто)
- `0373` SET_CAMERA_BEHIND_PLAYER ×5: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×1: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×9: умолчание — game.ClearArea
- `03CF` LOAD_MISSION_AUDIO ×15: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×9: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×7: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×6: пусто — audio.HasMissionAudioFinished (пусто)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×3: умолчание — game.SetPedDensityMultiplier
- `040D` CLEAR_MISSION_AUDIO ×6: пусто — audio.ClearMissionAudio (пусто)
- `041D` SET_NEAR_CLIP ×3: пусто — camera.SetNearClip (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `043C` SET_MUSIC_DOES_FADE ×1: умолчание — audio.SetMusicDoesFade
- `04EF` REMOVE_ANIMATION ×6: пусто — game.RemoveAnimation (пусто)
- `04FA` CLEAR_EXTRA_COLOURS ×1: умолчание — game.ClearExtraColours
- `0500` IS_PLAYER_WEARING ×6: умолчание — players.IsWearing
- `0508` CLOSE_ALL_CAR_DOORS ×1: пусто — vehicles.CloseAllDoors (пусто)
- `060A` LOAD_CHAR_DECISION_MAKER ×2: умолчание — game.LoadCharDecisionMaker
- `064B` CREATE_FX_SYSTEM ×1: умолчание — effects.CreateFxSystem
- `064C` PLAY_FX_SYSTEM ×2: умолчание — effects.PlayFxSystem
- `064E` STOP_FX_SYSTEM ×3: умолчание — effects.StopFxSystem
- `0669` CREATE_FX_SYSTEM_ON_CHAR ×1: умолчание — effects.CreateFxSystemOnChar
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×1: умолчание — game.CustomPlateForNextCar
- `069A` ATTACH_OBJECT_TO_OBJECT ×1: умолчание — objects.AttachToObject
- `070B` DROP_OBJECT ×1: умолчание — peds.DropObject
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×1: умолчание — game.IsPs2KeyboardKeyPressed
- `077A` SET_CHAR_RELATIONSHIP ×2: умолчание — peds.SetRelationship
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×2: умолчание — game.SetNextDesiredMoveState
- `07FB` SWITCH_ENTRY_EXIT ×16: умолчание — game.SwitchEntryExit
- `087C` CLEAR_LOADED_SHOP ×1: умолчание — game.ClearLoadedShop
- `0883` ATTACH_FX_SYSTEM_TO_CHAR_BONE ×1: умолчание — effects.AttachFxSystemToCharBone
- `08AF` SET_CHAR_MAX_HEALTH ×4: умолчание — peds.SetMaxHealth
- `08DC` SET_BLIP_ENTRY_EXIT ×2: умолчание — game.SetBlipEntryExit
- `092F` CAMERA_PERSIST_TRACK ×2: пусто — camera.PersistTrack (пусто)
- `0930` CAMERA_PERSIST_POS ×2: пусто — camera.PersistPos (пусто)
- `0947` SET_CHAR_SAY_CONTEXT ×1: умолчание — peds.Say
- `0967` START_CHAR_FACIAL_TALK ×7: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×14: умолчание — peds.StopFacialTalk
- `09F1` REPORT_MISSION_AUDIO_EVENT_AT_CHAR ×1: умолчание — audio.ReportMissionAudioEventAtChar
- `09F6` SET_CHAR_GET_OUT_UPSIDE_DOWN_CAR ×2: пусто — peds.Set (пусто)
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×11: умолчание — peds.ShutUpForScriptedSpeech

### SWEET1 — Tagging up Turf

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `014C` SWITCH_CAR_GENERATOR ×2: умолчание — game.SwitchCarGenerator
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×3: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×1: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `0205` LOCATE_CHAR_ANY_MEANS_CAR_3D ×2: частично — objects.Locate, peds.LocateObject
- `0229` CHANGE_CAR_COLOUR ×1: пусто — vehicles.ChangeColour (пусто)
- `0245` SET_ANIM_GROUP_FOR_CHAR ×2: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×4: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×3: пусто — game.UnloadSpecialCharacter (пусто)
- `0373` SET_CAMERA_BEHIND_PLAYER ×4: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×1: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×10: умолчание — game.ClearArea
- `03CF` LOAD_MISSION_AUDIO ×14: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×11: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×11: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×9: пусто — audio.HasMissionAudioFinished (пусто)
- `040D` CLEAR_MISSION_AUDIO ×6: пусто — audio.ClearMissionAudio (пусто)
- `041D` SET_NEAR_CLIP ×2: пусто — camera.SetNearClip (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `04EF` REMOVE_ANIMATION ×3: пусто — game.RemoveAnimation (пусто)
- `054A` SET_CHAR_CAN_BE_SHOT_IN_VEHICLE ×1: пусто — peds.Set (пусто)
- `0574` FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION ×3: пусто — vehicles.FreezePositionAndDontLoadCollision (пусто)
- `0575` FREEZE_CHAR_POSITION_AND_DONT_LOAD_COLLISION ×3: умолчание — peds.FreezePositionAndDontLoadCollision
- `060A` LOAD_CHAR_DECISION_MAKER ×1: умолчание — game.LoadCharDecisionMaker
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×1: умолчание — game.CustomPlateForNextCar
- `0702` GET_PERCENTAGE_TAGGED_IN_AREA ×13: умолчание — game.GetPercentageTaggedInArea
- `0703` SET_TAG_STATUS_IN_AREA ×14: умолчание — game.SetTagStatusInArea
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×1: умолчание — game.IsPs2KeyboardKeyPressed
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×3: умолчание — game.SetNextDesiredMoveState
- `07A6` GET_NEAREST_TAG_POSITION ×1: умолчание — game.GetNearestTagPosition
- `08AF` SET_CHAR_MAX_HEALTH ×1: умолчание — peds.SetMaxHealth
- `092F` CAMERA_PERSIST_TRACK ×3: пусто — camera.PersistTrack (пусто)
- `0930` CAMERA_PERSIST_POS ×3: пусто — camera.PersistPos (пусто)
- `0967` START_CHAR_FACIAL_TALK ×4: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×9: умолчание — peds.StopFacialTalk
- `09F6` SET_CHAR_GET_OUT_UPSIDE_DOWN_CAR ×1: пусто — peds.Set (пусто)
- `09F7` REPORT_MISSION_AUDIO_EVENT_AT_CAR ×2: умолчание — audio.ReportMissionAudioEventAtCar
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×11: умолчание — peds.ShutUpForScriptedSpeech

### SWEET1B — Cleaning the Hood

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `0107` CREATE_OBJECT ×4: умолчание — objects.Create
- `014C` SWITCH_CAR_GENERATOR ×2: умолчание — game.SwitchCarGenerator
- `0169` SET_FADING_COLOUR ×1: пусто — camera.SetFadingColour (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×1: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01E7` SWITCH_ROADS_ON ×1: умолчание — game.SwitchRoadsOn
- `01E8` SWITCH_ROADS_OFF ×1: умолчание — game.SwitchRoadsOff
- `0229` CHANGE_CAR_COLOUR ×1: пусто — vehicles.ChangeColour (пусто)
- `022A` SWITCH_PED_ROADS_ON ×1: умолчание — game.SwitchPedRoads
- `022B` SWITCH_PED_ROADS_OFF ×1: умолчание — game.SwitchPedRoads
- `0245` SET_ANIM_GROUP_FOR_CHAR ×1: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×16: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×1: пусто — game.UnloadSpecialCharacter (пусто)
- `02A9` SET_CHAR_ONLY_DAMAGED_BY_PLAYER ×1: пусто — peds.Set (пусто)
- `0373` SET_CAMERA_BEHIND_PLAYER ×6: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×3: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×10: умолчание — game.ClearArea
- `03BA` CLEAR_AREA_OF_CARS ×1: умолчание — game.ClearAreaOfCars
- `03CF` LOAD_MISSION_AUDIO ×16: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×10: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×10: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×8: пусто — audio.HasMissionAudioFinished (пусто)
- `040D` CLEAR_MISSION_AUDIO ×11: пусто — audio.ClearMissionAudio (пусто)
- `041D` SET_NEAR_CLIP ×1: пусто — camera.SetNearClip (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `043C` SET_MUSIC_DOES_FADE ×2: умолчание — audio.SetMusicDoesFade
- `04EF` REMOVE_ANIMATION ×10: пусто — game.RemoveAnimation (пусто)
- `052C` SET_PLAYER_DRUNKENNESS ×3: умолчание — players.SetDrunkenness
- `0575` FREEZE_CHAR_POSITION_AND_DONT_LOAD_COLLISION ×7: умолчание — peds.FreezePositionAndDontLoadCollision
- `05C9` TASK_LOOK_ABOUT ×1: умолчание — tasks.LookAbout
- `060A` LOAD_CHAR_DECISION_MAKER ×3: умолчание — game.LoadCharDecisionMaker
- `0631` SET_GROUP_MEMBER ×6: умолчание — peds.SetGroupMember
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×1: умолчание — game.CustomPlateForNextCar
- `06C9` REMOVE_CHAR_FROM_GROUP ×9: умолчание — peds.RemoveFromGroup
- `070B` DROP_OBJECT ×14: умолчание — peds.DropObject
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×2: умолчание — game.IsPs2KeyboardKeyPressed
- `0746` SET_RELATIONSHIP ×4: умолчание — game.SetRelationship
- `077A` SET_CHAR_RELATIONSHIP ×4: умолчание — peds.SetRelationship
- `07B4` SET_PLAYER_GROUP_RECRUITMENT ×6: умолчание — players.SetGroupRecruitment
- `07CB` LISTEN_TO_PLAYER_GROUP_COMMANDS ×6: пусто — peds.Set (пусто)
- `07FB` SWITCH_ENTRY_EXIT ×17: умолчание — game.SwitchEntryExit
- `0829` TASK_DIE_NAMED_ANIM ×14: умолчание — tasks.DieNamedAnim
- `084D` ACTIVATE_INTERIOR_PEDS ×2: умолчание — game.ActivateInteriorPeds
- `0864` ENABLE_ENTRY_EXIT_PLAYER_GROUP_WARPING ×6: умолчание — game.SetEntryExitPlayerGroupWarping
- `087E` SET_CHAR_DROPS_WEAPONS_WHEN_DEAD ×1: пусто — peds.Set (пусто)
- `08AD` SET_CHAR_HAS_USED_ENTRY_EXIT ×1: умолчание — peds.SetHasUsedEntryExit
- `08AF` SET_CHAR_MAX_HEALTH ×4: умолчание — peds.SetMaxHealth
- `08DC` SET_BLIP_ENTRY_EXIT ×3: умолчание — game.SetBlipEntryExit
- `0967` START_CHAR_FACIAL_TALK ×4: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×5: умолчание — peds.StopFacialTalk
- `097A` REPORT_MISSION_AUDIO_EVENT_AT_POSITION ×2: умолчание — audio.ReportMissionAudioEventAtPosition
- `09A8` IS_CHAR_HEAD_MISSING ×1: умолчание — peds.IsHeadMissing
- `09B5` SET_CHAR_SIGNAL_AFTER_KILL ×1: пусто — peds.Set (пусто)
- `09D2` ENABLE_AMBIENT_CRIME ×2: умолчание — game.EnableAmbientCrime
- `09DD` MAKE_ROOM_IN_PLAYER_GANG_FOR_MISSION_PEDS ×1: умолчание — players.MakeRoomInGroupForMissionPeds
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×11: умолчание — peds.ShutUpForScriptedSpeech
- `0A20` SET_PLAYER_GROUP_TO_FOLLOW_ALWAYS ×1: умолчание — players.SetGroupToFollowAlways

### SWEET3 — Drive-thru

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `014C` SWITCH_CAR_GENERATOR ×2: умолчание — game.SwitchCarGenerator
- `0169` SET_FADING_COLOUR ×1: пусто — camera.SetFadingColour (пусто)
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×2: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×1: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×2: умолчание — game.SetCarDensityMultiplier
- `0229` CHANGE_CAR_COLOUR ×3: пусто — vehicles.ChangeColour (пусто)
- `0245` SET_ANIM_GROUP_FOR_CHAR ×6: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×17: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×6: пусто — game.UnloadSpecialCharacter (пусто)
- `02AC` SET_CAR_PROOFS ×2: умолчание — vehicles.SetProofs
- `0373` SET_CAMERA_BEHIND_PLAYER ×3: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×2: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×8: умолчание — game.ClearArea
- `03AF` SWITCH_STREAMING ×1: умолчание — game.SwitchStreaming
- `03CF` LOAD_MISSION_AUDIO ×18: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×8: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×8: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×8: пусто — audio.HasMissionAudioFinished (пусто)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×2: умолчание — game.SetPedDensityMultiplier
- `040D` CLEAR_MISSION_AUDIO ×20: пусто — audio.ClearMissionAudio (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `04D7` FREEZE_CHAR_POSITION ×2: умолчание — peds.FreezePosition
- `04E4` REQUEST_COLLISION ×1: пусто — game.RequestCollision (пусто)
- `0519` FREEZE_CAR_POSITION ×2: умолчание — vehicles.FreezePosition
- `05BE` TASK_DIE ×2: умолчание — tasks.Die
- `05DD` TASK_SMART_FLEE_CHAR ×10: умолчание — tasks.SmartFleeChar
- `060A` LOAD_CHAR_DECISION_MAKER ×3: умолчание — game.LoadCharDecisionMaker
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×2: умолчание — game.CustomPlateForNextCar
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×1: умолчание — game.IsPs2KeyboardKeyPressed
- `0746` SET_RELATIONSHIP ×5: умолчание — game.SetRelationship
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×6: умолчание — game.SetNextDesiredMoveState
- `092F` CAMERA_PERSIST_TRACK ×2: пусто — camera.PersistTrack (пусто)
- `0930` CAMERA_PERSIST_POS ×2: пусто — camera.PersistPos (пусто)
- `0967` START_CHAR_FACIAL_TALK ×8: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×14: умолчание — peds.StopFacialTalk
- `09D2` ENABLE_AMBIENT_CRIME ×2: умолчание — game.EnableAmbientCrime
- `09F6` SET_CHAR_GET_OUT_UPSIDE_DOWN_CAR ×6: пусто — peds.Set (пусто)
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×22: умолчание — peds.ShutUpForScriptedSpeech

### SWEET2 — Nines and AK's

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `00E1` IS_BUTTON_PRESSED ×1: умолчание — game.GetPadState, game.JustOutOfFrontEnd
- `0107` CREATE_OBJECT ×18: умолчание — objects.Create
- `0108` DELETE_OBJECT ×12: умолчание — objects.Delete
- `014C` SWITCH_CAR_GENERATOR ×2: умолчание — game.SwitchCarGenerator
- `0169` SET_FADING_COLOUR ×1: пусто — camera.SetFadingColour (пусто)
- `0177` SET_OBJECT_HEADING ×18: умолчание — objects.SetHeading
- `017B` SET_CHAR_AMMO ×9: умолчание — peds.SetAmmo
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×3: умолчание — game.SetCarDensityMultiplier
- `0229` CHANGE_CAR_COLOUR ×1: пусто — vehicles.ChangeColour (пусто)
- `0245` SET_ANIM_GROUP_FOR_CHAR ×1: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×14: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×5: пусто — game.UnloadSpecialCharacter (пусто)
- `02A9` SET_CHAR_ONLY_DAMAGED_BY_PLAYER ×1: пусто — peds.Set (пусто)
- `02AB` SET_CHAR_PROOFS ×3: умолчание — peds.SetProofs
- `02AC` SET_CAR_PROOFS ×3: умолчание — vehicles.SetProofs
- `035D` MAKE_OBJECT_TARGETTABLE ×29: умолчание — objects.SetTargettable
- `0366` HAS_OBJECT_BEEN_DAMAGED ×3: умолчание — objects.HasBeenDamaged
- `0373` SET_CAMERA_BEHIND_PLAYER ×7: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×2: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×6: умолчание — game.ClearArea
- `03CA` DOES_OBJECT_EXIST ×22: умолчание — objects.Exists
- `03CF` LOAD_MISSION_AUDIO ×20: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×16: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×16: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×15: пусто — audio.HasMissionAudioFinished (пусто)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×3: умолчание — game.SetPedDensityMultiplier
- `040D` CLEAR_MISSION_AUDIO ×6: пусто — audio.ClearMissionAudio (пусто)
- `041A` GET_AMMO_IN_CHAR_WEAPON ×1: умолчание — peds.GetAmmoInWeapon
- `041D` SET_NEAR_CLIP ×7: пусто — camera.SetNearClip (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `0458` IS_PLAYER_TARGETTING_OBJECT ×3: умолчание — players.IsTargettingObject
- `04EF` REMOVE_ANIMATION ×11: пусто — game.RemoveAnimation (пусто)
- `05D4` TASK_ACHIEVE_HEADING ×1: умолчание — tasks.AchieveHeading
- `060A` LOAD_CHAR_DECISION_MAKER ×1: умолчание — game.LoadCharDecisionMaker
- `0655` TASK_LOOK_AT_OBJECT ×1: умолчание — tasks.LookAtObject
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×2: умолчание — game.CustomPlateForNextCar
- `0723` BREAK_OBJECT ×9: умолчание — objects.Break
- `0729` TASK_USE_MOBILE_PHONE ×2: умолчание — tasks.UseMobilePhone
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×1: умолчание — game.IsPs2KeyboardKeyPressed
- `0746` SET_RELATIONSHIP ×2: умолчание — game.SetRelationship
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×3: умолчание — game.SetNextDesiredMoveState
- `07FB` SWITCH_ENTRY_EXIT ×9: умолчание — game.SwitchEntryExit
- `081A` SET_CHAR_WEAPON_SKILL ×1: пусто — peds.Set (пусто)
- `08F4` SET_SCRIPT_LIMIT_TO_GANG_SIZE ×3: умолчание — game.SetScriptLimitToGangSize
- `092F` CAMERA_PERSIST_TRACK ×1: пусто — camera.PersistTrack (пусто)
- `0930` CAMERA_PERSIST_POS ×1: пусто — camera.PersistPos (пусто)
- `0967` START_CHAR_FACIAL_TALK ×16: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×18: умолчание — peds.StopFacialTalk
- `09F6` SET_CHAR_GET_OUT_UPSIDE_DOWN_CAR ×1: пусто — peds.Set (пусто)
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×24: умолчание — peds.ShutUpForScriptedSpeech

### SWEET4 — Drive-By

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `00BB` PRINT ×4: нет
- `00C2` IS_POINT_ON_SCREEN ×1: нет
- `00E1` IS_BUTTON_PRESSED ×1: умолчание — game.GetPadState, game.JustOutOfFrontEnd
- `0107` CREATE_OBJECT ×1: умолчание — objects.Create
- `0108` DELETE_OBJECT ×1: умолчание — objects.Delete
- `010D` ALTER_WANTED_LEVEL ×1: нет
- `010E` ALTER_WANTED_LEVEL_NO_DROP ×2: нет
- `010F` IS_WANTED_LEVEL_GREATER ×1: пусто — players.GetWantedLevel (пусто)
- `014C` SWITCH_CAR_GENERATOR ×2: умолчание — game.SwitchCarGenerator
- `0151` CLEAR_ONSCREEN_COUNTER ×7: нет
- `0169` SET_FADING_COLOUR ×8: пусто — camera.SetFadingColour (пусто)
- `01C1` IS_CAR_STOPPED ×4: нет
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×33: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01F0` SET_MAX_WANTED_LEVEL ×3: умолчание — game.SetMaxWantedLevel
- `0203` LOCATE_CHAR_ON_FOOT_CAR_2D ×3: частично — objects.Locate, peds.LocateObject
- `0205` LOCATE_CHAR_ANY_MEANS_CAR_3D ×3: частично — objects.Locate, peds.LocateObject
- `0229` CHANGE_CAR_COLOUR ×1: пусто — vehicles.ChangeColour (пусто)
- `0245` SET_ANIM_GROUP_FOR_CHAR ×3: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×9: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×3: пусто — game.UnloadSpecialCharacter (пусто)
- `02AB` SET_CHAR_PROOFS ×3: умолчание — peds.SetProofs
- `02E0` IS_CHAR_SHOOTING ×4: нет
- `0335` SET_FREE_RESPRAYS ×3: нет
- `0373` SET_CAMERA_BEHIND_PLAYER ×3: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×2: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×23: умолчание — game.ClearArea
- `03C4` DISPLAY_ONSCREEN_COUNTER_WITH_STRING ×3: нет
- `03C7` SET_WANTED_MULTIPLIER ×3: нет
- `03CF` LOAD_MISSION_AUDIO ×2: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×3: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×1: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×1: пусто — audio.HasMissionAudioFinished (пусто)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×4: умолчание — game.SetPedDensityMultiplier
- `0407` GET_OFFSET_FROM_CAR_IN_WORLD_COORDS ×4: нет
- `040D` CLEAR_MISSION_AUDIO ×1: пусто — audio.ClearMissionAudio (пусто)
- `041D` SET_NEAR_CLIP ×2: пусто — camera.SetNearClip (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `043C` SET_MUSIC_DOES_FADE ×2: умолчание — audio.SetMusicDoesFade
- `0495` IS_CAR_ON_FIRE ×1: нет
- `04E1` POP_CAR_BOOT ×1: нет
- `04EF` REMOVE_ANIMATION ×5: пусто — game.RemoveAnimation (пусто)
- `0508` CLOSE_ALL_CAR_DOORS ×1: пусто — vehicles.CloseAllDoors (пусто)
- `0509` GET_DISTANCE_BETWEEN_COORDS_2D ×1: нет
- `050F` GET_MAX_WANTED_LEVEL ×1: нет
- `05DB` TASK_FLEE_CHAR ×1: нет
- `060A` LOAD_CHAR_DECISION_MAKER ×1: умолчание — game.LoadCharDecisionMaker
- `062F` CREATE_GROUP ×2: нет
- `0630` SET_GROUP_LEADER ×2: нет
- `0631` SET_GROUP_MEMBER ×6: умолчание — peds.SetGroupMember
- `0637` TASK_GO_TO_COORD_WHILE_SHOOTING ×9: нет
- `0638` TASK_STAY_IN_SAME_PLACE ×6: нет
- `0657` OPEN_CAR_DOOR ×1: нет
- `0672` TASK_DESTROY_CAR ×15: нет
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×1: умолчание — game.CustomPlateForNextCar
- `0676` TASK_SHUFFLE_TO_NEXT_CAR_SEAT ×1: нет
- `0697` POP_CAR_PANEL ×2: нет
- `0698` FIX_CAR_PANEL ×1: нет
- `06C7` TASK_CAR_TEMP_ACTION ×1: нет
- `06E3` TASK_WEAPON_ROLL ×1: нет
- `072C` SWITCH_COPS_ON_BIKES ×2: нет
- `0732` SUPPRESS_CAR_MODEL ×1: умолчание — game.SuppressCarModel
- `0733` DONT_SUPPRESS_CAR_MODEL ×1: умолчание — game.SuppressCarModel
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×1: умолчание — game.IsPs2KeyboardKeyPressed
- `0746` SET_RELATIONSHIP ×1: умолчание — game.SetRelationship
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×3: умолчание — game.SetNextDesiredMoveState
- `07B4` SET_PLAYER_GROUP_RECRUITMENT ×1: умолчание — players.SetGroupRecruitment
- `08EA` SET_CREATE_RANDOM_GANG_MEMBERS ×2: нет
- `092F` CAMERA_PERSIST_TRACK ×1: пусто — camera.PersistTrack (пусто)
- `0930` CAMERA_PERSIST_POS ×1: пусто — camera.PersistPos (пусто)
- `0967` START_CHAR_FACIAL_TALK ×1: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×1: умолчание — peds.StopFacialTalk
- `099E` SET_CREATE_RANDOM_COPS ×3: нет
- `09F6` SET_CHAR_GET_OUT_UPSIDE_DOWN_CAR ×3: пусто — peds.Set (пусто)
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×2: умолчание — peds.ShutUpForScriptedSpeech

### HOODS5 — Sweet's Girl

- `00AD` SET_CAR_CRUISE_SPEED ×6: нет
- `00AF` SET_CAR_MISSION ×6: нет
- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `00BB` PRINT ×11: нет
- `00C2` IS_POINT_ON_SCREEN ×1: нет
- `00E1` IS_BUTTON_PRESSED ×2: умолчание — game.GetPadState, game.JustOutOfFrontEnd
- `014C` SWITCH_CAR_GENERATOR ×2: умолчание — game.SwitchCarGenerator
- `0151` CLEAR_ONSCREEN_COUNTER ×2: нет
- `0172` GET_CHAR_HEADING ×1: нет
- `0174` GET_CAR_HEADING ×1: нет
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×5: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×3: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01E8` SWITCH_ROADS_OFF ×2: умолчание — game.SwitchRoadsOff
- `01EA` GET_MAXIMUM_NUMBER_OF_PASSENGERS ×1: умолчание — vehicles.GetMaximumNumberOfPassengers
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×4: умолчание — game.SetCarDensityMultiplier
- `01F4` IS_CAR_UPSIDEDOWN ×1: нет
- `0207` LOCATE_CHAR_IN_CAR_CAR_3D ×2: частично — objects.Locate, peds.LocateObject
- `022B` SWITCH_PED_ROADS_OFF ×2: умолчание — game.SwitchPedRoads
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×8: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×1: пусто — game.UnloadSpecialCharacter (пусто)
- `02A9` SET_CHAR_ONLY_DAMAGED_BY_PLAYER ×4: пусто — peds.Set (пусто)
- `02AB` SET_CHAR_PROOFS ×4: умолчание — peds.SetProofs
- `02E3` GET_CAR_SPEED ×1: нет
- `0338` SET_CAR_VISIBLE ×2: нет
- `0373` SET_CAMERA_BEHIND_PLAYER ×3: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×1: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×1: умолчание — game.ClearArea
- `03BA` CLEAR_AREA_OF_CARS ×2: умолчание — game.ClearAreaOfCars
- `03C0` STORE_CAR_CHAR_IS_IN_NO_SAVE ×1: нет
- `03C4` DISPLAY_ONSCREEN_COUNTER_WITH_STRING ×1: нет
- `03C7` SET_WANTED_MULTIPLIER ×2: нет
- `03CF` LOAD_MISSION_AUDIO ×7: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×1: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×1: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×3: пусто — audio.HasMissionAudioFinished (пусто)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×4: умолчание — game.SetPedDensityMultiplier
- `040D` CLEAR_MISSION_AUDIO ×3: пусто — audio.ClearMissionAudio (пусто)
- `042B` CLEAR_AREA_OF_CHARS ×1: нет
- `0431` IS_CAR_PASSENGER_SEAT_FREE ×2: нет
- `0432` GET_CHAR_IN_CAR_PASSENGER_SEAT ×2: нет
- `0441` GET_CAR_MODEL ×2: нет
- `04D3` GET_NTH_CLOSEST_CAR_NODE ×1: нет
- `04D7` FREEZE_CHAR_POSITION ×2: умолчание — peds.FreezePosition
- `04E4` REQUEST_COLLISION ×2: пусто — game.RequestCollision (пусто)
- `04EF` REMOVE_ANIMATION ×2: пусто — game.RemoveAnimation (пусто)
- `0509` GET_DISTANCE_BETWEEN_COORDS_2D ×1: нет
- `051A` HAS_CHAR_BEEN_DAMAGED_BY_CHAR ×1: умолчание — peds.HasBeenDamagedByChar, peds.IsRespondingToEvent
- `05B9` TASK_PAUSE ×4: нет
- `05BE` TASK_DIE ×1: умолчание — tasks.Die
- `05F5` TASK_FOLLOW_PATH_NODES_TO_COORD ×3: нет
- `0604` GET_HEADING_FROM_VECTOR_2D ×1: нет
- `060A` LOAD_CHAR_DECISION_MAKER ×3: умолчание — game.LoadCharDecisionMaker
- `0631` SET_GROUP_MEMBER ×4: умолчание — peds.SetGroupMember
- `065C` REMOVE_DECISION_MAKER ×2: нет
- `06C5` SKIP_TO_END_AND_STOP_PLAYBACK_RECORDED_CAR ×2: нет
- `06C7` TASK_CAR_TEMP_ACTION ×5: нет
- `06C9` REMOVE_CHAR_FROM_GROUP ×2: умолчание — peds.RemoveFromGroup
- `06D0` SWITCH_EMERGENCY_SERVICES ×1: нет
- `06EE` IS_GROUP_MEMBER ×2: нет
- `0708` CLEAR_CHAR_DECISION_MAKER_EVENT_RESPONSE ×4: нет
- `0709` ADD_CHAR_DECISION_MAKER_EVENT_RESPONSE ×1: нет
- `0729` TASK_USE_MOBILE_PHONE ×6: умолчание — tasks.UseMobilePhone
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×3: умолчание — game.IsPs2KeyboardKeyPressed
- `073B` SET_CAR_CAN_GO_AGAINST_TRAFFIC ×2: нет
- `0746` SET_RELATIONSHIP ×2: умолчание — game.SetRelationship
- `074D` TASK_SHOOT_AT_CHAR ×2: нет
- `0770` SET_CHAR_IS_TARGET_PRIORITY ×5: нет
- `077A` SET_CHAR_RELATIONSHIP ×1: умолчание — peds.SetRelationship
- `077B` CLEAR_CHAR_RELATIONSHIP ×1: нет
- `07CB` LISTEN_TO_PLAYER_GROUP_COMMANDS ×4: пусто — peds.Set (пусто)
- `0811` GET_CAR_CHAR_IS_USING ×8: нет
- `0816` SET_CHAR_KINDA_STAY_IN_SAME_PLACE ×1: нет
- `0818` IS_CHAR_IN_AIR ×1: нет
- `088B` SET_VEHICLE_AIR_RESISTANCE_MULTIPLIER ×5: нет
- `08D0` IS_SKIP_CUTSCENE_BUTTON_PRESSED ×1: нет
- `08EA` SET_CREATE_RANDOM_GANG_MEMBERS ×2: нет
- `08EC` GET_VEHICLE_CLASS ×1: нет
- `08F4` SET_SCRIPT_LIMIT_TO_GANG_SIZE ×2: умолчание — game.SetScriptLimitToGangSize
- `08F6` MAKE_PLAYER_GANG_REAPPEAR ×3: нет
- `08FB` SET_COORD_BLIP_APPEARANCE ×1: нет
- `091D` SWITCH_ROADS_BACK_TO_ORIGINAL ×4: нет
- `091E` SWITCH_PED_ROADS_BACK_TO_ORIGINAL ×3: умолчание — game.SwitchPedRoads
- `0949` ATTACH_MISSION_AUDIO_TO_CHAR ×1: умолчание — audio.AttachMissionAudioToChar
- `094E` DISABLE_CHAR_SPEECH ×1: умолчание — peds.DisableSpeech
- `094F` ENABLE_CHAR_SPEECH ×2: умолчание — peds.EnableSpeech
- `0967` START_CHAR_FACIAL_TALK ×1: умолчание — peds.StartFacialTalk
- `0968` STOP_CHAR_FACIAL_TALK ×1: умолчание — peds.StopFacialTalk
- `0972` SET_CHAR_COORDINATES_NO_OFFSET ×3: нет
- `09DE` IS_CHAR_GETTING_IN_TO_A_CAR ×1: нет
- `0A20` SET_PLAYER_GROUP_TO_FOLLOW_ALWAYS ×2: умолчание — players.SetGroupToFollowAlways

### SWEET6 — Cesar Vialpando

- `00AD` SET_CAR_CRUISE_SPEED ×1: нет
- `00AE` SET_CAR_DRIVING_STYLE ×1: нет
- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `00BB` PRINT ×1: нет
- `00E1` IS_BUTTON_PRESSED ×12: умолчание — game.GetPadState, game.JustOutOfFrontEnd
- `010B` STORE_SCORE ×2: нет
- `0137` IS_CAR_MODEL ×1: нет
- `014C` SWITCH_CAR_GENERATOR ×1: умолчание — game.SwitchCarGenerator
- `0151` CLEAR_ONSCREEN_COUNTER ×2: нет
- `0174` GET_CAR_HEADING ×2: нет
- `01B0` LOCATE_STOPPED_CAR_3D ×1: нет
- `01C1` IS_CAR_STOPPED ×2: нет
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×9: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×8: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01E9` GET_NUMBER_OF_PASSENGERS ×1: нет
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×6: умолчание — game.SetCarDensityMultiplier
- `0221` APPLY_BRAKES_TO_PLAYERS_CAR ×2: нет
- `0229` CHANGE_CAR_COLOUR ×21: пусто — vehicles.ChangeColour (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×25: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0299` ACTIVATE_GARAGE ×4: нет
- `02A0` IS_CHAR_STOPPED ×1: нет
- `02AA` SET_CAR_ONLY_DAMAGED_BY_PLAYER ×5: нет
- `02AC` SET_CAR_PROOFS ×4: умолчание — vehicles.SetProofs
- `02B9` DEACTIVATE_GARAGE ×2: умолчание — game.DeactivateGarage
- `02C2` CAR_GOTO_COORDINATES_ACCURATE ×1: нет
- `02F6` SIN ×1: нет
- `02F7` COS ×1: нет
- `033E` DISPLAY_TEXT ×3: умолчание — text.DisplayText
- `033F` SET_TEXT_SCALE ×7: умолчание — text.SetTextScale
- `0340` SET_TEXT_COLOUR ×7: умолчание — text.SetTextColour
- `0341` SET_TEXT_JUSTIFY ×2: нет
- `0342` SET_TEXT_CENTRE ×3: умолчание — text.SetTextCentre
- `0343` SET_TEXT_WRAPX ×4: умолчание — text.SetTextWrapX
- `0345` SET_TEXT_BACKGROUND ×1: нет
- `0348` SET_TEXT_PROPORTIONAL ×4: нет
- `0373` SET_CAMERA_BEHIND_PLAYER ×1: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×3: пусто — game.LoadAllModelsNow (пусто)
- `0393` SET_CHAR_ANIM_SPEED ×1: нет
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×5: умолчание — game.ClearArea
- `03A2` SET_CAR_STATUS ×9: нет
- `03A8` SAVE_FLOAT_TO_DEBUG_FILE ×6: нет
- `03A9` SAVE_NEWLINE_TO_DEBUG_FILE ×2: нет
- `03C0` STORE_CAR_CHAR_IS_IN_NO_SAVE ×8: нет
- `03C8` SET_CAMERA_IN_FRONT_OF_PLAYER ×1: нет
- `03CF` LOAD_MISSION_AUDIO ×5: умолчание — audio.LoadMissionAudio (заглушка)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×6: умолчание — game.SetPedDensityMultiplier
- `03E4` SET_TEXT_RIGHT_JUSTIFY ×1: нет
- `040D` CLEAR_MISSION_AUDIO ×15: пусто — audio.ClearMissionAudio (пусто)
- `041E` SET_RADIO_CHANNEL ×1: умолчание — audio.SetRadioChannel
- `0431` IS_CAR_PASSENGER_SEAT_FREE ×2: нет
- `0432` GET_CHAR_IN_CAR_PASSENGER_SEAT ×1: нет
- `045A` DISPLAY_TEXT_WITH_NUMBER ×3: нет
- `0464` ATTACH_CHAR_TO_CAR ×2: нет
- `04D7` FREEZE_CHAR_POSITION ×2: умолчание — peds.FreezePosition
- `04E4` REQUEST_COLLISION ×1: пусто — game.RequestCollision (пусто)
- `04EF` REMOVE_ANIMATION ×8: пусто — game.RemoveAnimation (пусто)
- `0519` FREEZE_CAR_POSITION ×9: умолчание — vehicles.FreezePosition
- `051A` HAS_CHAR_BEEN_DAMAGED_BY_CHAR ×1: умолчание — peds.HasBeenDamagedByChar, peds.IsRespondingToEvent
- `051C` HAS_CAR_BEEN_DAMAGED_BY_CHAR ×1: нет
- `056E` DOES_VEHICLE_EXIST ×10: нет
- `0581` DISPLAY_RADAR ×2: нет
- `05B6` SAVE_STRING_TO_DEBUG_FILE ×2: нет
- `05B9` TASK_PAUSE ×5: нет
- `05ED` PAUSE_PLAYBACK_RECORDED_CAR ×1: нет
- `05EE` UNPAUSE_PLAYBACK_RECORDED_CAR ×1: нет
- `0604` GET_HEADING_FROM_VECTOR_2D ×1: нет
- `060A` LOAD_CHAR_DECISION_MAKER ×2: умолчание — game.LoadCharDecisionMaker
- `065C` REMOVE_DECISION_MAKER ×2: нет
- `065D` VIEW_INTEGER_VARIABLE ×13: нет
- `068D` GET_ACTIVE_CAMERA_COORDINATES ×1: нет
- `068E` GET_ACTIVE_CAMERA_POINT_AT ×1: нет
- `0732` SUPPRESS_CAR_MODEL ×1: умолчание — game.SuppressCarModel
- `0733` DONT_SUPPRESS_CAR_MODEL ×1: умолчание — game.SuppressCarModel
- `0736` IS_PS2_KEYBOARD_KEY_JUST_PRESSED ×13: нет
- `076F` IS_MESSAGE_BEING_DISPLAYED ×4: нет
- `077A` SET_CHAR_RELATIONSHIP ×1: умолчание — peds.SetRelationship
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×3: умолчание — game.SetNextDesiredMoveState
- `07D5` APPLY_FORCE_TO_CAR ×5: нет
- `07F5` CONTROL_CAR_HYDRAULICS ×10: нет
- `07FF` SET_CAR_HYDRAULICS ×7: нет
- `0803` DOES_CAR_HAVE_HYDRAULICS ×14: нет
- `0826` DISPLAY_HUD ×1: нет
- `086A` CLEAR_ALL_VIEW_VARIABLES ×1: нет
- `08F5` MAKE_PLAYER_GANG_DISAPPEAR ×1: нет
- `08F6` MAKE_PLAYER_GANG_REAPPEAR ×2: нет
- `0917` SWITCH_AUDIO_ZONE ×2: нет
- `0937` DRAW_WINDOW ×2: нет
- `09FA` HAS_GAME_JUST_RETURNED_FROM_FRONTEND ×1: нет
- `09FE` RESET_VEHICLE_HYDRAULICS ×3: нет
- `0A0F` HAS_LANGUAGE_CHANGED ×1: нет
- `0A32` IS_CHAR_ATTACHED_TO_ANY_CAR ×1: нет

### SWEET7 — Los Sepulcros

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `00E1` IS_BUTTON_PRESSED ×2: умолчание — game.GetPadState, game.JustOutOfFrontEnd
- `014F` CLEAR_ONSCREEN_TIMER ×4: нет
- `0169` SET_FADING_COLOUR ×2: пусто — camera.SetFadingColour (пусто)
- `01C1` IS_CAR_STOPPED ×5: нет
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×19: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×4: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01E7` SWITCH_ROADS_ON ×3: умолчание — game.SwitchRoadsOn
- `01E8` SWITCH_ROADS_OFF ×3: умолчание — game.SwitchRoadsOff
- `01F7` SET_POLICE_IGNORE_PLAYER ×5: нет
- `0226` GET_CHAR_HEALTH ×2: нет
- `0229` CHANGE_CAR_COLOUR ×4: пусто — vehicles.ChangeColour (пусто)
- `022A` SWITCH_PED_ROADS_ON ×2: умолчание — game.SwitchPedRoads
- `022B` SWITCH_PED_ROADS_OFF ×2: умолчание — game.SwitchPedRoads
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×24: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0296` UNLOAD_SPECIAL_CHARACTER ×2: пусто — game.UnloadSpecialCharacter (пусто)
- `029B` CREATE_OBJECT_NO_OFFSET ×1: умолчание — objects.Create
- `02A9` SET_CHAR_ONLY_DAMAGED_BY_PLAYER ×4: пусто — peds.Set (пусто)
- `02AC` SET_CAR_PROOFS ×7: умолчание — vehicles.SetProofs
- `035F` ADD_ARMOUR_TO_CHAR ×2: нет
- `0373` SET_CAMERA_BEHIND_PLAYER ×7: пусто — camera.SetCameraBehindPlayer (пусто)
- `038B` LOAD_ALL_MODELS_NOW ×1: пусто — game.LoadAllModelsNow (пусто)
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×11: умолчание — game.ClearArea
- `03BF` SET_EVERYONE_IGNORE_PLAYER ×3: нет
- `03C3` DISPLAY_ONSCREEN_TIMER_WITH_STRING ×1: нет
- `03CF` LOAD_MISSION_AUDIO ×3: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×4: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×2: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×1: пусто — audio.HasMissionAudioFinished (пусто)
- `03D7` SET_MISSION_AUDIO_POSITION ×1: нет
- `040D` CLEAR_MISSION_AUDIO ×3: пусто — audio.ClearMissionAudio (пусто)
- `041E` SET_RADIO_CHANNEL ×6: умолчание — audio.SetRadioChannel
- `0477` SET_CAR_TEMP_ACTION ×1: нет
- `0495` IS_CAR_ON_FIRE ×1: нет
- `04EF` REMOVE_ANIMATION ×7: пусто — game.RemoveAnimation (пусто)
- `0508` CLOSE_ALL_CAR_DOORS ×1: пусто — vehicles.CloseAllDoors (пусто)
- `050F` GET_MAX_WANTED_LEVEL ×1: нет
- `0519` FREEZE_CAR_POSITION ×8: умолчание — vehicles.FreezePosition
- `051A` HAS_CHAR_BEEN_DAMAGED_BY_CHAR ×13: умолчание — peds.HasBeenDamagedByChar, peds.IsRespondingToEvent
- `054A` SET_CHAR_CAN_BE_SHOT_IN_VEHICLE ×1: пусто — peds.Set (пусто)
- `05BE` TASK_DIE ×1: умолчание — tasks.Die
- `05D4` TASK_ACHIEVE_HEADING ×3: умолчание — tasks.AchieveHeading
- `05DD` TASK_SMART_FLEE_CHAR ×11: умолчание — tasks.SmartFleeChar
- `060A` LOAD_CHAR_DECISION_MAKER ×4: умолчание — game.LoadCharDecisionMaker
- `0623` INCREMENT_INT_STAT ×3: частично — game.DecrementStat, game.DisplayScriptStatUpdateMessage
- `0631` SET_GROUP_MEMBER ×2: умолчание — peds.SetGroupMember
- `0637` TASK_GO_TO_COORD_WHILE_SHOOTING ×9: нет
- `0638` TASK_STAY_IN_SAME_PLACE ×20: нет
- `0648` SET_FOLLOW_NODE_THRESHOLD_DISTANCE ×7: нет
- `0657` OPEN_CAR_DOOR ×2: нет
- `0667` TASK_AIM_GUN_AT_COORD ×2: нет
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×1: умолчание — game.CustomPlateForNextCar
- `0688` TASK_TOGGLE_PED_THREAT_SCANNER ×1: нет
- `06C9` REMOVE_CHAR_FROM_GROUP ×2: умолчание — peds.RemoveFromGroup
- `06EE` IS_GROUP_MEMBER ×10: нет
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×2: умолчание — game.IsPs2KeyboardKeyPressed
- `0746` SET_RELATIONSHIP ×3: умолчание — game.SetRelationship
- `076D` GET_ZONE_GANG_STRENGTH ×2: нет
- `078F` TASK_CLIMB ×3: нет
- `07B4` SET_PLAYER_GROUP_RECRUITMENT ×3: умолчание — players.SetGroupRecruitment
- `07F6` GET_GROUP_SIZE ×2: нет
- `0856` SET_CHAR_ALLOWED_TO_DUCK ×2: нет
- `085B` TASK_KINDA_STAY_IN_SAME_PLACE ×1: нет
- `087F` SET_CHAR_NEVER_LEAVES_GROUP ×2: нет
- `08AF` SET_CHAR_MAX_HEALTH ×6: умолчание — peds.SetMaxHealth
- `0940` SET_GROUP_FOLLOW_STATUS ×2: нет
- `0956` FIND_MAX_NUMBER_OF_GROUP_MEMBERS ×2: нет
- `09F6` SET_CHAR_GET_OUT_UPSIDE_DOWN_CAR ×4: пусто — peds.Set (пусто)
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×3: умолчание — peds.ShutUpForScriptedSpeech

### TWAR7 — OG Loc

- `00BA` PRINT_BIG ×1: умолчание — text.PrintBig
- `0107` CREATE_OBJECT ×1: умолчание — objects.Create
- `0108` DELETE_OBJECT ×1: умолчание — objects.Delete
- `0169` SET_FADING_COLOUR ×2: пусто — camera.SetFadingColour (пусто)
- `0172` GET_CHAR_HEADING ×1: нет
- `01C1` IS_CAR_STOPPED ×1: нет
- `01C2` MARK_CHAR_AS_NO_LONGER_NEEDED ×14: пусто — peds.MarkAsNoLongerNeeded (пусто)
- `01C3` MARK_CAR_AS_NO_LONGER_NEEDED ×12: пусто — vehicles.MarkAsNoLongerNeeded (пусто)
- `01E3` PRINT_WITH_NUMBER_BIG ×1: умолчание — text.PrintWithNumberBig
- `01E7` SWITCH_ROADS_ON ×50: умолчание — game.SwitchRoadsOn
- `01E8` SWITCH_ROADS_OFF ×25: умолчание — game.SwitchRoadsOff
- `01EB` SET_CAR_DENSITY_MULTIPLIER ×2: умолчание — game.SetCarDensityMultiplier
- `0221` APPLY_BRAKES_TO_PLAYERS_CAR ×2: нет
- `0229` CHANGE_CAR_COLOUR ×2: пусто — vehicles.ChangeColour (пусто)
- `0245` SET_ANIM_GROUP_FOR_CHAR ×4: пусто — peds.SetAnimGroup (пусто)
- `0249` MARK_MODEL_AS_NO_LONGER_NEEDED ×13: пусто — game.MarkModelAsNoLongerNeeded (пусто)
- `0294` SET_CAN_RESPRAY_CAR ×2: нет
- `0296` UNLOAD_SPECIAL_CHARACTER ×7: пусто — game.UnloadSpecialCharacter (пусто)
- `02A9` SET_CHAR_ONLY_DAMAGED_BY_PLAYER ×4: пусто — peds.Set (пусто)
- `02AA` SET_CAR_ONLY_DAMAGED_BY_PLAYER ×1: нет
- `02AB` SET_CHAR_PROOFS ×2: умолчание — peds.SetProofs
- `02AC` SET_CAR_PROOFS ×2: умолчание — vehicles.SetProofs
- `02C0` GET_CLOSEST_CHAR_NODE ×1: нет
- `02CB` IS_CHAR_ON_SCREEN ×1: нет
- `0364` HAS_CHAR_SPOTTED_CHAR ×22: нет
- `0373` SET_CAMERA_BEHIND_PLAYER ×6: пусто — camera.SetCameraBehindPlayer (пусто)
- `0376` CREATE_RANDOM_CHAR ×4: нет
- `038B` LOAD_ALL_MODELS_NOW ×9: пусто — game.LoadAllModelsNow (пусто)
- `038F` LOAD_SPRITE ×4: нет
- `0390` LOAD_TEXTURE_DICTIONARY ×2: нет
- `0391` REMOVE_TEXTURE_DICTIONARY ×2: нет
- `0394` PLAY_MISSION_PASSED_TUNE ×1: умолчание — audio.PlayMissionPassedTune
- `0395` CLEAR_AREA ×21: умолчание — game.ClearArea
- `03A1` DRAW_SPHERE ×7: нет
- `03AF` SWITCH_STREAMING ×1: умолчание — game.SwitchStreaming
- `03CF` LOAD_MISSION_AUDIO ×3: умолчание — audio.LoadMissionAudio (заглушка)
- `03D0` HAS_MISSION_AUDIO_LOADED ×3: пусто — audio.HasMissionAudioLoaded (пусто)
- `03D1` PLAY_MISSION_AUDIO ×2: пусто — audio.PlayMissionAudio (пусто)
- `03D2` HAS_MISSION_AUDIO_FINISHED ×2: пусто — audio.HasMissionAudioFinished (пусто)
- `03DE` SET_PED_DENSITY_MULTIPLIER ×4: умолчание — game.SetPedDensityMultiplier
- `03FE` SET_CHAR_MONEY ×1: нет
- `040D` CLEAR_MISSION_AUDIO ×58: пусто — audio.ClearMissionAudio (пусто)
- `041E` SET_RADIO_CHANNEL ×2: умолчание — audio.SetRadioChannel
- `0470` GET_CURRENT_CHAR_WEAPON ×1: нет
- `04E4` REQUEST_COLLISION ×3: пусто — game.RequestCollision (пусто)
- `04EF` REMOVE_ANIMATION ×10: пусто — game.RemoveAnimation (пусто)
- `0509` GET_DISTANCE_BETWEEN_COORDS_2D ×1: нет
- `051A` HAS_CHAR_BEEN_DAMAGED_BY_CHAR ×12: умолчание — peds.HasBeenDamagedByChar, peds.IsRespondingToEvent
- `051C` HAS_CAR_BEEN_DAMAGED_BY_CHAR ×12: нет
- `0560` CREATE_RANDOM_CHAR_AS_DRIVER ×10: умолчание — peds.CreateRandomAsDriver
- `0563` ENSURE_PLAYER_HAS_DRIVE_BY_WEAPON ×1: нет
- `05B9` TASK_PAUSE ×1: нет
- `05BE` TASK_DIE ×1: умолчание — tasks.Die
- `05D4` TASK_ACHIEVE_HEADING ×3: умолчание — tasks.AchieveHeading
- `05DB` TASK_FLEE_CHAR ×6: нет
- `060A` LOAD_CHAR_DECISION_MAKER ×1: умолчание — game.LoadCharDecisionMaker
- `060F` SET_SENSE_RANGE ×2: нет
- `0631` SET_GROUP_MEMBER ×3: умолчание — peds.SetGroupMember
- `0632` REMOVE_GROUP ×1: нет
- `0648` SET_FOLLOW_NODE_THRESHOLD_DISTANCE ×1: нет
- `0667` TASK_AIM_GUN_AT_COORD ×1: нет
- `0674` CUSTOM_PLATE_FOR_NEXT_CAR ×39: умолчание — game.CustomPlateForNextCar
- `06AD` SET_GROUP_DECISION_MAKER ×1: нет
- `06AE` LOAD_GROUP_DECISION_MAKER ×1: нет
- `06C9` REMOVE_CHAR_FROM_GROUP ×4: умолчание — peds.RemoveFromGroup
- `06DB` DELETE_ALL_TRAINS ×1: нет
- `06EE` IS_GROUP_MEMBER ×8: нет
- `0708` CLEAR_CHAR_DECISION_MAKER_EVENT_RESPONSE ×2: нет
- `0709` ADD_CHAR_DECISION_MAKER_EVENT_RESPONSE ×1: нет
- `072B` TASK_WARP_CHAR_INTO_CAR_AS_PASSENGER ×1: нет
- `0735` IS_PS2_KEYBOARD_KEY_PRESSED ×3: умолчание — game.IsPs2KeyboardKeyPressed
- `0749` CLEAR_GROUP_DECISION_MAKER_EVENT_RESPONSE ×4: нет
- `074A` ADD_GROUP_DECISION_MAKER_EVENT_RESPONSE ×2: нет
- `077A` SET_CHAR_RELATIONSHIP ×1: умолчание — peds.SetRelationship
- `07A1` SET_NEXT_DESIRED_MOVE_STATE ×5: умолчание — game.SetNextDesiredMoveState
- `07B4` SET_PLAYER_GROUP_RECRUITMENT ×1: умолчание — players.SetGroupRecruitment
- `07E5` COPY_CHAR_DECISION_MAKER ×1: умолчание — game.CopyCharDecisionMaker
- `07EE` SET_CAR_ALWAYS_CREATE_SKIDS ×3: нет
- `07FB` SWITCH_ENTRY_EXIT ×2: умолчание — game.SwitchEntryExit
- `0816` SET_CHAR_KINDA_STAY_IN_SAME_PLACE ×3: нет
- `0844` IS_VAR_TEXT_LABEL_EMPTY ×1: нет
- `087D` SET_GROUP_SEQUENCE ×1: нет
- `08F5` MAKE_PLAYER_GANG_DISAPPEAR ×7: нет
- `08F6` MAKE_PLAYER_GANG_REAPPEAR ×7: нет
- `091D` SWITCH_ROADS_BACK_TO_ORIGINAL ×50: нет
- `0951` CLEAR_SKIP ×1: нет
- `097A` REPORT_MISSION_AUDIO_EVENT_AT_POSITION ×2: умолчание — audio.ReportMissionAudioEventAtPosition
- `09B2` GET_RANDOM_CAR_MODEL_IN_MEMORY ×6: умолчание — game.GetRandomCarModelInMemory
- `09D2` ENABLE_AMBIENT_CRIME ×2: умолчание — game.EnableAmbientCrime
- `09DD` MAKE_ROOM_IN_PLAYER_GANG_FOR_MISSION_PEDS ×3: умолчание — players.MakeRoomInGroupForMissionPeds
- `09E0` SET_UP_SKIP_FOR_SPECIFIC_VEHICLE ×1: нет
- `09F4` IGNORE_HEIGHT_DIFFERENCE_FOLLOWING_NODES ×1: нет
- `09F5` SHUT_ALL_CHARS_UP ×9: нет
- `09F6` SET_CHAR_GET_OUT_UPSIDE_DOWN_CAR ×6: пусто — peds.Set (пусто)
- `0A09` SHUT_CHAR_UP_FOR_SCRIPTED_SPEECH ×26: умолчание — peds.ShutUpForScriptedSpeech
- `0A20` SET_PLAYER_GROUP_TO_FOLLOW_ALWAYS ×1: умолчание — players.SetGroupToFollowAlways
- `0A35` SET_UP_SKIP_FOR_VEHICLE_FINISHED_BY_SCRIPT ×1: нет
- `0A36` IS_SKIP_WAITING_FOR_SCRIPT_TO_FADE_IN ×1: нет

