# Фотоаппарат (баги 262, 263)

## Адреса

| Функция | Адрес | Порт |
|---|---|---|
| `CTaskSimplePlayerOnFoot::ProcessPlayerWeapon`, кнопка огня по типу стрельбы (таблица 0x6872B0) | 0x6862CD | `ProcessPlayerGun` (`UseGun.cpp`) |
| ветка фотоаппарата: только `MODE_CAMERA` (0x2E), время > `m_nTimeForNextShot`, `CWeapon::Fire` из ped·(0,0,0.6) | 0x6866F4 | `PlayerGunOutputs::cameraFire` |
| прицел в камере первого лица: `CTaskSimpleUseGun` с командой Aim | 0x686EBC | как у снайперки |
| `CWeapon::TakePhotograph` | 0x73C1F0 | `TakePedPhotograph` (`SaBootstrapPhoto.cpp`) + `TakePlayerPhotograph` (`SaBootstrapPickups.cpp`) |
| `CPostEffects::Render`, часть снимка | 0x7052B2..0x7053E3 | `sa::PhotoRender` (`Photograph.cpp`) |
| `CSpecialFX::Render2DFXs`, вспышка | 0x721BFC..0x721D1C | `sa::SnapShotRender` |

## Что было не так

Ядро выходило из `ProcessPlayerGun` для `WEAPON_FIRE_CAMERA`. Поэтому не было ни выстрела
(снимка), ни задачи `CTaskSimpleUseGun` при прицеливании: CJ в камере ходил обычной походкой
вместо медленных клипов задачи оружия (группа `rifle` из `weapon.dat`, `PlayerControlZeldaWeapon`).

## Что перенесено

- Кнопка огня фотоаппарата без задачи оружия, прицел через задачу оружия.
- `TakePhotograph`: FX `camflash` в точке выстрела, затем (только в `MODE_CAMERA`)
  `CPickups::PictureTaken`, байты 0xC8A7C0/0xC8A7C1, `STAT_PHOTOGRAPHS_TAKEN`.
- `CPostEffects::Render`: первый кадр взводит ожидание и решает, сохранять ли (пункт меню
  «сохранять фото», `m_bSavePhotos`); второй кадр снимает. Пока флаг стоит, HUD не рисуется
  (`CHud::Draw`).
- Снимок пишется JPEG-ом в `SA-Unreal User Files\Gallery\galleryN.jpg`, N — первый свободный с 1.
- Вспышка: 20 кадров с `ms_fTimeScale = 0`, на кадрах 1..9 белый квадрат на весь экран
  (ONE/ONE) оттенка `255 - 255·n/10`, потом `ResetTimeScale`.

## Отклонения

- Папка пользователя — своя (`docs/notes/user-files.ru.md`), не папка оригинала.
- Вспышка в exe считает отрисованные кадры; в порте — кадры по 1/30 с (ограничитель кадров
  оригинала), чтобы длительность не зависела от FPS.
- Качество JPEG 85 (у `JPegCompressScreenToFile` своё, не сверено).

## Не перенесено

- `bHasBeenPhotographed` педов и флаг сфотографированных объектов в `TakePhotograph`
  (0x73C2A0..0x73C5A0), обнуление скоростей камеры во вспышке. Пишется в лог один раз.
- Байт «идёт сохранение» и «меню откроется на следующем кадре» читаются как false.

## Проверено

`photo_phone_behavior` (headless): ветка огня, время следующего выстрела, режим камеры,
задача прицела, кадры снимка и вспышки, имя файла. Сценарий `camera-photo`.
