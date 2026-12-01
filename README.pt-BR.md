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

O código aqui é escrito principalmente por agentes de IA (Claude Code, Codex) guiados pelos
contribuidores. Abra o repositório no seu agente e diga: **"Read ONBOARDING.md and help me
contribute."** O agente pergunta qual caminho você quer, configura a máquina, ajuda a escolher e
reservar uma tarefa, segue o [`AGENTS.md`](AGENTS.md) e abre o pull request. A prova é o oráculo, não
a palavra do agente. As regras estão em [`CONTRIBUTING.md`](CONTRIBUTING.md); conversa e dúvidas no
Discord: https://discord.gg/HjSBQMXbyy

As instruções para o agente, as regras e os modelos ficam em inglês, a língua de trabalho do
projeto: código, comentários, commits, issues e pull requests são em inglês. O agente conversa com
você na sua língua.

São dois caminhos; os tempos medidos estão em [`docs/setup-times.md`](docs/setup-times.md).

- **Caminho rápido, sem Unreal**: lógica do jogo portada do `gta_sa.exe` para o núcleo portátil,
  comprovada por oráculos que rodam as funções do próprio executável no Unicorn. Você precisa da sua
  cópia do GTA SA 1.0 US (só o `gta_sa.exe`), Git, Python 3.11+ com Unicorn e Capstone, CMake e o
  Visual Studio 2022 Build Tools (C++). Sem Unreal, sem conversão, sem preparação. Instala uma vez,
  quase tudo é o download do Build Tools; depois, um port pequeno com oráculo costuma levar 20–60
  minutos de trabalho do agente.
- **Caminho completo, o jogo**: tudo, incluindo o host na Unreal, gráficos, saída de áudio,
  controles e comportamento no jogo. Além do caminho rápido: Unreal Engine 5.8.4, .NET Framework 4.8
  Developer Pack e o passo 0 (`tools\setup_content.ps1 -Game "<pasta do seu GTA SA>"`), que converte
  sua cópia, importa na Unreal e prepara um pacote. O passo 0 leva cerca de 1 hora num Ryzen 7
  7800X3D (2–3 horas ou mais num PC mais lento) e cerca de 31 GB.

Trabalho no núcleo e nos oráculos é o caminho rápido; o host em `Source/SaUnreal`, gráficos,
cenários e tudo o que precisa ser visto no jogo pedem o caminho completo.

1. Escolha uma tarefa aberta com a etiqueta `free` e comente `/claim` nela ([`docs/backlog.md`](docs/backlog.md)).
2. Trabalhe pelo [`AGENTS.md`](AGENTS.md); cada commit informa o modelo.
3. Abra um pull request com o modelo: o que mudou, os endereços do exe, a saída do oráculo e quantas
   quebras propositais ele pegou, o que **não** foi verificado e qual **modelo** escreveu.

## Licença

O código próprio do projeto é licenciado sob a [GNU General Public License v3.0](LICENSE). Código
de terceiros mantém a própria licença e atribuição: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
