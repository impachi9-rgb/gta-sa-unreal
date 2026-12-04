# CullZones: запросы флагов и четырёхугольная область (#78)

## Что изменено и где используется

Девять getters в CullZones уже были реализованы правильно. Теперь их адреса
приведены в header, а существующий EXE oracle проверяет результат каждого после
Update — с разными camera/player flags, включая sign extension флага 0x8000.
Поведение getters не переписано; новый видимый игровой эффект не заявляется.

Существующие потребители: `SaBootstrapCameraTransition.cpp` и `SaBootstrapBikeRider.cpp`
читают CamStairsForPlayer; `SaBootstrapTraffic.cpp` — FewerCars;
`SaBootstrapGameMode.cpp`, `SaBootstrapCoronas.cpp`, `SaBootstrapVehicleFx.cpp` и
`SaBootstrapWeatherFx.cpp` — camera/player NoRain. Это найденные статические вызовы,
не новая проверка их выполнения в Unreal.

Добавлен `sa::IsPointWithinArbitraryArea`: четыре последовательных half-plane tests
по исходному порядку углов. Граница включена; функция не сортирует углы и не
заменяет исходный тест generic polygon containment. Round24 сохраняет 24-битную
мантиссу и широкий exponent x87 на каждом subtract/multiply/subtract. NaN не
считается отрицательным side, как при unordered FCOMP в EXE. Новый helper пока не
имеет production caller в порте; он не подключался к host ради закрытия issue.

## Источник и адреса

Адаптация из `Almamu/gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Renderer/zonecull.cpp`; поведение проверено инструкциями GTA SA 1.0 US
и оригинальными вызовами в Unicorn. Использован существующий Round24.

| Адрес | Функция |
|---|---|
| 0x72DD30 | CamStairsForPlayer |
| 0x72DD40 | Cam1stPersonForPlayer |
| 0x72DD50 | NoPolice |
| 0x72DD60 | PoliceAbandonCars |
| 0x72DD70 | InRoomForAudio (camera flags) |
| 0x72DD80 | FewerCars |
| 0x72DDA0 | DoINeedToLoadCollision |
| 0x72DDB0 | CamNoRain |
| 0x72DDC0 | PlayerNoRain |
| 0x72DDE0 | IsPointWithinArbitraryArea |

## Проверки и пределы

Расширены `prepare_cullzones_exe_oracle.py` и `cullzones_exe_comparison.cpp`;
используется прежний `SA_CULLZONES_EXE`, без нового runner/CMake-модуля.
Добавлены 46 404 прямых ответа getters на 5156 состояниях после Update и
294 area cases: обе ориентации, рёбра/вершины, degenerate/concave/self-crossing
наборы углов, NaN/infinity, случайные координаты, overflow/underflow float
intermediates при корректном wide x87 результате. Оригинальные десять функций
исполняются без подмены; старые player/camera/wanted services oracle не расширены.
FPCW=0x7f устанавливает существующий runner.

Рецепты пяти смысловых мутаций сохранены в `tools/cullzones_area_mutations.json`
и `tools/cullzones_queries_mutations.json`, запускаются существующим
`tools/mutation_check.py` с target `cullzones_exe_comparison` и командой
`Build/headless/Release/cullzones_exe_comparison.exe Build/headless/cullzones_exe_oracle/fixture.txt`.
Проверяют strict boundary, замыкающее ребро, широкий exponent, неверный traffic bit
и camera/player source: 5/5 компилируемых мутаций пойманы. Восстановленная версия:
118803/118803 проверок совпали с EXE (включая прежние случаи oracle).
Полная headless Release сборка с DLL-interface check прошла за 52,42 с после
обновления upstream; весь CTest — 343 passed, 0 failed, 8 skipped из 351, 27,91 с.
Пропущены content-зависимые timecycle, plane, stencil_shadows, stats, fx, occlusion,
vehicle_fx и weapon_fx. Unreal не собирался.

Новых архитектурных отклонений, host services и runtime options нет; отдельный ADR
не добавлен. Unreal, визуальная погода/камера/трафик и производительность не
проверялись. Фикстура/identity manifest остаются ignored; assets/таблицы EXE не коммитятся.
