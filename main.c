#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <debug.h>
#include <stdio.h>
#include <string.h>

#define LARGURA 20
#define ALTURA  10
#define TOTAL_FASES 24

static char padBuf[256] __attribute__((aligned(64)));

typedef struct {
    int x, y;
    int personagem; // 0=Zora, 1=Henry, 2=Duncan, 3=DinoP, 4=DinoG
    int fase;
    int dna;
    int pecas;
    int inimigo_x, inimigo_y;
    int dir_inimigo;
} Jogo;

const char *nomes_personagens[] = {
    "Zora", "Dr. Henry", "Duncan", "Dino Pequeno", "Dino Grande"
};

const char simbolos_personagens[] = { 'Z', 'H', 'D', 'd', 'G' };

static void carregar_modulos(void) {
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
}

static void esperar_pad_pronto(int port, int slot) {
    int state = padGetState(port, slot);
    while ((state != PAD_STATE_STABLE) && (state != PAD_STATE_FINDCTP1)) {
        if (state == PAD_STATE_DISCONN) return;
        state = padGetState(port, slot);
    }
}

static void iniciar_fase(Jogo *j, int fase) {
    j->fase = fase;
    j->x = 2;
    j->y = 5;
    j->inimigo_x = 14 + (fase % 4);
    j->inimigo_y = 2 + (fase % 5);
    j->dir_inimigo = (fase % 2 == 0) ? 1 : -1;
}

static void desenhar(Jogo *j) {
    scr_clear();
    scr_printf("=== LEGO JURASSIC WORLD: REBIRTH (PS2) ===\n");
    scr_printf("Fase: %d/%d | Personagem: %s\n", j->fase, TOTAL_FASES, nomes_personagens[j->personagem]);
    scr_printf("DNA: %d | Pecas: %d\n\n", j->dna, j->pecas);

    for (int y = 0; y < ALTURA; y++) {
        for (int x = 0; x < LARGURA; x++) {
            if (x == 0 || x == LARGURA - 1 || y == 0 || y == ALTURA - 1) {
                scr_printf("#");
            } else if (x == j->x && y == j->y) {
                scr_printf("%c", simbolos_personagens[j->personagem]);
            } else if (x == j->inimigo_x && y == j->inimigo_y) {
                scr_printf("R");
            } else if (x == 17 && y == 5) {
                scr_printf("E"); // Saida / DNA
            } else if ((x + y + j->fase) % 7 == 0) {
                scr_printf("*"); // Peca
            } else {
                scr_printf(".");
            }
        }
        scr_printf("\n");
    }

    scr_printf("\n[D-Pad] Mover  [L1/R1] Trocar Personagem\n");
    scr_printf("[X] Proxima Fase  [START] Reiniciar Fase\n");
}

int main(void) {
    SifInitRpc(0);
    carregar_modulos();
    init_scr();

    padInit(0);
    padPortOpen(0, 0, padBuf);
    esperar_pad_pronto(0, 0);

    Jogo j;
    memset(&j, 0, sizeof(j));
    iniciar_fase(&j, 1);

    struct padButtonStatus buttons;
    u32 old_pad = 0;
    int frame = 0;

    desenhar(&j);

    while (1) {
        int ret = padRead(0, 0, &buttons);
        if (ret != 0) {
            u32 paddata = 0xffff ^ buttons.btns;
            u32 new_pad = paddata & ~old_pad;
            old_pad = paddata;

            int mudou = 0;

            if (new_pad & PAD_UP && j.y > 1)    { j.y--; mudou = 1; }
            if (new_pad & PAD_DOWN && j.y < ALTURA - 2) { j.y++; mudou = 1; }
            if (new_pad & PAD_LEFT && j.x > 1)  { j.x--; mudou = 1; }
            if (new_pad & PAD_RIGHT && j.x < LARGURA - 2) { j.x++; mudou = 1; }

            if (new_pad & PAD_R1) {
                j.personagem = (j.personagem + 1) % 5;
                mudou = 1;
            }
            if (new_pad & PAD_L1) {
                j.personagem = (j.personagem + 4) % 5;
                mudou = 1;
            }
            if (new_pad & PAD_CROSS) {
                int prox = (j.fase < TOTAL_FASES) ? j.fase + 1 : 1;
                iniciar_fase(&j, prox);
                mudou = 1;
            }
            if (new_pad & PAD_START) {
                iniciar_fase(&j, j.fase);
                mudou = 1;
            }

            if (mudou) {
                if ((j.x + j.y + j.fase) % 7 == 0) j.pecas += 10;
                if (j.x == 17 && j.y == 5) {
                    j.dna++;
                    int prox = (j.fase < TOTAL_FASES) ? j.fase + 1 : 1;
                    iniciar_fase(&j, prox);
                }
                desenhar(&j);
            }
        }

        frame++;
        if (frame >= 25) {
            frame = 0;
            j.inimigo_y += j.dir_inimigo;
            if (j.inimigo_y <= 1 || j.inimigo_y >= ALTURA - 2) {
                j.dir_inimigo = -j.dir_inimigo;
            }
            if (j.x == j.inimigo_x && j.y == j.inimigo_y) {
                iniciar_fase(&j, j.fase);
            }
            desenhar(&j);
        }

        // Pequena pausa simples
        for (volatile int d = 0; d < 120000; d++) {}
    }

    return 0;
}
