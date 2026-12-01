# GTA San Andreas na Unreal Engine 5

[English](README.md) · [Русский](README.ru.md) · **Português (Brasil)**

Um port do **GTA San Andreas 1.0 US** para a **Unreal Engine 5.8**. A lógica do jogo é portada do
próprio `gta_sa.exe`, função por função, e conferida com ele automaticamente: um oráculo roda a
função original no emulador Unicorn com as mesmas entradas, e o port precisa bater bit a bit. A
Unreal cuida dos gráficos, dos controles, da saída de áudio e do streaming.

- Qualquer taxa de quadros sem quebrar o jogo: a simulação roda em passos fixos e os quadros são
  interpolados entre eles.
- Correções do SilentPatch ativadas por padrão, widescreen, maior distância de visão, interface HD
  dos seus mods.
- Toda diferença em relação ao original fica registrada como uma decisão (`docs/adr/`), e uma opção
  de inicialização volta ao comportamento original.

## Você precisa da sua própria cópia do jogo

O projeto **não contém nenhum arquivo de Grand Theft Auto: San Andreas**: nada de modelos,
texturas, sons, scripts, código ou tabelas do executável. Ele lê esses arquivos da sua cópia
instalada do GTA San Andreas 1.0 US e nunca a modifica. As tabelas que o port precisa do executável
são lidas do seu `gta_sa.exe` quando o jogo inicia.

Este é um projeto de fãs. Ele não é afiliado, endossado nem ligado à Rockstar Games ou à
Take-Two Interactive. Grand Theft Auto e San Andreas são marcas delas. Não compartilhe arquivos do
jogo, conteúdo convertido ou links para cópias não oficiais em issues, pull requests ou chats.

## Situação

A [página de progresso](https://sonochiwa.github.io/gta-sa-unreal/) conta o estado a partir deste
repositório: funções do executável portadas, sistemas comprovados por oráculos, missões da
história, cenários, bugs e o [backlog](docs/backlog.md) de tarefas abertas. O projeto é para
desenvolvedores: para jogar, cada um converte e prepara o jogo a partir da própria cópia (o caminho
completo abaixo).

## Como contribuir

Você precisa da sua cópia do GTA San Andreas 1.0 US e de um agente de IA (Claude Code ou Codex).
Cole uma linha no agente: ele instala tudo, pega uma tarefa e abre um pull request. Ele só pergunta
a pasta do jogo e pede para entrar no GitHub uma vez.

**Caminho fácil**: só código, sem Unreal. Cerca de 30 minutos de instalação.

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the quick path: install the tools, take a free issue and open a pull request.
```

**Caminho completo**: também compila e roda o jogo (Unreal Engine 5.8). Cerca de 1 hora de
instalação num PC rápido, até 2–3 horas num mais lento, e ~31 GB de disco.

```
Read https://github.com/sonochiwa/gta-sa-unreal/blob/main/ONBOARDING.md and follow it on the full path: install Unreal Engine 5.8 and the tools, build the game from my GTA SA copy, take a free issue and open a pull request.
```

Regras: [`CONTRIBUTING.md`](CONTRIBUTING.md). Conversa: https://discord.gg/HjSBQMXbyy

## Agradecimentos

O [gta-reversed](https://github.com/gta-reversed/gta-reversed) é o mapa de nomes com que lemos o
executável. [plugin-sdk](https://github.com/DK22Pac/plugin-sdk),
[MTA:SA](https://github.com/multitheftauto/mtasa-blue),
[SilentPatch](https://github.com/CookiePLMonster/SilentPatch) e
[librw](https://github.com/aap/librw) nos ensinaram muito sobre o funcionamento do jogo. O que pode
ser reutilizado de cada projeto: [`docs/sources.md`](docs/sources.md).

## Licença

O código próprio do projeto é licenciado sob a [GNU General Public License v3.0](LICENSE). Código
de terceiros mantém a própria licença e atribuição: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
