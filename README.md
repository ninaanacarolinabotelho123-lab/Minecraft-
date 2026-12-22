# House Flipper PS2

Jogo de reforma e revenda de casas para PlayStation 2 (PS2SDK + gsKit + audsrv).
Todo o visual e o som sao gerados por codigo, sem arquivos de imagem ou audio.

## Como jogar
Da sua casa-base voce usa:
- **Computador**: compra casas a venda, reforma e revende mais caro
- **Telefone**: pega servicos aleatorios de clientes (faxina, reparos, pintura, reforma)
- **Bancada**: melhorias de ferramentas
- **Cama**: passa para o proximo dia (novas casas, servicos e cor da moda)

| Botao | Acao |
|---|---|
| D-pad | andar |
| X | interagir / usar a ferramenta (segurar) |
| Quadrado | trocar de ferramenta |
| L1 / R1 | trocar a cor da tinta (12 cores) |
| Triangulo | vender a casa (apertar 2x) |
| Circulo | voltar / sair da casa |
| Start | comecar / pausar |

Pintar um comodo na **cor da moda** do dia da bonus no valor da casa.

## Compilar
Pelo GitHub: de push em `main`; o ELF `meujogo.elf` fica em Actions > Artifacts
(ou em Releases, se voce criar uma tag `v*`).

Local, com o toolchain ps2dev:

    make

Via Docker:

    docker run --rm -v "$PWD":/src -w /src ps2dev/ps2dev:latest make

## Rodar
PCSX2: File > Run ELF. No console: uLaunchELF ou ps2client (`make run`).

## Arquivos
- `main.c`  jogo (casas, tarefas, menus, desenho)
- `audio.c` / `audio.h`  efeitos sonoros gerados em memoria
- `Makefile`  build (embute o `audsrv.irx` no ELF)
- `.github/workflows/build.yml`  build automatico no GitHub
