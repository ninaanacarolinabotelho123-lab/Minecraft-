#include <stdio.h>
#include <stdlib.h>

#define LARGURA 20
#define ALTURA 10
#define NUM_FASES 24

typedef enum {
    ZORA = 0,       // Gancho: atravessa buracos '='
    HENRY = 1,      // Escava: coleta fosseis 'F'
    DUNCAN = 2,     // Forca: quebra pedras '#'
    DINO_PEQUENO = 3, // Passagem estreita '~'
    DINO_GRANDE = 4   // Quebra bloqueio grande 'B'
} Personagem;

typedef struct {
    char nome[64];
    char dica[128];
    int px_inicial;
    int py_inicial;
    int dx_inicial;
    int dy_inicial;
    int dna_necessario;
    char grade[ALTURA][LARGURA + 1];
} Fase;

Fase fases[NUM_FASES];

const char *nomes_base[6] = {
    "Recrutamento no Cais",
    "O Gigante dos Mares",
    "A Trilha na Selva",
    "Ninho nos Penhascos",
    "A Base Abandonada",
    "Fuga Final da Ilha"
};

const char *dicas_base[6] = {
    "Colete amostras (F/D) e alcance a saida (E).",
    "Use Zora (=) e Henry (F) para pegar o DNA.",
    "Use Duncan (#) e Dino Grande (B) para abrir caminho.",
    "Dino Pequeno passa por (~); Zora passa por (=).",
    "Combine equipe e dinossauros sem ser pego por (X).",
    "Ultima corrida: junte o DNA e va para (E)."
};

void montar_fase(int idx) {
    int ciclo = idx / 6;
    int tema = idx % 6;

    snprintf(fases[idx].nome, sizeof(fases[idx].nome),
             "Fase %d - %s (Setor %d)", idx + 1, nomes_base[tema], ciclo + 1);
    snprintf(fases[idx].dica, sizeof(fases[idx].dica),
             "%s Meta: %d DNA.", dicas_base[tema], 2 + (idx % 4));

    fases[idx].px_inicial = 1;
    fases[idx].py_inicial = (idx % 2 == 0) ? 1 : 8;
    fases[idx].dx_inicial = LARGURA - 3;
    fases[idx].dy_inicial = (idx % 2 == 0) ? ALTURA - 2 : 1;
    fases[idx].dna_necessario = 2 + (idx % 4);

    for (int y = 0; y < ALTURA; y++) {
        for (int x = 0; x < LARGURA; x++) {
            if (y == 0 || y == ALTURA - 1 || x == 0 || x == LARGURA - 1) {
                fases[idx].grade[y][x] = '#';
            } else {
                fases[idx].grade[y][x] = ' ';
            }
        }
        fases[idx].grade[y][LARGURA] = '\0';
    }

    for (int y = 2; y < ALTURA - 2; y++) {
        for (int x = 2; x < LARGURA - 2; x++) {
            int padrao = (x * 3 + y * 5 + idx * 7) % 13;
            if (padrao == 0) {
                fases[idx].grade[y][x] = '#'; // Duncan quebra
            } else if (padrao == 1) {
                fases[idx].grade[y][x] = '='; // Zora atravessa
            } else if (padrao == 2) {
                fases[idx].grade[y][x] = 'F'; // Henry coleta
            } else if (padrao == 3) {
                fases[idx].grade[y][x] = '*'; // Peca LEGO
            } else if (padrao == 4) {
                fases[idx].grade[y][x] = '~'; // Dino Pequeno passa
            } else if (padrao == 5) {
                fases[idx].grade[y][x] = 'B'; // Dino Grande quebra
            }
        }
    }

    fases[idx].grade[1][5] = 'D';
    fases[idx].grade[4][10] = 'D';
    fases[idx].grade[7][14] = 'D';
    fases[idx].grade[8][3] = 'D';

    fases[idx].grade[fases[idx].py_inicial][fases[idx].px_inicial] = ' ';
    fases[idx].grade[fases[idx].py_inicial][fases[idx].px_inicial + 1] = ' ';
    fases[idx].grade[fases[idx].dy_inicial][fases[idx].dx_inicial] = ' ';
    fases[idx].grade[ALTURA - 2][LARGURA - 2] = 'E';
    fases[idx].grade[ALTURA - 2][LARGURA - 3] = ' ';
}

void inicializar_todas_fases(void) {
    for (int i = 0; i < NUM_FASES; i++) {
        montar_fase(i);
    }
}

char mapa_atual[ALTURA][LARGURA + 1];
int px, py;
int dino_x, dino_y;
int pecas = 0;
int dna = 0;
int fase_idx = 0;
int jogando = 1;
Personagem atual = ZORA;

void limpar_tela(void) {
#ifdef _WIN32
    system("cls");
#else
    system("clear");
#endif
}

const char *nome_personagem(Personagem p) {
    if (p == ZORA) return "Zora (Gancho '=')";
    if (p == HENRY) return "Dr. Henry (Escava 'F')";
    if (p == DUNCAN) return "Duncan (Quebra '#')";
    if (p == DINO_PEQUENO) return "Dino Pequeno (Passa '~')";
    return "Dino Grande (Quebra 'B')";
}

char simbolo_personagem(Personagem p) {
    if (p == ZORA) return 'Z';
    if (p == HENRY) return 'H';
    if (p == DUNCAN) return 'K';
    if (p == DINO_PEQUENO) return 'r';
    return 't';
}

void carregar_fase(int indice) {
    if (indice < 0) indice = 0;
    if (indice >= NUM_FASES) indice = 0;
    fase_idx = indice;

    for (int y = 0; y < ALTURA; y++) {
        for (int x = 0; x < LARGURA; x++) {
            mapa_atual[y][x] = fases[fase_idx].grade[y][x];
        }
        mapa_atual[y][LARGURA] = '\0';
    }

    px = fases[fase_idx].px_inicial;
    py = fases[fase_idx].py_inicial;
    dino_x = fases[fase_idx].dx_inicial;
    dino_y = fases[fase_idx].dy_inicial;
    dna = 0;
}

int celula_bloqueada_para_dino(int x, int y) {
    if (x <= 0 || x >= LARGURA - 1 || y <= 0 || y >= ALTURA - 1) return 1;
    char c = mapa_atual[y][x];
    return (c == '#' || c == '=' || c == '~' || c == 'B' || c == 'E');
}

void mover_dino(void) {
    int melhor_x = dino_x;
    int melhor_y = dino_y;
    int menor_dist = abs(px - dino_x) + abs(py - dino_y);

    int dx[4] = {1, -1, 0, 0};
    int dy[4] = {0, 0, 1, -1};

    for (int i = 0; i < 4; i++) {
        int nx = dino_x + dx[i];
        int ny = dino_y + dy[i];
        if (!celula_bloqueada_para_dino(nx, ny)) {
            int dist = abs(px - nx) + abs(py - ny);
            if (dist < menor_dist) {
                menor_dist = dist;
                melhor_x = nx;
                melhor_y = ny;
            }
        }
    }

    dino_x = melhor_x;
    dino_y = melhor_y;

    if (dino_x == px && dino_y == py) {
        limpar_tela();
        printf("O dinossauro inimigo alcancou voce! Reiniciando a fase...\n");
        pecas = (pecas >= 30) ? pecas - 30 : 0;
        carregar_fase(fase_idx);
    }
}

void desenhar_hud(void) {
    limpar_tela();
    printf("=== LEGO JURASSIC WORLD: REBIRTH ===\n");
    printf("%s (%d/%d)\n", fases[fase_idx].nome, fase_idx + 1, NUM_FASES);
    printf("%s\n", fases[fase_idx].dica);
    printf("Ativo: %s | Pecas: %d | DNA: %d/%d\n",
           nome_personagem(atual), pecas, dna, fases[fase_idx].dna_necessario);
    printf("Mover: W A S D | Trocar: 1 Zora | 2 Henry | 3 Duncan | 4 Dino Pequeno | 5 Dino Grande\n");
    printf("Comandos: N Proxima Fase | R Reiniciar | Q Sair\n\n");

    for (int y = 0; y < ALTURA; y++) {
        for (int x = 0; x < LARGURA; x++) {
            if (x == px && y == py) {
                printf("%c", simbolo_personagem(atual));
            } else if (x == dino_x && y == dino_y) {
                printf("X");
            } else {
                printf("%c", mapa_atual[y][x]);
            }
        }
        printf("\n");
    }

    printf("\nLegenda: # Pedra | B Bloqueio Grande | = Buraco | ~ Estreito | * Peca | F Fossil | D DNA | X Inimigo | E Saida\n");
}

void tentar_mover(int dx, int dy) {
    int nx = px + dx;
    int ny = py + dy;

    if (nx <= 0 || nx >= LARGURA - 1 || ny <= 0 || ny >= ALTURA - 1) return;

    char destino = mapa_atual[ny][nx];

    if (destino == '#') {
        if (atual == DUNCAN || atual == DINO_GRANDE) {
            mapa_atual[ny][nx] = ' ';
            pecas += 15;
            px = nx;
            py = ny;
        }
        return;
    }

    if (destino == 'B') {
        if (atual == DINO_GRANDE) {
            mapa_atual[ny][nx] = ' ';
            pecas += 25;
            px = nx;
            py = ny;
        }
        return;
    }

    if (destino == '=') {
        if (atual == ZORA) {
            px = nx;
            py = ny;
        }
        return;
    }

    if (destino == '~') {
        if (atual == DINO_PEQUENO) {
            px = nx;
            py = ny;
        }
        return;
    }

    if (destino == 'F') {
        if (atual == HENRY) {
            dna++;
            pecas += 50;
            mapa_atual[ny][nx] = ' ';
            px = nx;
            py = ny;
        }
        return;
    }

    if (destino == '*') {
        pecas += 10;
        mapa_atual[ny][nx] = ' ';
    } else if (destino == 'D') {
        dna++;
        pecas += 100;
        mapa_atual[ny][nx] = ' ';
    } else if (destino == 'E') {
        if (dna >= fases[fase_idx].dna_necessario) {
            limpar_tela();
            printf("Fase concluida! DNA coletado: %d | Pecas totais: %d\n", dna, pecas);
            if (fase_idx + 1 < NUM_FASES) {
                printf("Avancando para a proxima fase...\n");
                carregar_fase(fase_idx + 1);
            } else {
                printf("Voce concluiu todas as %d fases!\n", NUM_FASES);
                jogando = 0;
            }
            return;
        }
    }

    px = nx;
    py = ny;
    mover_dino();
}

int main(void) {
    char cmd;
    inicializar_todas_fases();
    carregar_fase(0);

    while (jogando) {
        desenhar_hud();
        printf("\nComando: ");
        if (scanf(" %c", &cmd) != 1) break;

        switch (cmd) {
            case 'w': case 'W': tentar_mover(0, -1); break;
            case 's': case 'S': tentar_mover(0, 1);  break;
            case 'a': case 'A': tentar_mover(-1, 0); break;
            case 'd': case 'D': tentar_mover(1, 0);  break;
            case '1': atual = ZORA;         break;
            case '2': atual = HENRY;        break;
            case '3': atual = DUNCAN;       break;
            case '4': atual = DINO_PEQUENO; break;
            case '5': atual = DINO_GRANDE;  break;
            case 'n': case 'N': carregar_fase((fase_idx + 1) % NUM_FASES); break;
            case 'r': case 'R': carregar_fase(fase_idx); break;
            case 'q': case 'Q': jogando = 0; break;
            default: break;
        }
    }

    return 0;
}
