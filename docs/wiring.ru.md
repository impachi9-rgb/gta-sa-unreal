# Подключение к игре: что портировано, но игра не вызывает

Файл пишет `python tools/core_host_usage.py --write docs/wiring.ru.md`; руками не править.
Координатор обновляет его после каждой пачки слияний. Здесь — локальный список работы
«подключить к игре». На GitHub отдельных задач под это нет: в каждой задаче бэклога, открытой и
закрытой, только строка **In game** с тем же состоянием (`tools/sync_backlog.py`), так что
внешний контрибьютор не возьмёт эту работу случайно. Как считается состояние — в
`docs/notes/core-host-usage.ru.md` (ADR 0211).

- **не подключена** — хост (`Source/SaUnreal`) не называет ни одного публичного символа системы;
- **частично** — часть символов вызывается только из тестов или никем.

Итого систем: 280 — не подключено 16, частично 225, подключено 38.

## Не подключены

| Система | Состояние | Хост | Через ядро | Только тесты | Никто | Что даст в игре |
|---|---|---|---|---|---|---|
| `AudioSmoothFades` | не подключена | 0 | 0 | 26 | 0 | Must create a suspended worker whose entry calls context.Run(*this); identity -1 fails. |
| `ColourOctree` | не подключена | 0 | 0 | 21 | 0 | COctTree — квантование цветов в палитру (в exe им пользуется сборка текстур одежды); отдельно эффекта нет. |
| `MatrixPrimitives` | не подключена | 0 | 0 | 17 | 0 | RenderWare's four non-vector words are opaque except for the update flag mask. |
| `MemoryManager` | не подключена | 0 | 0 | 15 | 1 | Metadata is explicit; the portable core never reads a native descriptor before a pointer. |
| `MatrixLinkLists` | не подключена | 0 | 0 | 14 | 0 | Пул матриц CMatrixLink (used1/used2/free) — служебный, видимого эффекта нет. |
| `CoreGeometry` | не подключена | 0 | 0 | 12 | 0 | Геометрия ядра (CVector/CMatrix-операции) — служебная, видимого эффекта нет. |
| `Scripted2dEffects` | не подключена | 0 | 0 | 8 | 3 | 2D-эффекты, заданные скриптом (точки притяжения пешеходов, места сидения) — миссии и магазины. |
| `PadSupport` | не подключена | 0 | 0 | 10 | 0 | Опрос геймпада/руля (CPad support) — точность управления с геймпада. |
| `InputDeviceState` | не подключена | 0 | 0 | 8 | 0 | CControllerState и состояния мыши/клавиатуры — служебные, для точного ввода. |
| `BuildingLifecycle` | не подключена | 0 | 0 | 7 | 0 | Служебные методы CBuilding (PreRender, пустой ProcessControl) — видимого эффекта сами не дают. |
| `DummyLifecycle` | не подключена | 0 | 0 | 7 | 0 | Конструкторы CDummy/CDummyObject (dummy из объекта и обратно) — основа смены dummy на объект у игрока. |
| `FurnitureSubgroups` | не подключена | 0 | 0 | 7 | 0 | Мебель процедурных интерьеров (подгруппы furnitur.dat) — наполнение домов при входе (кражи). |
| `TypedPools` | не подключена | 0 | 0 | 6 | 0 | Пулы сущностей по типам (CPool) — служебные, видимого эффекта нет. |
| `Bridge` | не подключена | 0 | 0 | 5 | 0 | Мост на PC: функции пустые (Init/Update ничего не делают, огни не мигают) — видимого эффекта нет. |
| `ModelIndices` | не подключена | 0 | 0 | 2 | 1 | Имена индексов моделей — служебные. |
| `PoolSlots` | не подключена | 0 | 0 | 1 | 0 | Флаги слотов пула (свободен/поколение) — служебные. |

## Подключены частично

| Система | Хост | Через ядро | Только тесты | Никто |
|---|---|---|---|---|
| `AudioHardware` | 4 | 54 | 23 | 58 |
| `ScriptVm` | 21 | 2 | 16 | 64 |
| `WorldStreaming` | 66 | 1 | 20 | 57 |
| `ScriptWorldEntities` | 122 | 0 | 19 | 55 |
| `ScriptWorldGame` | 96 | 1 | 5 | 48 |
| `AudioVehicle` | 16 | 4 | 23 | 26 |
| `AudioRadio` | 28 | 10 | 22 | 26 |
| `ScriptWorldOddJobs` | 20 | 1 | 21 | 23 |
| `FrontendMenu` | 45 | 11 | 18 | 25 |
| `ScriptWorldStory` | 0 | 1 | 43 | 0 |
| `Shopping` | 5 | 3 | 19 | 17 |
| `Radar` | 35 | 16 | 8 | 27 |
| `CarDamage` | 31 | 0 | 23 | 11 |
| `Garages` | 76 | 2 | 23 | 10 |
| `Fx` | 36 | 0 | 16 | 16 |
| `AudioSpeech` | 21 | 1 | 16 | 14 |
| `GameMenu` | 51 | 0 | 7 | 23 |
| `Train` | 14 | 0 | 20 | 10 |
| `ScriptWorldShopScripts` | 18 | 0 | 1 | 28 |
| `Wanted` | 17 | 1 | 18 | 10 |
| `EntryExits` | 24 | 1 | 17 | 10 |
| `MenuSystem` | 13 | 0 | 14 | 13 |
| `Pickups` | 42 | 0 | 16 | 10 |
| `PathFind` | 19 | 11 | 14 | 10 |
| `SurfaceInfos` | 13 | 22 | 22 | 2 |
| `WaterRender` | 17 | 0 | 4 | 20 |
| `SaveGame` | 51 | 0 | 11 | 12 |
| `CameraCollision` | 3 | 0 | 15 | 7 |
| `Stats` | 32 | 0 | 16 | 6 |
| `WorldRenderer` | 35 | 12 | 1 | 21 |
| `AudioCollision` | 12 | 1 | 15 | 6 |
| `Cheat` | 58 | 1 | 12 | 9 |
| `CullZones` | 18 | 0 | 18 | 3 |
| `GangWars` | 42 | 1 | 10 | 11 |
| `HandlingData` | 19 | 0 | 11 | 10 |
| `IkChain` | 18 | 4 | 17 | 4 |
| `PlantMgr` | 27 | 0 | 9 | 12 |
| `AnimBlendClump` | 18 | 6 | 7 | 13 |
| `VehicleRecording` | 21 | 4 | 10 | 10 |
| `Fire` | 36 | 1 | 15 | 4 |
| `AudioScript` | 0 | 2 | 14 | 4 |
| `AudioSoundManager` | 15 | 23 | 10 | 8 |
| `PedAttractors` | 8 | 12 | 12 | 6 |
| `PedFall` | 23 | 0 | 2 | 16 |
| `UseGun` | 40 | 4 | 11 | 7 |
| `CollisionWorld` | 34 | 3 | 4 | 12 |
| `GraphicsSettings` | 38 | 15 | 13 | 3 |
| `PedGroups` | 14 | 0 | 14 | 2 |
| `WaterLevel` | 12 | 2 | 8 | 8 |
| `AudioUserTracks` | 0 | 7 | 13 | 2 |
| `AudioWeather` | 8 | 6 | 13 | 2 |
| `Cutscene` | 50 | 0 | 3 | 12 |
| `Explosion` | 46 | 0 | 14 | 1 |
| `Fight` | 29 | 2 | 6 | 9 |
| `FollowCamera` | 20 | 9 | 6 | 9 |
| `Population` | 22 | 0 | 10 | 5 |
| `ScriptBrains` | 13 | 4 | 9 | 6 |
| `ScriptDrawing` | 9 | 0 | 8 | 7 |
| `AudioEntities` | 29 | 10 | 3 | 11 |
| `PedPhysics` | 43 | 10 | 5 | 9 |
| `TheZones` | 22 | 12 | 10 | 4 |
| `ControllerConfig` | 20 | 4 | 4 | 9 |
| `Hud` | 23 | 1 | 3 | 10 |
| `Occlusion` | 14 | 1 | 7 | 6 |
| `Projectile` | 7 | 0 | 12 | 1 |
| `PedList` | 7 | 0 | 10 | 2 |
| `TimeCycle` | 27 | 2 | 8 | 4 |
| `AudioData` | 8 | 9 | 3 | 8 |
| `Font` | 11 | 25 | 2 | 9 |
| `OnscreenTimer` | 3 | 1 | 9 | 2 |
| `ScriptWorldAirborne` | 7 | 0 | 2 | 9 |
| `ScriptWorldPresentation` | 55 | 1 | 0 | 11 |
| `TagManager` | 12 | 1 | 11 | 0 |
| `AnimManager` | 20 | 1 | 5 | 5 |
| `CommonHelpers` | 0 | 2 | 10 | 0 |
| `Duck` | 13 | 0 | 7 | 3 |
| `GameTimer` | 11 | 0 | 8 | 2 |
| `PedAvoidOtherPed` | 17 | 1 | 5 | 5 |
| `PedGeometry` | 1 | 12 | 8 | 2 |
| `PlanePhysics` | 2 | 2 | 9 | 1 |
| `StatsDisplay` | 0 | 2 | 7 | 3 |
| `CopPed` | 9 | 0 | 8 | 1 |
| `GangDriveBy` | 37 | 0 | 4 | 5 |
| `PedJump` | 10 | 6 | 9 | 0 |
| `PedStats` | 10 | 6 | 8 | 1 |
| `PedWaitingTasks` | 0 | 19 | 9 | 0 |
| `Reflections` | 12 | 0 | 9 | 0 |
| `TrafficLights` | 11 | 0 | 4 | 5 |
| `Weather` | 16 | 2 | 3 | 6 |
| `CarAIMission` | 5 | 12 | 1 | 7 |
| `CarGenerators` | 0 | 3 | 5 | 3 |
| `Clothes` | 5 | 7 | 4 | 4 |
| `ClothesBuilder` | 18 | 9 | 6 | 2 |
| `ObbeCamera` | 18 | 0 | 1 | 7 |
| `PopCycle` | 6 | 9 | 6 | 2 |
| `VehicleFx` | 16 | 1 | 6 | 2 |
| `AnimManagerMoveAnims` | 5 | 0 | 3 | 4 |
| `BoatComponents` | 13 | 0 | 7 | 0 |
| `CarAI` | 14 | 11 | 3 | 4 |
| `CarEnvMap` | 8 | 1 | 5 | 2 |
| `Collision` | 11 | 6 | 5 | 2 |
| `DummyObjects` | 11 | 0 | 1 | 6 |
| `GameLogic` | 17 | 1 | 1 | 6 |
| `JetPack` | 13 | 0 | 3 | 4 |
| `PedCombat` | 2 | 3 | 5 | 2 |
| `PlayerControl` | 52 | 17 | 5 | 2 |
| `ShotInfo` | 21 | 0 | 6 | 1 |
| `VehiclePhysics` | 33 | 5 | 4 | 3 |
| `AudioCutscene` | 0 | 18 | 4 | 2 |
| `Gangs` | 0 | 1 | 0 | 6 |
| `PedAttractorUse` | 8 | 3 | 2 | 4 |
| `PedReactions` | 9 | 13 | 3 | 3 |
| `PlayerGroup` | 31 | 0 | 5 | 1 |
| `PoliceCars` | 3 | 7 | 6 | 0 |
| `PopulationGroups` | 8 | 12 | 4 | 2 |
| `VehicleComponents` | 7 | 0 | 4 | 2 |
| `VehicleRecordingScript` | 10 | 0 | 3 | 3 |
| `VehicleUpgrades` | 19 | 0 | 5 | 1 |
| `WeaponInfo` | 14 | 5 | 1 | 5 |
| `AudioEngine` | 45 | 9 | 0 | 5 |
| `AudioJackExplosion` | 3 | 8 | 5 | 0 |
| `BreakObject` | 8 | 0 | 2 | 3 |
| `CarCtrl` | 20 | 1 | 4 | 1 |
| `CarLineUp` | 10 | 0 | 1 | 4 |
| `CarWeave` | 8 | 0 | 5 | 0 |
| `CoreUtilities` | 0 | 1 | 5 | 0 |
| `Curves` | 0 | 3 | 1 | 4 |
| `LoadingScreen` | 12 | 0 | 4 | 1 |
| `Markers3d` | 16 | 0 | 2 | 3 |
| `PedClimb` | 3 | 3 | 5 | 0 |
| `ScriptedTaskRecords` | 21 | 0 | 5 | 0 |
| `VehicleCheckTransmission` | 4 | 1 | 4 | 1 |
| `AnimClip` | 5 | 2 | 4 | 0 |
| `AudioAreaWeapon` | 3 | 10 | 0 | 4 |
| `BikeRiderAnims` | 11 | 1 | 2 | 2 |
| `CarJack` | 33 | 1 | 4 | 0 |
| `EntitySeekPositions` | 0 | 2 | 4 | 0 |
| `GameClock` | 14 | 0 | 3 | 1 |
| `IkChainManager` | 11 | 0 | 3 | 1 |
| `IkLookAt` | 18 | 1 | 3 | 1 |
| `MobilePhone` | 10 | 0 | 1 | 3 |
| `PedDecision` | 3 | 2 | 3 | 1 |
| `PedWander` | 4 | 1 | 1 | 3 |
| `RoadBlocks` | 11 | 0 | 2 | 2 |
| `SaveSystems` | 0 | 8 | 0 | 4 |
| `ScriptWorldVehicleMods` | 14 | 0 | 3 | 1 |
| `Sky` | 23 | 0 | 1 | 3 |
| `StencilShadows` | 22 | 0 | 0 | 4 |
| `TextureMips` | 2 | 0 | 3 | 1 |
| `ThrowProjectile` | 19 | 0 | 0 | 4 |
| `TrafficOccupants` | 12 | 0 | 2 | 2 |
| `VehicleLights` | 14 | 0 | 1 | 3 |
| `VehiclePad` | 9 | 1 | 2 | 2 |
| `AudioVehicleSkid` | 0 | 7 | 0 | 3 |
| `CarRails` | 3 | 3 | 0 | 3 |
| `ExeImage` | 0 | 16 | 0 | 3 |
| `GxtText` | 7 | 0 | 1 | 2 |
| `MapData` | 10 | 7 | 1 | 2 |
| `PedDamage` | 6 | 0 | 2 | 1 |
| `PedStandUp` | 0 | 5 | 3 | 0 |
| `StuckCarCheck` | 22 | 1 | 3 | 0 |
| `Weapon` | 18 | 6 | 1 | 2 |
| `Blood` | 18 | 0 | 2 | 0 |
| `CameraTransition` | 17 | 0 | 0 | 2 |
| `CarDriveTasks` | 9 | 0 | 1 | 1 |
| `CarHorn` | 5 | 0 | 2 | 0 |
| `CarPlates` | 3 | 0 | 1 | 1 |
| `Coronas` | 18 | 2 | 0 | 2 |
| `EntityLights` | 7 | 0 | 0 | 2 |
| `HeliPresentation` | 19 | 0 | 2 | 0 |
| `KnockOffBike` | 19 | 0 | 1 | 1 |
| `LeaveCar` | 17 | 0 | 2 | 0 |
| `ObjectDamage` | 4 | 1 | 1 | 1 |
| `PedShadows` | 18 | 1 | 1 | 1 |
| `PedSitDown` | 0 | 6 | 2 | 0 |
| `PedWalkRoundCar` | 9 | 0 | 2 | 0 |
| `Placement` | 1 | 1 | 2 | 0 |
| `PlaneLifecycle` | 13 | 0 | 2 | 0 |
| `PlayerGoToPoint` | 5 | 0 | 0 | 2 |
| `PointLights` | 10 | 1 | 1 | 1 |
| `ScriptCarCommands` | 5 | 0 | 1 | 1 |
| `ScriptObjects` | 8 | 0 | 2 | 0 |
| `ShadowCast` | 8 | 0 | 0 | 2 |
| `ShelterAttractor` | 0 | 7 | 2 | 0 |
| `WaitPedOutCar` | 8 | 0 | 2 | 0 |
| `WeaponFire` | 12 | 0 | 2 | 0 |
| `WorldHlod` | 23 | 0 | 0 | 2 |
| `AccidentManager` | 7 | 0 | 1 | 0 |
| `AnimBlendHierarchy` | 4 | 9 | 1 | 0 |
| `AreaName` | 7 | 0 | 1 | 0 |
| `AudioBicycle` | 0 | 16 | 0 | 1 |
| `AudioDecoder` | 0 | 10 | 1 | 0 |
| `AudioVehiclePedHit` | 4 | 3 | 1 | 0 |
| `BoneNodeManager` | 9 | 1 | 1 | 0 |
| `BulletInfo` | 21 | 0 | 0 | 1 |
| `CameraNearClip` | 5 | 3 | 1 | 0 |
| `CameraZoom` | 9 | 0 | 1 | 0 |
| `CarDirt` | 3 | 0 | 1 | 0 |
| `CarEnterExit` | 7 | 0 | 1 | 0 |
| `ColModel` | 8 | 4 | 0 | 1 |
| `CollisionTests` | 0 | 2 | 1 | 0 |
| `CutsceneUi` | 4 | 0 | 0 | 1 |
| `DamageAnim` | 6 | 0 | 0 | 1 |
| `DriveBy` | 14 | 0 | 0 | 1 |
| `FirstPersonCamera` | 14 | 0 | 1 | 0 |
| `Gamma` | 1 | 0 | 1 | 0 |
| `GarageCamera` | 6 | 0 | 1 | 0 |
| `GunAimedEvent` | 11 | 0 | 0 | 1 |
| `HelpBox` | 11 | 0 | 1 | 0 |
| `LocalLightShadows` | 13 | 0 | 1 | 0 |
| `LodSwapMeter` | 8 | 0 | 1 | 0 |
| `MissionText` | 4 | 0 | 0 | 1 |
| `PedCheats` | 5 | 0 | 1 | 0 |
| `PedWalkRoundObject` | 22 | 0 | 1 | 0 |
| `PoliceHelis` | 11 | 0 | 1 | 0 |
| `RemoveBodyPart` | 4 | 0 | 1 | 0 |
| `ScriptNamedAnim` | 9 | 0 | 1 | 0 |
| `ScriptPedTasks` | 21 | 0 | 0 | 1 |
| `TextureDeband` | 2 | 0 | 0 | 1 |
| `UiDraw` | 15 | 12 | 0 | 1 |
| `VehicleAnimGroupData` | 9 | 0 | 1 | 0 |
| `VehicleModel` | 8 | 0 | 1 | 0 |
| `VehicleOccupantShot` | 10 | 0 | 1 | 0 |
| `WeaponFx` | 5 | 0 | 1 | 0 |
| `WeatherFx` | 25 | 1 | 0 | 1 |
