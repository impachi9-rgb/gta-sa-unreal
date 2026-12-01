# Звук смерти от падения (баг 281)

Жалоба: CJ разбивается насмерть — ни крика, ни удара. Источник истины — gta_sa.exe 1.0 US.

## Что делает exe

Цепочка смертельного падения (порт её уже повторял, кроме звука):

1. В полёте `CTaskSimpleInAir::ProcessPed` — крик CJ `CTX_GLOBAL_PAIN_CJ_HIGH_FALL` (0x166), если
   `m_nMoveSpeed.z·50 ≤ −20` после таймера; был перенесён раньше (`PedJumpSimple.cpp`).
2. Приземление: `CPed::ProcessEntityCollision` (0x5E2D06) — `CEventDamage(WEAPON_FALL)`;
   `CPedDamageResponseCalculator::ComputeWillKillPed` (0x4B3210) при смертельном уроне здоровье в 0
   и **ничего не говорит** (реплики боли 0x158/0x159/0x165 — только у выжившего). Так и в порте.
3. Следующий шаг: ответ на событие — `CTaskComplexDie`; его `CreateFirstSubTask` (0x6302D0) первым
   делом зовёт `SayDeathSample` (0x630100, вызов 0x6302F2):
   - `WEAPON_RAMMEDBYCAR`/`RUNOVERBYCAR` (0x31/0x32): `Say(0x156)`;
   - `WEAPON_EXPLOSION` (0x33): ничего;
   - `WEAPON_DROWNING` (0x35): `Say(0x155)`;
   - `WEAPON_FALL` (0x36): `Say(0x156)` и, если `CLocalisation::Blood()`,
     `CAEPedAudioEntity::AddAudioEvent(0x77 AE_PED_CRUNCH, 0, 1.0, ped)`;
   - остальное: `Say(0x157)`.
   Имена контекстов по gta-reversed: 0x155..0x157 — `CTX_GLOBAL_PAIN_DEATH_DROWN/HIGH/LOW`.
4. `CAEPedAudioEntity::AddAudioEvent` (0x4E2BB0), ветка 0x77 (0x4E2CDA): громкость = байт строки
   0x77 EventVol (FILD) + громкость вызова (FADD, float); если банк столкновений (0x27, слот 2)
   загружен и у сущности не играет звук события 0x77 — звук 0x1D (событие 0x77), затем, если не
   играет звук события 0x79, один из 0x2F..0x31 (`GetRandomNumberInRange<int>`, событие 0x79). Оба:
   скорость вызова, затухание (m_fSoundDistance) 1.5, разброс 0.06, флаги 0, с начала, в позиции
   педа (матрица, иначе placement), без привязки к физической сущности.

Отдельного «звука удара о землю» у смертельного падения нет: задача `CTaskSimpleInAir` прерывается
смертью, `CTaskSimpleLand` (события 58/59 `AE_PED_LAND_ON_FEET/COLLAPSE_AFTER_FALL`) не наступает.
Удар — это и есть хруст 0x77 из `SayDeathSample`.

## Что перенесено

- `ComplexDie::SayDeathSample` (`PedDeath.cpp`) — из `CreateFirstSubTask`, как в exe; выход в
  `PedJumpContext::said` и `pedAudioEvent` (0x77). Вход `PedJumpInputs::blood` (по умолчанию да —
  американская сборка). Тем же путём реплики смерти получают и пешеходы (`AmbientPedSay`),
  и смерть от других причин (0x157, утопление 0x155), раньше не подключённые.
- `AudioPlanPedCrunchEvent` (`AudioVehiclePedHit.cpp`) и `AudioPedEntity::HandlePedCrunch`
  (`AudioEntities.cpp`) — ветка 0x77 у звука педа.
- Хост: `FSaAudio::PlayerTaskAudio` уже передавал `pedAudioEvent` звуку CJ; добавлена строка лога
  `Audio: CJ death crunch, N sounds.` (с `-SaAudioLog`).

## Не перенесено

- Событие 0x77 у пешеходов: у пешеходов хоста нет `CAEPedAudioEntity`, `Context.pedAudioEvent`
  пешехода не воспроизводится (как и их приземления). Реплика смерти пешехода звучит.
- Ветки `CreateFirstSubTask` для машины и `CTaskComplexFallToDeath` — как и раньше, не в порте.

## Проверка

- Оракул: `tools/prepare_vehicle_ped_hit_audio_oracle.py` дополнен строками `crunch` — настоящая
  0x4E2BB0 в Unicorn для событий 0x76/0x77/0x78/0x7A, громкостей, скоростей, банка, играющих 0x77/0x79,
  педа с матрицей и без (1152 случая); `vehicle_ped_hit_audio_comparison` сравнивает побитно.
- `ped_fall_behavior`: при падении с 30 м в шаг начала смерти — `said == 0x156`, `pedAudioEvent == 0x77`.
- Сценарий `wasted-fall-sounds`: падение со 150 м, ожидаются крик 0x166, смерть, реплика 0x156 и
  `death crunch, 2 sounds`.
- Мутации порта (флаги звука, громкость вызова, проверка 0x79, диапазон случайного звука, скорость):
  оракул поймал 5 из 5.
- Пакет ветки (`build\package-branch4`, сборка d08e8b9c), `wasted-fall-sounds` и `wasted-fall`
  прошли. В логе: крик 0x166 (банк 144, звук 66), урон 100 → 0, `death crunch, 2 sounds`, реплика
  0x156 (банк 144, звук 25) в том же шаге, затем `Ped: dead`. В WAV прогона: крик −26 дБFS
  (на 6 с), хруст с репликой −29.5 дБFS (на 9.5 с, через 3.4 с после крика, как в логе), фон −46.
- Не проверено: на слух и против кадра/записи оригинала; громкость реплики смерти относительно exe.
