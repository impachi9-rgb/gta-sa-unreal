# Оставшиеся операции IKChain (issue #203)

Перенесены 11 функций GTA SA 1.0 US: `0x617870 Exit`, `0x617C10 SetBlend`,
`0x617C20 SetOffsetBoneTag`, `0x617C30 SetOffsetPos`, `0x617C50 GetPriority`,
`0x617C60 GetBoneNodeFromTag`, `0x617F30 IsAtTarget`, `0x618590 GetLimits`,
`0x6185E0 SetLimits`, `0x618630 GetBoneSpeed`, `0x618680 SetBoneSpeed`.
EXE: SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

Первым прочитан [gtasa-pc-matching](https://github.com/Almamu/gtasa-pc-matching),
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Ragdoll/IKChain.cpp/.h`
(GPL-3.0). Затем прочитан [gta-reversed](https://github.com/gta-reversed/gta-reversed),
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Ragdoll/IKChain.cpp`; проверены инструкции всех функций EXE.

## Семантика

SetBlend, SetOffsetBoneTag и SetOffsetPos сохраняют значения без нормализации.
GetPriority sign-extends byte `+0x56`, не превращает его в unsigned. Поле
priority заполняется вызывающим кодом из запроса цепи; существующий Init
пока не получает этот параметр. GetBoneNodeFromTag сравнивает полные int32
теги и возвращает первое совпадение или null. Limit/speed wrappers требуют
существующего тега: EXE при его отсутствии обращается к null. Неверный axis
сохраняет выходные параметры и поля. Сохранено aliasing двух выходов GetLimits.
Используются существующие методы IkBoneNode, без копирования их реализации.

IsAtTarget требует effector bone. Его позиция — world.pos первой кости;
effectorPosition к ней не добавляется. Разность координат сохраняется во
float32. Квадраты и суммы вычисляются с PC=24 и широким показателем степени;
перед sqrt таблицей сумма сохраняется во float32. Используется существующий
RwSqrt, а не std::sqrt: RenderWare приближённо вычисляет длину по таблице.
Distance записывается, если указатель передан, даже при false. Итог:
distance <= range и blend строго больше float `0x3F7AE148` (0,98).

## Exit и существующее владение

Текущий перенос IkChain уже хранит кости значениями в std::vector, а не
native-массивом указателей на глобальный пул. Exit вызывает обязательный
callback возврата ресурса для каждой кости в порядке цепи, пока все значения
и размер vector доступны, затем освобождает собственное хранилище vector.
Callback не бросает исключений и не меняет размер/порядок bones. Хост
сопоставляет индекс с заимствованным ресурсом и может сохранять его payload.
В тесте callback вызывает существующий ReturnBoneNode по этому сопоставлению.
Это существующие схемы сервисов/индексов ADR 0202 и ADR 0207, нового ADR нет.

После Exit разрешена только повторная инициализация. Оригинальный stale
nodeCount после обнуления массива не представлен отдельным полем portable
класса и не сравнивается: использование native-цепи с null-массивом и старым
счётчиком вне этого жизненного цикла недопустимо. Native pointer-array
deallocator и внутренности std::vector allocator не сопоставляются.

## Oracle

Набор создан через tools/new_oracle.py, использует ExeOracle и OracleFixture:
tools/prepare_ik_chain_operations_oracle.py и tests/ik_chain_operations_comparison.cpp.
4136 случаев: 2048 последовательностей setters/queries, 2048 IsAtTarget,
40 Exit. Проверяются blend, offset tag/position и priority цепи, теги/лимиты/скорости всех костей,
первые совпадения при повторных тегах, пропущенные теги поиска, signed priority,
неверные axis, совпадающие выходные указатели, raw float bits setters,
порог blend, соседние range, null distance, большие и малые координаты.
Чтения limit/speed проверены на конечных значениях; signaling-NaN чтения
не входят в доказательство. Exit покрывает пустой и полный bone pool,
синтетические цепи до 128 узлов и разные порядки заимствованных индексов.
Сравниваются все 128 пар pool links, заголовок пула и порядок возвратов.

В EXE исполняются BoneNode Get/SetLimits `0x616BF0`/`0x616C50`, Get/SetSpeed
`0x616CB0`/`0x616CC0`, RwV3dLength `0x7EDAC0`, BoneNodeManager Init/Take/Return
`0x6173F0`/`0x617460`/`0x617470`. Таблицы sqrt генерирует оригинальный vector
module open `0x7EDE90` при PC=24. Подменены только его allocator и delete[]
`0x8213AE`; хуки ReturnBoneNode наблюдают, а не заменяют инструкции.
Данные таблиц и fixtures не записываются в Git.

Сравнение: 4136 случаев, 0 расхождений. Все пять компилируемых намеренных
ошибок обнаружены:

- Unsigned priority вместо sign extension: 1024 расхождения.
- Последний совпавший тег вместо первого: 4260.
- Обычный std::sqrt вместо RenderWare: 1212.
- blend >= 0,98 вместо строгого >: 76.
- Обратный порядок возврата костей: 3790.

После восстановления повторное сравнение прошло без расхождений.

Полная headless-сборка Release прошла за 97,4 с, включая DLL-интерфейс.
Весь ctest: 374 теста, 366 passed, 0 failed, 8 skipped, 58,89 с.
Пропущены timecycle, plane, stencil_shadows, stats, fx, occlusion,
vehicle_fx, weapon_fx: нет требуемых игровых данных quick path.
Окружение: Python 3.13.14, Unicorn 2.1.4, Capstone 5.0.7, MSVC 19.44,
CMake 4.5.1; feature-order тест также прошёл на CMake 3.31.6.

## Потребитель и границы

IkChain уже используется в SaBootstrapIkLookAt.cpp и SaBootstrapWeapons.cpp.
Подключено (2026-12-04): `IKChain_c::ClampLimits` хоста (0x618520) берёт узел через
`GetBoneNodeFromTag` (0x617C60) — отсутствующая кость в EXE разыменовывает null, порт пишет
предупреждение один раз; `RemoveIKChain` хоста вызывает `IkChain::Exit` (0x617870), заимствованные
узлы возвращает пул менеджера (`RemoveIkChain`, ik_chain_manager.ru.md).
Не подключены, потому что в EXE на них нет вызовов (проверено xrefs по анализу Ghidra):
`SetOffsetBoneTag` 0x617C20, `SetOffsetPos` 0x617C30, `GetPriority` 0x617C50, `IsAtTarget`
0x617F30, `GetLimits`/`SetLimits` 0x618590/0x6185E0, `GetBoneSpeed`/`SetBoneSpeed`
0x618630/0x618680. `SetBlend` 0x617C10 вызывает только `CTaskSimpleIKChain::ProcessPed`
(0x633C80): ядро `IkLookAtTask`/`IkPointArmTask` пишет blend так же, по полю.
`IKChain_c::UpdateOffset` (0x617E20) в EXE пишет поля напрямую, без сеттеров; хост так и делает.
Unreal, игра, визуальные сценарии и производительность не проверялись.
Включено ранее проверенное исправление CMP0057 общего feature-order теста
из PR #649/#650 для CMake 3.x script mode.
