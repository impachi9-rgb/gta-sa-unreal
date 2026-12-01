# Деньги в HUD: набегание `m_nDisplayMoney` (баг 89)

Жалоба: после HESOYAM деньги в HUD меняются сразу, в оригинале счётчик плавно набегает.

## Как в exe

`CPlayerInfo::Process` (0x56F8D0, вызывается из `CWorld::Process` раз в кадр), после
`WorkOutEnergyFromHunger`, инструкции 0x5700F5..0x57015B: если `m_nDisplayMoney != m_nMoney`,
разность `m_nMoney − m_nDisplayMoney` (32 бита, `sub` с переполнением) по модулю (`neg`) выбирает шаг
12345 (> 100000), 1234 (> 10000), 123 (> 1000), 42 (> 50) или 1, со знаком разности. В конце
функции (0x57177B..0x5717AB) `m_nMoney`, затем `m_nDisplayMoney` ограничиваются 999999999. В
gta-reversed (PlayerInfo.cpp) этого блока нет — exe решает.

`CHud::DrawPlayerInfo` (0x58EAF0) рисует `m_nDisplayMoney`; его затухание (`m_LastDisplayScore`) уже
было в `Hud.cpp` и теперь видит набегание.

## Порт

- Ядро: `sa::ui::StepDisplayMoney` и `sa::ui::ClampPlayerMoney` (`Hud.h` / `Hud.cpp`).
- Хост: `ASaBootstrapGameMode::DisplayMoney`, шаг в `SimulationStep` после читов, раз в кадр 30 FPS
  (`Rate.Tick()`, как остальной код «раз в кадр», `docs/notes/sim-rate.ru.md`): 250000 HESOYAM
  набегают за 185 кадров ≈ 6.2 с, как в exe на 30 FPS. На первом шаге показанная сумма равна деньгам.
  Лог: `HUD money: rolling from A to B.` и `HUD money: shows B.`.

## Не сделано

- `m_nMoney` хоста (скрипты, читы) не ограничивается 999999999 — ограничение применено только к
  показанной сумме.
- После загрузки сохранения показанная сумма набегает от прежней (как и в exe после `Load`,
  если сохранённый `m_nDisplayMoney` отличается) — в игре не проверялось.

## Проверка

- Оракул: `tools/prepare_money_oracle.py` гоняет оба диапазона инструкций exe в Unicorn (8400
  случаев: границы порогов, переполнение, INT_MIN, случайные пары) и набегание 250000;
  `tests/money_comparison.cpp`, CMake `SA_MONEY_EXE`. Совпадает бит в бит.
- Мутации: 5, поймано 3 (42→41; `> 1000`→`>= 1000`; предел 999999999→999999998). Две не пойманы,
  обе эквивалентны: `diff < 0`→`diff <= 0` (ноль отсекается раньше) и `-diff` вместо беззнакового
  отрицания (на x64 даёт то же).
- Сценарий `cheat-hesoyam-money` за кадром (exe ветки, 60 Гц): `rolling from 0 to 250000` в 33.733,
  `shows 250000` в 39.859 — 6.1 с. На экране в игре не смотрелось.
