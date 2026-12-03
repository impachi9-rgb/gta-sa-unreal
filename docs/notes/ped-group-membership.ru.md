# Состав группы пешеходов (#103)

## Источники

Первым прочитан `Almamu/gtasa-pc-matching`, ревизия
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Peds/PedGroup.cpp`. Затем проверены инструкции своего EXE 1.0 US.
Дополнительно прочитан `gta-reversed/gta-reversed`, ревизия
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/PedGroupMembership.cpp`. При расхождениях сохранён EXE.

Код дополняет существующий `sa::PedGroups`, используя те же восемь слотов.
Второй таблицы состава нет. Новые поля — явный handle владельца membership
и максимальное расстояние (по умолчанию 60 м). Native-адреса существуют только
в приватном oracle; ядро хранит handles педов, `-1` — пустой слот.

## Все функции задачи

| EXE | Ядро |
| --- | --- |
| `0x5F6950 GetObjectForPedToHold` | ObjectForPedToHold: один переданный результат rand, 16 младших бит, доли 33/33/34 и runtime uint16 model IDs |
| `0x5F69A0 GetLeader` | Leader: слот 7 |
| `0x5F69B0 GetMember` | Member: указанный слот |
| `0x5F69E0 IsFollower` | Просмотр только слотов 0..6, null не найден |
| `0x5F6A50 CountMembers` | Число занятых слотов, включая лидера и дубликаты |
| `0x5F6AE0 AddMember` | Запись слота, регистрация ссылки, decision maker 0 для неигрока |
| `0x5F7FE0 From` | CopyMembership: восемь AddMember, затем owner и maxSeparation |
| `0x5FB160 Flush` | FlushMembership: удаление занятых слотов от 0 до 7 |
| `0x5FB240 AppointNewLeader` | Первый занятый follower удаляется из старого слота и добавляется лидером; существующий лидер сохраняется |
| `0x5FBA60 Process` | Удаление умерших, назначение лидера, проверка дистанции и area code |

Умерший игрок остаётся только в слоте лидера; игрок в follower-слоте удаляется.
`neverLeavesGroup` отключает проверку дистанции, но не удаление умершего.
Далёкий follower удаляется только при совпадении area code с лидером.
Расстояние сравнивается строго `>`, не `>=`. Сохранено вычисление x87 PC=24
без float-store: `(dz² + dy²) + dx²`, включая широкий диапазон экспоненты.
Для этого повторно использован `pedphys::Round24`.

В gta-reversed Process не проверяет area code, а IsFollower исключает педа,
равного лидеру. EXE допускает follower-hit при дубликате того же педа в слоте
лидера, и oracle проверяет такие состояния. Выбор предмета тоже сохранён по EXE,
вместо нового равномерного RandomChoiceFromList из gta-reversed.

## Граница хоста

`MembershipServices` обязателен для новых изменяющих операций. Хост сообщает
IsAlive/IsPlayer, neverLeavesGroup, позицию и area; исполняет регистрацию ссылки,
смену decision maker и ped-side cleanup RemoveMember (`0x5F80D0`: ссылки,
радар, восстановление decision maker, drowning). После cleanup ядро очищает
слот. Callbacks не должны изменять membership; пустые callbacks не имеют
нейтральной подмены. Owner и separation копируются после AddMember, поэтому
callbacks видят прежние метаданные назначения.

Отброшен только scan follower-слотов группы игрока внутри AddMember: результат
не используется EXE, внешних эффектов у просмотра нет (предположительно старый
assert). Основная запись слота и порядок наблюдаемых вызовов сохранены.
CopyMembership не очищает старый состав и поддерживает копирование в себя.
Исходник вызывает AddMember и для null-слотов, затем разыменовывает null в
IsPlayer; определённый домен From — полностью заполненный источник. Oracle
не выдаёт чтение нулевой страницы за корректную работу с пустыми слотами.

Старые slot-only SetLeader/AddFollower/RemoveMemberAt не переподключены к новым
services: это отдельная задача интеграции хоста. Выбор предмета возвращает модель,
а не создаёт объект и не управляет глобальным RNG: вызывающий передаёт ровно
один результат rand. Новые методы сами не запускаются из Unreal.

## Oracle и воспроизведение

`tools/prepare_ped_group_membership_oracle.py` исполняет все десять оригинальных
функций на синтетических membership/ped. EXE SHA-256 проверяется общим runner,
x87 CW = 0x7F. Подменены только CRT rand, регистрация ссылки (`0x571B70`),
IsAlive (`0x5E0170`), SetPedDecisionMakerType (`0x600B50`) и ped-side RemoveMember.
IsPlayer (`0x5DF8F0`), AddMember и назначение нового лидера исполняются настоящими
инструкциями, включая их вложенные вызовы.

Сравниваются состав и метаданные обеих групп, Leader/Member/CountMembers/
IsFollower после каждой операции и все host effects в порядке вызовов.
Событие содержит слот, ped, аргумент, наблюдаемое значение слота, owner и
битовое значение separation — ошибки порядка не скрыты финальным snapshot.
Перебраны все 256 occupancy masks и все 65 536 значений младших 16 бит rand;
старшие биты rand специально ненулевые. Runtime model IDs включают 0x8001/0xFFFF.
Позиции читаются EXE как из матрицы, так и из simple transform, с различающимся
неиспользуемым источником. Есть NaN, infinity, subnormal, максимальные float,
соседние float около 60 м, разные area, мёртвые игроки и neverLeavesGroup.
Отдельный пример `(2^-24 + 2^-24) + 1` отличает порядок суммирования.
Фикстуры/manifest остаются в ignored build и не публикуются.

```powershell
tools/configure_oracles.ps1
cmake --build build/headless --config Release --target ped_group_membership_comparison
ctest --test-dir build/headless -C Release -R ped_group_membership --output-on-failure
```

## Результат проверки

65 536 random samples и 2 085 membership cases (67 621 запись): состояния,
95 910 результатов запросов и ordered host effects совпали, 0 расхождений.
Пойманы 16 из 16 намеренных ошибок: граница выбора предмета, знаковый model ID,
исключение дубликата лидера из followers, подсчёт без лидера, decision maker
игрока, порядок записи/регистрации, owner и separation при копировании,
лидер при Flush, последний слот вместо первого при назначении лидера,
сохранение умершего игрока-follower, area guard, neverLeavesGroup, нестрогое
сравнение дистанции, порядок суммы квадратов и float-экспонента вместо x87.
После мутаций baseline восстановлен и прошёл сравнение.
Полная headless-сборка Release, включая проверку публичных заголовков как
DLL-интерфейса, прошла за 30,42 с. Весь CTest: 324 passed, 0 failed,
8 skipped, 332 total, 23,98 с. Из-за отсутствия converted content пропущены
timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx.

## Не проверено

Unreal и игра, реальные reference graph/radar/decision-maker cleanup, поведение
самого IsAlive, глобальная последовательность CRT RNG, создание предмета,
неверные handles/индексы и CopyMembership с пустыми слотами источника.
Наличие callbacks доказывает границу вызовов, а не реализацию этих сервисов.
Решение о границе хоста — ADR 0185.
