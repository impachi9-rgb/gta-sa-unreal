# Цель мыши и треугольник над ней (баг 106)

Источник истины — gta_sa.exe 1.0 US; gta-reversed — карта имён (`Compute3rdPersonMouseTarget` и
`DrawTriangleForMouseRecruitPed` там не перенесены). Ядро: `Source/SaGameCore/Public/MouseTarget.h`,
`Private/MouseTarget.cpp`; хост — `Source/SaUnreal/Private/SaBootstrapMouseTarget.cpp`.

## Что перенесено

| Функция exe | Адрес | Где в порту |
| --- | --- | --- |
| `CPlayerPed::Compute3rdPersonMouseTarget` | 0x60B650 | `sa::Compute3rdPersonMouseTarget` |
| вызов из `ProcessPlayerWeapon` (аргумент: огонь ≠ ближний бой) | 0x686D11 | `PlayerGunOutputs::computeMouseTarget` |
| `CPlayerPed::Clear3rdPersonMouseTarget` | 0x609ED0 (из 0x6870ED) | `PlayerGunOutputs::clear3rdPersonMouseTarget` |
| `CPlayerPed::DrawTriangleForMouseRecruitPed` (из `Game::RenderEffects` 0x53E20E) | 0x60BA80 | `sa::MouseTargetTriangleFor` + `DrawPedMouseTarget` |

### Цель

- Только при `CCamera::m_bUseMouse3rdPerson` (0xB6EC2E). Огнестрел: линия
  `Find3rdPersonCamTargetVector(m_fTargetRange, позиция игрока)` — через перекрестие, а не центр
  экрана; ближний бой: линия камеры длиной в дальность, начатая в плоскости педа, если камера
  позади (сумма произведений в порядке y + z, затем x).
- Линия только по педам (`bIncludeBikers`, игнор — игрок). Живой пед ≠ игрок становится целью,
  время удержания `now + 1000`.
- Дальше только для оружия не ближнего боя с CANAIM: пед видит игрока (`IsInSeeingRange`), первая из
  задач primary 0..2 не `CTaskComplexReactToGunAimedAt` (0x259) → игрок говорит 176 (кроме пистолета
  с глушителем), педу без группы — `CEventGunAimedAt`, группе чужого — групповое событие.
- Нет нового педа — старая цель снимается, когда `keepUntil < now` (беззнаково).

### Треугольник

- Цвет по `здоровье / максимум` (не больше 1): красный `(1 − r)*255`, зелёный `r*255`, синий 0,
  `_ftol`; при `r ≤ 0` — чёрный. Первая вершина непрозрачная, две другие — альфа 0 (градиент).
- Размер `clamp((|пед − игрок| − 10) * 0.02, 0, 1) * 0.825 + 0.175`; правый вектор матрицы камеры
  (без матрицы — cos/sin курса, произведение без промежуточного округления).
- Пед типа 7 (банда): остриём вниз к голове (`+1 м`), основание выше на размер; иначе остриём вверх,
  основание на голове. Каждая вершина сдвигается на 1 м к камере.
- RwIm3D: без записи глубины, с тестом глубины, src alpha / inv src alpha, без текстуры, без
  отсечения граней. В порту — процедурный меш с FX-материалом частиц (белый тексель, цвет вершин
  в каналах UV1/UV2, как у следов шин), обе стороны.

## Отличия и что не перенесено

- `IsInSeeingRange` — `sa::IsInSeeingRange` порта; «первая primary-задача» — активная задача
  дерева педа (у педов порта одно дерево). Групп у прохожих порта нет (`HasGroup` = false).
- `CPed::Say(176)` игрока — не перенесено (лог один раз).
- Линия мыши видит только прохожих (кости-сферы `ShotHitsVehiclesAndPeds`), не педов в машинах.
- Хостовая приближённая проверка «колонна 0.35 м» (`PedGunAimedEvent`) заменена ядром.
- Треугольник рисуется по позиции педа последнего шага и камере кадра.

## Проверка

- Оракул `tools/prepare_sniper_hud_oracle.py`: 2000 случаев `Compute3rdPersonMouseTarget` (мышь
  вкл/выкл, ближний бой/огнестрел, живой/мёртвый, игрок на линии, задачи 0..2, группы, истечение)
  и 2000 случаев треугольника (с матрицей и без, тип 7, здоровье ≤ 0 и > максимума) совпадают
  побитно. Мутации (`tests/mutations/mouse_target.json`): 5 из 5.
- Сценарий `mouse-target` (без окна): `-SaPedAimAtPed` наводит перекрестие (смещение берётся из
  линии мыши, `NoteAimShot`), лог `Mouse target: ped … (was -1)`.
- Кадр оригинала (`capture_original.ps1`, флаг `ped=x,y,z,h`): зелёный треугольник остриём вверх
  над головой при 100 %, оранжево-красный при 30 %. Кадр порта (`mouse-target` с `-SaBootstrapCapture`):
  зелёный треугольник над прохожим под прицелом; цвет при ранении и размер вдали кадром не сверялись.

## Баг 264: треугольник при ПКМ кулаком и кастетом

`ProcessPlayerWeapon` (0x6859A0) после ветки ближнего боя проходит и через часть кнопки
прицеливания (0x686897): у кулака и кастета есть флаг CANAIM (weapon.dat, флаги `1`), с мышью
первый кадр ПКМ ставит `m_bFreeAiming`, со следующего вызывается
`Compute3rdPersonMouseTarget(false)` (0x686D11; `[EBX]` — `m_nWeaponFire`, у ближнего боя 0).
Отпускание кнопки — `Clear3rdPersonMouseTarget` и сброс `m_bFreeAiming`. Режима камеры
MODE_AIMWEAPON у ближнего боя нет (`lookAtTarget`). Ядро (`ProcessPlayerGun`) раньше выходило для
ближнего боя сразу, поэтому треугольник был только у огнестрела (в логе пользователя ни одной
строки `Mouse target` при 90 ПКМ кулаком). Не перенесено: `ControlFight(15/16)` задачи боя при
отпускании кнопки в свободном прицеле; ветка без мыши (захват цели). Тест —
`use_gun_behavior` (`MeleeMouseTarget`).
Хост: ветка ближнего боя `UpdatePedWeapon` вызывает `UpdatePedMeleeTarget` (раньше в `UpdatePedGun`
ближний бой не попадал); линия мыши — от следящей камеры (`StepCameraPosition`), так как
`PedGunInputs` заполняет камеру только в режиме 53. Сценарий `melee-mouse-target`: кастет, ПКМ,
`Mouse target: ped -1000 (was -1)` и зелёный треугольник над педом на кадре.
