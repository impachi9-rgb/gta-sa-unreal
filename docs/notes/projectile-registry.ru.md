# Таблица и жизненный цикл снарядов (#167)

## Источники и перенос

Первым прочитан `Almamu/gtasa-pc-matching`, ревизия
`56dc8a66628fdc55817d1a0b57ecf75c76db7af8`,
`src/Game/Weapons/ProjectileInfo.cpp/.h`, затем инструкции своего EXE 1.0 US.
Дополнительно прочитан `gta-reversed/gta-reversed`, ревизия
`7beed6d04dc4a113dcce06e096c1d432882896de`, `source/game_sa/ProjectileInfo.cpp`:
большинство этих функций там ещё перенаправляются в игру.

`sa::projectile::Registry` содержит 32 слота. RegistrySlot повторно использует
ThrownState (type/fuseTime/lastPosition), дополняя его object/owner/target/FX
handles и active. Значение -1 означает отсутствие объекта. Нет native-указателей
в uint32, pointer arithmetic или отдельной второй копии таблицы.

| EXE | Ядро |
| --- | --- |
| `0x737B40 Initialise` | Очищает object/owner/FX, fuse и active, ставит grenade type; target/lastPosition сохраняются |
| `0x737B80 RemoveFXSystem` | Kill либо Destroy по instantly; FX handle очищается после callback |
| `0x737BC0 Shutdown` | Только Destroy всех присутствующих FX, в том числе неактивных слотов |
| `0x737BF0 GetProjectileInfo` | Ссылка на соответствующий слот |
| `0x738860 RemoveDetonatorProjectiles` | Только active satchel: explosion, deactivate, Kill FX, mark remove-from-world |
| `0x739860 IsProjectileInRange` | Только active types 16..20, включённые границы по трём осям, optional removal |
| `0x7399B0 RemoveAllProjectiles` | Active slots: deactivate, Destroy FX, blip/world/delete |
| `0x739A40 RemoveIfThisIsAProjectile` | Первое active совпадение object, Kill FX, удаление и очистка именно этого handle |

## Порядок и особенности

Init не Kill/Destroy старые FX и не очищает target, старые координаты или
прочие trajectory fields. Shutdown не удаляет объекты и не меняет active.
RemoveAll и удаление по range оставляют старый object handle в неактивном
слоте. RemoveIf, напротив, очищает handle после удаления и возвращается после
первого active совпадения. Это не заменено общим reset/clear слота.

Range не включает satchel 39 или другие типы вне 16..20. Координаты сравниваются
без нормализации box, с >= / <=; NaN не проходит. Позиция читается через
обязательный read-only host query, а не из потенциально устаревшего flight.position.
GetInfo требует индекс 0..31; core at() сообщает ошибку на неверном индексе,
а чтение native за массивом не объявляется поддерживаемым поведением.

Detonator explosion передаёт victim none, исходного owner, grenade explosion
type 0, актуальную позицию, delay 0, sound true, cameraShake -1 и invisible false.
Этот вызов идёт до active=false; Kill FX — после deactivation; mark-for-removal
— после очистки FX handle. Объект не удаляется немедленно этим методом.

## Граница хоста

RegistryServices обязательны по мере вызова: позиция, FX Kill/Destroy, очистка
object blip, CWorld remove, полное удаление объекта, mark-for-removal и explosion.
Callbacks не должны изменять слоты registry; это позволяет сохранить порядок
наблюдаемого состояния. Хост владеет объектами/FX и реализует их реальные эффекты,
включая flag 0x800 и преобразование handle в object-pool/radar reference.
Пустых fallback нет. Активный слот требует живой object handle; неактивный
может хранить отсутствующий или уже устаревший handle, как в EXE.

UpdateThrown/ThrownLaunch не заменены. Интеграция таблицы с запуском, физикой,
Unreal и реальными сервисами — следующий отдельный шаг, не результат oracle.

## Oracle

`tools/prepare_projectile_registry_oracle.py` исполняет все восемь функций,
включая вложенные вызовы и оригинальные GetProjectileInfo/CPool::GetRef.
RemoveAll проходит исходный trampoline `0x40391D`; GetRef — `0x1561010`.
Инструкции тела не заменяются. EXE SHA-256 проверяется общим runner;
x87 CW = 0x7F. Fixture и identity manifest остаются в ignored build.

Подменены только FX Destroy (`0x4A9810`), Kill (`0x4AA3F0`), radar clear
(`0x587C60`), world remove (`0x563280`), scalar deleting destructor объекта и
AddExplosion (`0x736A50`). Pool GetRef выполняется реально: oracle проверяет
blip type 3, индекс и generation byte перед нормализацией в portable handle.
Native mark-for-removal — настоящий OR поля, наблюдаемый memory-write hook;
остальные object flags сохраняются. Настоящие позиции берутся как из matrix,
так и из simple transform с различающейся неиспользуемой позицией.

Каждый случай сравнивает все 32 слота, object flags, bool-результат и ordered
effects. Событие содержит все параметры и три маски таблицы на момент вызова:
active, наличие FX и object. Так смена active/FX/handle не скрывается финальным
snapshot. Есть FX на неактивных слотах, Kill/Destroy, последний слот 31,
типы 15..21/39, точные границы box, ±0/subnormal/infinity/NaN, отсутствующий
query object, совпадение в неактивном слоте перед активным и duplicate handles
при RemoveIf (остановка на первом active, без double delete).

```powershell
tools/configure_oracles.ps1
cmake --build build/headless --config Release --target projectile_registry_comparison
ctest --test-dir build/headless -C Release -R projectile_registry --output-on-failure
```

## Результат проверки

2 780 случаев, все 32 слота (88 960 slot/reference comparisons), object flags,
bool results и ordered host effects — 0 расхождений. Пойманы 20 из 20
намеренных ошибок: owner/target/oldPosition при Init, Kill/Destroy, очистка FX
до callback, пропуск inactive FX, ссылка на неверный слот, satchel type,
порядок explosion/deactivation/mark, range type/boundary/Z/remove, RemoveAll
mode/inactive, порядок radar/world, очистка stale handle, RemoveIf handle/result.
После мутаций исходник восстановлен; итоговый baseline прошёл сравнение.
Полная headless-сборка Release, включая DLL interface check публичных
заголовков, прошла за 60,69 с. Весь CTest — 333 passed, 0 failed,
8 skipped из 341, 23,40 с. Из-за отсутствия converted content пропущены
timecycle, plane, stencil_shadows, stats, fx, occlusion, vehicle_fx, weapon_fx.
База обновлена на 103 коммита до 768df44; AGENTS/ONBOARDING не изменились.

## Не проверено

Unreal и игра, реальные FX/explosion/radar/world/destructor implementations,
reference graph, корректность времени жизни и object/FX allocation, одновременное
изменение registry из callbacks, некорректные индексы/handles и активный null
object. Новый core управляет порядком вызовов, но не заявляет реализацию
подменённых сервисов. Производительность игры не измерялась. Решение — ADR 0204.
