# LEGO Jurassic World: Rebirth (Conceito de Fã)

Projeto conceitual e protótipo jogável em C inspirado na estrutura de fases, troca de personagens e humor visual dos jogos clássicos de LEGO, ambientado em uma expedição inspirada em *Jurassic World: Rebirth*.

> **Aviso:** Este é um projeto de fã não oficial, criado apenas para fins criativos, de design de jogos e estudo. Não possui vínculo com The LEGO Group, Universal Pictures ou Amblin Entertainment.

## O que já está no projeto

- `main.c`: Protótipo jogável com 24 fases, coleta de peças e DNA, inimigo e troca entre personagens humanos e dinossauros jogáveis.
- `Makefile`: Automação para compilar (`make`), executar (`make run`), limpar (`make clean`) ou preparar compilação para `.elf` (`make ps2`).

## Controles no protótipo (`main.c`)

- **Mover:** `W`, `A`, `S`, `D`
- **Trocar personagem:** `1` (Zora), `2` (Dr. Henry), `3` (Duncan), `4` (Dino Pequeno), `5` (Dino Grande)
- **Fase e sistema:** `N` (próxima fase), `R` (reiniciar fase), `Q` (sair)

## Como compilar

```bash
make
make run

