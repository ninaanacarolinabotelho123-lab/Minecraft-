/*
 * main.c - HOUSE FLIPPER 3D para PS2 (PS2SDK + gsKit + audsrv).
 * Primeira pessoa, igual ao jogo original: ande pela casa, limpe, conserte e pinte.
 *
 * Voce tem uma casa-base (hub). Dela voce:
 *   - COMPUTADOR: ve casas a venda, compra uma, reforma e revende mais caro
 *   - TELEFONE:   pega servicos aleatorios de clientes (faxina, reparos, pintura)
 *   - BANCADA:    compra melhorias de ferramentas
 *   - CAMA:       dorme e passa para o proximo dia (novas casas e servicos)
 *
 * Controles (3D, primeira pessoa):
 *   Analogico esq. andar / lado    Analogico dir. olhar
 *   D-pad       cima/baixo andar, esq./dir. girar (se nao tiver analogico)
 *   X           usar / confirmar (segurar para trabalhar)
 *   Quadrado    trocar ferramenta  Triangulo vender a casa (aperte 2x)
 *   L1 / R1     trocar a cor da tinta (12 cores; a cor da moda do dia da bonus)
 *   Circulo     voltar / sair da casa    Start  comecar / pausar
 *
 * Todas as texturas e moveis sao desenhados por codigo (sem arquivos de imagem).
 */
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <malloc.h>
#include <tamtypes.h>

#include <gsKit.h>
#include <dmaKit.h>
#include <libpad.h>

#include "audio.h"

/* ====================== Pad ====================== */

static char pad_buf[256] __attribute__((aligned(64)));

static int pad_setup(void)
{
    int ret, state;

    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    ret = SifLoadModule("rom0:PADMAN", 0, NULL);
    if (ret < 0) {
        printf("pad: falha ao carregar PADMAN (%d)\n", ret);
        return -1;
    }
    padInit(0);
    if (!padPortOpen(0, 0, pad_buf)) {
        printf("pad: padPortOpen falhou\n");
        return -2;
    }
    padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);   /* liga os analogicos */
    /* espera o controle ficar pronto, mas sem travar se nao houver controle */
    for (int i = 0; i < 2000000; i++) {
        state = padGetState(0, 0);
        if (state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1) break;
    }
    return 0;
}

/* analogicos: -1..1 (cima = negativo), com zona morta */
static float ax_l = 0, ay_l = 0, ax_r = 0, ay_r = 0;

static float stick_axis(unsigned char v)
{
    float f = ((int)v - 128) / 128.0f;
    if (f > -0.22f && f < 0.22f) return 0.0f;
    return f;
}

static u32 pad_read(void)
{
    struct padButtonStatus status;
    ax_l = ay_l = ax_r = ay_r = 0;
    int st = padGetState(0, 0);
    if (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1)
        return 0;
    if (padRead(0, 0, &status) == 0)
        return 0;
    if ((status.mode >> 4) == PAD_TYPE_DUALSHOCK) {      /* so usa o analogico se for DualShock */
        ax_l = stick_axis(status.ljoy_h); ay_l = stick_axis(status.ljoy_v);
        ax_r = stick_axis(status.rjoy_h); ay_r = stick_axis(status.rjoy_v);
    }
    return 0xffff ^ status.btns;   /* 1 = apertado */
}

#define PRESSED(b) ((pad & (b)) && !(prev & (b)))

/* ====================== Dados das casas ====================== */

#define TILE       32
#define COLS       20
#define ROWS       11
#define MAP_Y      48          /* faixa de HUD em cima */
#define MAX_ROOMS  6
#define MAX_FURN   16
#define MAX_TASKS  48
#define N_LAYOUTS  4
#define HUB_LAYOUT 3

enum { F_WOOD, F_TILE, F_CARPET };
enum { FU_BED, FU_SOFA, FU_TV, FU_TABLE, FU_STOVE, FU_FRIDGE, FU_SINK, FU_TOILET, FU_TUB,
       FU_WARDROBE, FU_DESK, FU_PLANT,
       FU_PC, FU_PHONE, FU_BENCH, FU_MYBED };   /* de FU_PC em diante: interativos */

typedef struct { int c0, r0, c1, r1; const char *name; int floor; } room_t;
typedef struct { int kind, c, r, w, h; } furn_t;
typedef struct {
    const char *name;
    const char *map[ROWS];          /* '#' parede, '.' piso */
    int n_rooms; room_t rooms[MAX_ROOMS];
    int n_furn;  furn_t furn[MAX_FURN];
    int start_c, start_r;
    int base_price;
    int size;                       /* 0 pequeno, 1 medio, 2 grande */
} layout_t;

static const layout_t layouts[N_LAYOUTS] = {
    { "CASA",
      { "####################",
        "#......#...........#",
        "#......#...........#",
        "#..................#",
        "#......#...........#",
        "####.#####.#########",
        "#......#...........#",
        "#......#...........#",
        "#..................#",
        "#......#...........#",
        "####################" },
      4, { {1,1,6,4,"QUARTO",F_CARPET}, {8,1,18,4,"SALA",F_WOOD}, {1,6,6,9,"BANHEIRO",F_TILE}, {8,6,18,9,"COZINHA",F_TILE} },
      12, { {FU_BED,1,1,2,2}, {FU_WARDROBE,5,1,2,1}, {FU_TV,12,1,2,1}, {FU_SOFA,12,3,3,1}, {FU_PLANT,18,1,1,1}, {FU_TOILET,1,6,1,1}, {FU_SINK,2,6,1,1}, {FU_TUB,5,6,2,1}, {FU_SINK,15,6,1,1}, {FU_STOVE,16,6,1,1}, {FU_FRIDGE,17,6,1,1}, {FU_TABLE,13,8,2,2} },
      4, 3, 9000, 1 },
    { "APARTAMENTO",
      { "####################",
        "#.........#........#",
        "#.........#........#",
        "#.........#........#",
        "#..................#",
        "#.........##.#######",
        "#.........#........#",
        "#.........#........#",
        "#.........#........#",
        "#.........#........#",
        "####################" },
      3, { {1,1,9,9,"SALA E COZINHA",F_WOOD}, {11,1,18,4,"QUARTO",F_CARPET}, {11,6,18,9,"BANHEIRO",F_TILE} },
      13, { {FU_TV,3,1,2,1}, {FU_SOFA,3,3,3,1}, {FU_PLANT,9,1,1,1}, {FU_FRIDGE,1,9,1,1}, {FU_STOVE,2,9,1,1}, {FU_SINK,3,9,1,1}, {FU_TABLE,6,7,2,2}, {FU_WARDROBE,11,1,2,1}, {FU_DESK,14,1,2,1}, {FU_BED,17,1,2,2}, {FU_SINK,17,6,1,1}, {FU_TOILET,18,6,1,1}, {FU_TUB,17,9,2,1} },
      3, 4, 6000, 0 },
    { "SOBRADO",
      { "####################",
        "#.....#.....#......#",
        "#.....#.....#......#",
        "#.....#.....#......#",
        "#.....#.....#......#",
        "###.#####.#####.####",
        "#.........#........#",
        "#.........#........#",
        "#..................#",
        "#.........#........#",
        "####################" },
      5, { {1,1,5,4,"QUARTO 1",F_CARPET}, {7,1,11,4,"QUARTO 2",F_CARPET}, {13,1,18,4,"BANHEIRO",F_TILE}, {1,6,9,9,"SALA",F_WOOD}, {11,6,18,9,"COZINHA",F_TILE} },
      14, { {FU_BED,1,1,2,2}, {FU_WARDROBE,4,1,2,1}, {FU_DESK,7,1,2,1}, {FU_BED,10,1,2,2}, {FU_TOILET,13,1,1,1}, {FU_SINK,14,1,1,1}, {FU_TUB,17,1,2,1}, {FU_TV,5,6,2,1}, {FU_SOFA,5,8,3,1}, {FU_PLANT,1,9,1,1}, {FU_SINK,16,6,1,1}, {FU_FRIDGE,17,6,1,1}, {FU_STOVE,18,6,1,1}, {FU_TABLE,14,8,2,2} },
      3, 7, 14000, 2 },
    { "NOSSA CASA",
      { "####################",
        "#........#.........#",
        "#........#.........#",
        "#..................#",
        "#........#.........#",
        "#........#.........#",
        "####.#########.#####",
        "#..................#",
        "#..................#",
        "#..................#",
        "####################" },
      3, { {1,1,8,5,"ESCRITORIO",F_WOOD}, {10,1,18,5,"QUARTO",F_CARPET}, {1,7,18,9,"OFICINA",F_TILE} },
      8, { {FU_PC,2,1,2,1}, {FU_PHONE,7,1,1,1}, {FU_SOFA,1,5,3,1}, {FU_PLANT,8,5,1,1}, {FU_WARDROBE,10,1,2,1}, {FU_MYBED,17,1,2,2}, {FU_PLANT,18,5,1,1}, {FU_BENCH,9,9,3,1} },
      4, 7, 0, 1 }
};


#define N_PAINT 12
static const u8 paint_pal[N_PAINT][3] = {
    { 0xe8, 0xb4, 0xb8 }, { 0xb4, 0xd4, 0xe8 }, { 0xc8, 0xe8, 0xb4 }, { 0xf0, 0xe0, 0x9c },
    { 0xd4, 0xc0, 0xe8 }, { 0xf0, 0xc8, 0xa0 }, { 0xee, 0xf2, 0xf4 }, { 0xa8, 0xad, 0xb8 },
    { 0xc8, 0x78, 0x5a }, { 0x8a, 0x9a, 0x5a }, { 0x3a, 0x5a, 0x8a }, { 0x8a, 0x3a, 0x4a },
};
static const char *paint_name[N_PAINT] = {
    "ROSA", "AZUL CEU", "VERDE MENTA", "AMARELO", "LILAS", "PESSEGO",
    "BRANCO GELO", "CINZA", "TERRACOTA", "VERDE OLIVA", "AZUL MARINHO", "VINHO",
};
#define TREND_BONUS 250      /* bonus por comodo pintado na cor da moda */

static int lay_room(const layout_t *L, int c, int r)
{
    for (int i = 0; i < L->n_rooms; i++)
        if (c >= L->rooms[i].c0 && c <= L->rooms[i].c1 &&
            r >= L->rooms[i].r0 && r <= L->rooms[i].r1)
            return i;
    return -1;
}

static int lay_solid(const layout_t *L, int c, int r)
{
    if (c < 0 || r < 0 || c >= COLS || r >= ROWS) return 1;
    if (L->map[r][c] == '#') return 1;
    for (int i = 0; i < L->n_furn; i++) {
        const furn_t *f = &L->furn[i];
        if (c >= f->c && c < f->c + f->w && r >= f->r && r < f->r + f->h) return 1;
    }
    return 0;
}

/* ====================== Tarefas e casas ====================== */

enum { T_TRASH = 0, T_STAIN, T_BROKEN, T_LEAK, T_HOLE, T_WINDOW, T_MOLD, T_WIRE, T_PAINT, N_TOOLS };
#define N_TASK_TYPES T_PAINT
static const char *tool_name[N_TOOLS] = {
    "LUVA", "ESPONJA", "MARTELO", "CHAVE INGLESA", "ESPATULA", "RODO", "ESCOVA", "ALICATE", "ROLO DE TINTA" };
static const char *tool_target[N_TOOLS] = {
    "ENTULHO", "MANCHA", "MOVEL QUEBRADO", "VAZAMENTO", "BURACO", "JANELA SUJA", "MOFO", "FIACAO", "COMODO" };
static const u8 tool_color[N_TOOLS][3] = {
    { 0xd0, 0xd0, 0xd0 }, { 0x60, 0xc0, 0xff }, { 0xff, 0x90, 0x40 }, { 0x50, 0xa0, 0xff },
    { 0xe8, 0xe0, 0xc8 }, { 0x90, 0xf0, 0xf0 }, { 0x70, 0xd0, 0x60 }, { 0xff, 0xd0, 0x30 },
    { 0xff, 0x60, 0xa0 },
};
static const float task_hp[N_TASK_TYPES]   = { 20.0f, 60.0f, 80.0f, 90.0f, 70.0f, 50.0f, 75.0f, 100.0f };
static const int   task_weight[N_TASK_TYPES] = { 1, 2, 3, 4, 3, 2, 3, 4 };
static const int   task_cost[N_TASK_TYPES] = { 0, 0, 60, 90, 50, 0, 20, 110 };   /* material, so na compra */
static const int   task_pay[N_TASK_TYPES]  = { 28, 50, 80, 110, 85, 55, 90, 130 };
#define PAINT_WEIGHT 4

#define COST_FIX    60
#define COST_PAINT  80
#define WORK_RATE   40.0f

enum { MODE_FLIP = 0, MODE_JOB, MODE_HUB };

typedef struct { int type; float x, y, hp; int done; } task_t;

typedef struct {
    int valid, layout, mode, pal, kind, need_paint;
    task_t tasks[MAX_TASKS]; int n_tasks;
    int painted[MAX_ROOMS]; float paint_hp[MAX_ROOMS]; int paint_idx[MAX_ROOMS];
    int price, market, spent, reward;
    char name[40];
} house_t;

static const char *hoods[6] = { "CENTRO", "BAIRRO LUA", "VILA NOVA", "JARDIM SOL", "PORTO", "MORRO ALTO" };
static const char *clients[6] = { "SRA MARIA", "SR JOAO", "DONA LUCIA", "SR PAULO", "FAM SOUZA", "SRA ANA" };
#define N_KINDS 8
#define NL 4                                   /* casas e servicos por dia */
static const char *job_kind[N_KINDS] = { "FAXINA", "REPAROS", "PINTURA", "REFORMA", "ENCANAMENTO", "JANELAS", "ELETRICA", "MOFO" };
/* tipos de tarefa de cada servico (-1 termina); REFORMA sorteia todos */
static const int kind_types[N_KINDS][5] = {
    { T_TRASH, T_STAIN, T_MOLD, -1, -1 },
    { T_BROKEN, T_HOLE, T_WIRE, -1, -1 },
    { T_HOLE, T_STAIN, -1, -1, -1 },
    { T_TRASH, T_STAIN, T_BROKEN, T_HOLE, T_WINDOW },
    { T_LEAK, T_STAIN, T_BROKEN, T_MOLD, -1 },
    { T_WINDOW, T_TRASH, T_STAIN, -1, -1 },
    { T_WIRE, T_HOLE, T_BROKEN, -1, -1 },
    { T_MOLD, T_STAIN, T_LEAK, -1, -1 },
};

static house_t hub_house, owned, active_job, lst[NL], jobs[NL];
static int has_owned = 0;

/* ====================== Estado global ====================== */

enum { ST_TITLE, ST_HUB, ST_HOUSE };
static int state = ST_TITLE;
static unsigned frames = 0;
static int paused = 0;

typedef struct { float x, y; } vec_t;      /* x e z do mundo, em tiles (y = z) */
static vec_t pl;
static float yaw = 0.0f, pitch = 0.0f;    /* 0 = olhando para o norte (-z) */
#define PR 0.22f                          /* raio do jogador */
static int find_target(int type);

static const layout_t *lay = &layouts[HUB_LAYOUT];
static house_t *cur = &hub_house;

static int tool = 0;
static int paint_sel = 0;     /* cor escolhida (L1/R1) */
static int trend = 0;         /* cor da moda do dia */
static int cash = 6000, day = 1;
static int houses_sold = 0, jobs_done = 0, total_profit = 0;
static int pro_tools = 0, discount = 0;
static float work_progress = 0.0f, work_tick = 0.0f, sell_armed = 0.0f;
static char msg[96];
static float msg_time = 0.0f;
static char prompt[64];

static int menu_open = 0, menu_kind = 0, menu_sel = 0, menu_n = 0;
static char menu_item[6][72];
enum { M_PC = 1, M_PHONE, M_BENCH };

static void say(const char *text, float seconds)
{
    strncpy(msg, text, sizeof(msg) - 1);
    msg[sizeof(msg) - 1] = 0;
    msg_time = seconds;
}

static int cost_task(int type) { return (cur->mode == MODE_JOB) ? 0 : (discount ? task_cost[type] * 7 / 10 : task_cost[type]); }
static int cost_paint(void) { return (cur->mode == MODE_JOB) ? 0 : (discount ? COST_PAINT * 7 / 10 : COST_PAINT); }

/* ====================== Geracao ====================== */

static int too_close(const house_t *h, float x, float y)
{
    for (int i = 0; i < h->n_tasks; i++) {
        float dx = h->tasks[i].x - x, dy = h->tasks[i].y - y;
        if (dx * dx + dy * dy < 1.6f) return 1;
    }
    return 0;
}

static void gen_tasks(house_t *h, const layout_t *L, const int *plan)
{
    h->n_tasks = 0;
    for (int t = 0; t < N_TASK_TYPES; t++) {
        for (int k = 0; k < plan[t]; k++) {
            if (h->n_tasks >= MAX_TASKS) return;
            for (int tries = 0; tries < 120; tries++) {
                int c = 1 + rand() % (COLS - 2), r = 1 + rand() % (ROWS - 2);
                if (lay_solid(L, c, r) || lay_room(L, c, r) < 0) continue;
                float x = c + 0.5f, y = r + 0.5f;
                if (too_close(h, x, y)) continue;
                task_t *tk = &h->tasks[h->n_tasks++];
                tk->type = t; tk->x = x; tk->y = y; tk->hp = task_hp[t]; tk->done = 0;
                break;
            }
        }
    }
}

static void reset_paint(house_t *h)
{
    for (int r = 0; r < MAX_ROOMS; r++) { h->painted[r] = 0; h->paint_hp[r] = 100.0f; }
}

static void gen_listing(house_t *h)
{
    memset(h, 0, sizeof(*h));
    h->valid = 1; h->mode = MODE_FLIP; h->need_paint = rand() % 5 != 0;   /* as vezes ja vem pintada */
    h->layout = rand() % 3;
    h->pal = rand() % 6;
    const layout_t *L = &layouts[h->layout];
    int d = rand() % 3;                                  /* nivel de sujeira */
    h->price = (L->base_price * (60 + rand() % 23) / 100) / 50 * 50;
    h->market = (h->price * (135 + rand() % 41) / 100) / 50 * 50;
    snprintf(h->name, sizeof(h->name), "%s", hoods[rand() % 6]);
    reset_paint(h);
    /* cada casa tem um "defeito principal" e problemas aleatorios de todos os tipos */
    int plan[N_TASK_TYPES], main_t = rand() % N_TASK_TYPES;
    for (int t = 0; t < N_TASK_TYPES; t++) {
        int base = (t <= T_BROKEN) ? 2 + L->size + d : 0;
        plan[t] = base + rand() % (2 + d + L->size / 2) - ((t > T_BROKEN) ? rand() % 2 : 0);
        if (plan[t] < 0) plan[t] = 0;
        if (t == main_t) plan[t] += 2 + rand() % 3;
    }
    gen_tasks(h, L, plan);
    h->kind = main_t;                                    /* usado so para mostrar o problema principal */
}

static void gen_job(house_t *h)
{
    memset(h, 0, sizeof(*h));
    h->valid = 1; h->mode = MODE_JOB;
    h->layout = rand() % 3;
    h->pal = rand() % 6;
    h->kind = rand() % N_KINDS;
    const layout_t *L = &layouts[h->layout];
    int plan[N_TASK_TYPES] = { 0 };
    if (h->kind == 3) {                                  /* REFORMA: um pouco de tudo */
        for (int t = 0; t < N_TASK_TYPES; t++) plan[t] = rand() % (2 + L->size);
    } else {
        for (int k = 0; k < 5 && kind_types[h->kind][k] >= 0; k++)
            plan[kind_types[h->kind][k]] = 1 + L->size + rand() % 3;
    }
    h->need_paint = (h->kind == 2 || h->kind == 3);
    reset_paint(h);
    gen_tasks(h, L, plan);
    int rw = 40 + rand() % 60 + (h->need_paint ? L->n_rooms * 110 : 0);
    for (int i = 0; i < h->n_tasks; i++) rw += task_pay[h->tasks[i].type];
    h->reward = rw / 10 * 10;
    snprintf(h->name, sizeof(h->name), "%s", clients[rand() % 6]);
}

static void gen_day(void)
{
    trend = rand() % N_PAINT;
    for (int i = 0; i < NL; i++) { gen_listing(&lst[i]); gen_job(&jobs[i]); }
}

static void init_hub(void)
{
    memset(&hub_house, 0, sizeof(hub_house));
    hub_house.layout = HUB_LAYOUT; hub_house.mode = MODE_HUB; hub_house.pal = 2;
    for (int r = 0; r < MAX_ROOMS; r++) { hub_house.painted[r] = 1; hub_house.paint_idx[r] = (r * 5 + 1) % N_PAINT; }
}

/* ====================== Progresso ====================== */

static int tasks_done(const house_t *h)
{
    int n = 0;
    for (int i = 0; i < h->n_tasks; i++) n += h->tasks[i].done;
    if (h->need_paint)
        for (int r = 0; r < layouts[h->layout].n_rooms; r++) n += h->painted[r];
    return n;
}
static int tasks_total(const house_t *h)
{
    return h->n_tasks + (h->need_paint ? layouts[h->layout].n_rooms : 0);
}
static int all_done(const house_t *h) { return tasks_done(h) >= tasks_total(h); }

static int house_value(const house_t *h)
{
    float tot = 0, done = 0;
    for (int i = 0; i < h->n_tasks; i++) {
        int w = task_weight[h->tasks[i].type];
        tot += w; if (h->tasks[i].done) done += w;
    }
    for (int r = 0; r < layouts[h->layout].n_rooms; r++) {
        tot += PAINT_WEIGHT; if (h->painted[r]) done += PAINT_WEIGHT;
    }
    float p = (tot > 0) ? done / tot : 1.0f;
    int bonus = 0;
    for (int r = 0; r < layouts[h->layout].n_rooms; r++)
        if (h->painted[r] && h->paint_idx[r] == trend) bonus += TREND_BONUS;
    return h->price + (int)((h->market - h->price) * p) + bonus;
}

/* ====================== Movimento e colisao ====================== */

static int blocked(float x, float y)
{
    return lay_solid(lay, (int)floorf(x - PR), (int)floorf(y - PR)) ||
           lay_solid(lay, (int)floorf(x + PR), (int)floorf(y - PR)) ||
           lay_solid(lay, (int)floorf(x - PR), (int)floorf(y + PR)) ||
           lay_solid(lay, (int)floorf(x + PR), (int)floorf(y + PR));
}

static void move_player(float dt, u32 pad)
{
    float turn = 0, fwd = 0, strafe = 0;
    if (pad & PAD_LEFT)  turn -= 1.0f;
    if (pad & PAD_RIGHT) turn += 1.0f;
    if (pad & PAD_UP)    fwd  += 1.0f;
    if (pad & PAD_DOWN)  fwd  -= 1.0f;
    fwd    -= ay_l;
    strafe += ax_l;

    yaw   += (turn * 1.9f + ax_r * 2.8f) * dt;
    pitch += -ay_r * 1.8f * dt;
    if (pitch > 0.75f) pitch = 0.75f;
    if (pitch < -0.75f) pitch = -0.75f;
    if (yaw > 6.2831853f) yaw -= 6.2831853f;
    if (yaw < 0.0f) yaw += 6.2831853f;

    float len = sqrtf(fwd * fwd + strafe * strafe);
    if (len > 1.0f) { fwd /= len; strafe /= len; }
    float fx = sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = sinf(yaw);
    float dx = (fx * fwd + rx * strafe) * 2.2f * dt;
    float dz = (fz * fwd + rz * strafe) * 2.2f * dt;
    if (dx != 0 && !blocked(pl.x + dx, pl.y)) pl.x += dx;
    if (dz != 0 && !blocked(pl.x, pl.y + dz)) pl.y += dz;
}

static void place_player(void)
{
    pl.x = lay->start_c + 0.5f; pl.y = lay->start_r + 0.5f;
    yaw = 0.0f; pitch = 0.0f;
}

static void enter_hub(void)
{
    state = ST_HUB; cur = &hub_house; lay = &layouts[HUB_LAYOUT];
    place_player(); menu_open = 0; work_progress = 0; sell_armed = 0;
}

static void enter_house(house_t *h)
{
    state = ST_HOUSE; cur = h; lay = &layouts[h->layout];
    place_player(); tool = 0; work_progress = 0; sell_armed = 0; menu_open = 0;
}

/* ====================== Trabalho na casa ====================== */

static void do_work(float dt)
{
    int worked = 0;
    float rate = WORK_RATE * (pro_tools ? 1.4f : 1.0f);
    work_progress = 0.0f;

    if (tool == T_PAINT) {
        if (!cur->need_paint) return;
        int r = lay_room(lay, (int)pl.x, (int)pl.y);
        if (r >= 0 && !cur->painted[r]) {
            if (cash < cost_paint()) {
                if (msg_time <= 0) { say("SEM DINHEIRO PARA A TINTA", 1.5f); audio_play(SFX_DENY); }
                return;
            }
            cur->paint_hp[r] -= rate * 1.5f * dt;
            work_progress = 1.0f - cur->paint_hp[r] / 100.0f;
            worked = 1;
            if (cur->paint_hp[r] <= 0) {
                cur->painted[r] = 1;
                cur->paint_idx[r] = paint_sel;
                cash -= cost_paint(); cur->spent += cost_paint();
                audio_play(SFX_DONE);
                if (paint_sel == trend && cur->mode == MODE_FLIP) say("COR DA MODA! BONUS NO VALOR", 2.0f);
                else say("COMODO PINTADO!", 1.5f);
                work_progress = 0; worked = 0;
            }
        }
    } else {
        int best = find_target(tool);
        if (best >= 0) {
            task_t *t = &cur->tasks[best];
            if (cash < cost_task(t->type)) {
                if (msg_time <= 0) { say("SEM DINHEIRO PARA O MATERIAL", 1.5f); audio_play(SFX_DENY); }
                return;
            }
            t->hp -= rate * dt;
            work_progress = 1.0f - t->hp / task_hp[t->type];
            worked = 1;
            if (t->hp <= 0) {
                t->done = 1;
                if (cost_task(t->type) > 0) { cash -= cost_task(t->type); cur->spent += cost_task(t->type); }
                audio_play(SFX_DONE);
                work_progress = 0; worked = 0;
            }
        }
    }

    if (worked) {
        work_tick -= dt;
        if (work_tick <= 0) { audio_play(SFX_WORK); work_tick = 0.28f; }
    }
}

static void sell_house(void)
{
    int value = house_value(&owned);
    int profit = value - owned.price - owned.spent;
    cash += value;
    total_profit += profit;
    houses_sold++;
    has_owned = 0;
    audio_play(SFX_SOLD);
    enter_hub();
    snprintf(msg, sizeof(msg), "VENDIDA POR $%d  LUCRO $%d", value, profit);
    msg_time = 4.0f;
}

static void update_house(float dt, u32 pad, u32 prev)
{
    move_player(dt, pad);

    if (PRESSED(PAD_SQUARE)) { tool = (tool + 1) % N_TOOLS; audio_play(SFX_TOOL); }
    if (PRESSED(PAD_L2))     { tool = (tool + N_TOOLS - 1) % N_TOOLS; audio_play(SFX_TOOL); }
    if (PRESSED(PAD_R1)) { paint_sel = (paint_sel + 1) % N_PAINT; audio_play(SFX_TOOL); }
    if (PRESSED(PAD_L1)) { paint_sel = (paint_sel + N_PAINT - 1) % N_PAINT; audio_play(SFX_TOOL); }

    if (PRESSED(PAD_CIRCLE)) {
        if (cur->mode == MODE_JOB) { say("SERVICO CANCELADO", 2.0f); audio_play(SFX_DENY); }
        enter_hub();
        return;
    }
    if (cur->mode == MODE_FLIP && PRESSED(PAD_TRIANGLE)) {
        if (sell_armed > 0) { sell_house(); return; }
        snprintf(msg, sizeof(msg), "TRIANGULO DE NOVO: VENDER POR $%d", house_value(&owned));
        msg_time = 3.0f; sell_armed = 3.0f; audio_play(SFX_TOOL);
    }

    if (pad & PAD_CROSS) do_work(dt);
    else { work_progress = 0; work_tick = 0; }

    if (sell_armed > 0) sell_armed -= dt;
    if (msg_time > 0) msg_time -= dt;

    if (cur->mode == MODE_JOB && all_done(cur)) {
        cash += cur->reward; jobs_done++;
        audio_play(SFX_SOLD);
        enter_hub();
        snprintf(msg, sizeof(msg), "SERVICO CONCLUIDO! RECEBEU $%d", active_job.reward);
        msg_time = 4.0f;
    }
}

/* ====================== Casa-base e menus ====================== */

static int find_interact(void)
{
    float fx = sinf(yaw), fz = -cosf(yaw);
    int best = -1; float bestd = 1.9f * 1.9f;
    for (int i = 0; i < lay->n_furn; i++) {
        const furn_t *f = &lay->furn[i];
        if (f->kind < FU_PC) continue;
        float x0 = (float)f->c, z0 = (float)f->r, x1 = x0 + f->w, z1 = z0 + f->h;
        float dx = (pl.x < x0) ? x0 - pl.x : (pl.x > x1 ? pl.x - x1 : 0);
        float dz = (pl.y < z0) ? z0 - pl.y : (pl.y > z1 ? pl.y - z1 : 0);
        float d2 = dx * dx + dz * dz;
        if (d2 >= bestd) continue;
        float cx = (x0 + x1) * 0.5f - pl.x, cz = (z0 + z1) * 0.5f - pl.y;
        float cl = sqrtf(cx * cx + cz * cz);
        if (cl > 0.01f && (cx * fx + cz * fz) / cl < 0.45f) continue;   /* precisa estar olhando */
        bestd = d2; best = i;
    }
    return best;
}

static void build_menu(int kind)
{
    menu_kind = kind; menu_sel = 0; menu_open = 1;
    if (kind == M_PC) {
        for (int i = 0; i < NL; i++) {
            if (lst[i].valid)
                snprintf(menu_item[i], sizeof(menu_item[i]), "%s %s $%d VALE $%d %s",
                         layouts[lst[i].layout].name, lst[i].name, lst[i].price, lst[i].market,
                         lst[i].need_paint ? "" : "PINTADA");
            else
                snprintf(menu_item[i], sizeof(menu_item[i]), "(VENDIDA)");
        }
        snprintf(menu_item[NL], sizeof(menu_item[NL]), has_owned ? "IR PARA A CASA COMPRADA" : "(SEM CASA COMPRADA)");
        snprintf(menu_item[NL + 1], sizeof(menu_item[NL + 1]), "FECHAR");
        menu_n = NL + 2;
    } else if (kind == M_PHONE) {
        for (int i = 0; i < NL; i++) {
            if (jobs[i].valid)
                snprintf(menu_item[i], sizeof(menu_item[i]), "%s %s %s PAGA $%d",
                         job_kind[jobs[i].kind], layouts[jobs[i].layout].name, jobs[i].name, jobs[i].reward);
            else
                snprintf(menu_item[i], sizeof(menu_item[i]), "(JA ATENDIDO)");
        }
        snprintf(menu_item[NL], sizeof(menu_item[NL]), "FECHAR");
        menu_n = NL + 1;
    } else {
        snprintf(menu_item[0], sizeof(menu_item[0]), pro_tools ? "FERRAMENTAS PRO (COMPRADO)" : "FERRAMENTAS PRO +40%% VELOCIDADE $600");
        snprintf(menu_item[1], sizeof(menu_item[1]), discount ? "MATERIAL ATACADO (COMPRADO)" : "MATERIAL ATACADO -30%% CUSTO $800");
        snprintf(menu_item[2], sizeof(menu_item[2]), "FECHAR");
        menu_n = 3;
    }
}

static void deny(const char *t) { say(t, 2.0f); audio_play(SFX_DENY); }

static void menu_confirm(void)
{
    int s = menu_sel;
    if (menu_kind == M_PC) {
        if (s < NL) {
            if (!lst[s].valid) { deny("ESSA CASA JA FOI VENDIDA"); return; }
            if (has_owned)     { deny("VENDA SUA CASA ATUAL ANTES"); return; }
            if (cash < lst[s].price) { deny("DINHEIRO INSUFICIENTE"); return; }
            cash -= lst[s].price;
            owned = lst[s]; owned.spent = 0; owned.mode = MODE_FLIP;
            lst[s].valid = 0; has_owned = 1;
            audio_play(SFX_DONE);
            enter_house(&owned);
            say("COMPROU! LIMPE, CONSERTE E PINTE", 4.0f);
        } else if (s == NL) {
            if (!has_owned) { deny("VOCE NAO TEM CASA COMPRADA"); return; }
            enter_house(&owned);
        } else menu_open = 0;
    } else if (menu_kind == M_PHONE) {
        if (s < NL) {
            if (!jobs[s].valid) { deny("SERVICO JA ATENDIDO"); return; }
            active_job = jobs[s]; jobs[s].valid = 0;
            audio_play(SFX_TOOL);
            enter_house(&active_job);
            say("SERVICO ACEITO. O CLIENTE PAGA O MATERIAL", 4.0f);
        } else menu_open = 0;
    } else {
        if (s == 0) {
            if (pro_tools) deny("JA COMPRADO");
            else if (cash < 600) deny("DINHEIRO INSUFICIENTE");
            else { cash -= 600; pro_tools = 1; audio_play(SFX_DONE); build_menu(M_BENCH); menu_sel = 0; }
        } else if (s == 1) {
            if (discount) deny("JA COMPRADO");
            else if (cash < 800) deny("DINHEIRO INSUFICIENTE");
            else { cash -= 800; discount = 1; audio_play(SFX_DONE); build_menu(M_BENCH); menu_sel = 1; }
        } else menu_open = 0;
    }
}

static void new_day(void)
{
    day++;
    gen_day();
}

static void update_hub(float dt, u32 pad, u32 prev)
{
    if (msg_time > 0) msg_time -= dt;
    if (menu_open) {
        if (PRESSED(PAD_UP))   { menu_sel = (menu_sel + menu_n - 1) % menu_n; audio_play(SFX_TOOL); }
        if (PRESSED(PAD_DOWN)) { menu_sel = (menu_sel + 1) % menu_n; audio_play(SFX_TOOL); }
        if (PRESSED(PAD_CROSS)) menu_confirm();
        if (PRESSED(PAD_CIRCLE)) menu_open = 0;
        return;
    }
    move_player(dt, pad);

    int n = find_interact();
    prompt[0] = 0;
    if (n >= 0) {
        int k = lay->furn[n].kind;
        snprintf(prompt, sizeof(prompt), "X: %s",
                 k == FU_PC ? "COMPUTADOR (CASAS A VENDA)" :
                 k == FU_PHONE ? "TELEFONE (SERVICOS)" :
                 k == FU_BENCH ? "BANCADA (MELHORIAS)" : "DORMIR (PROXIMO DIA)");
        if (PRESSED(PAD_CROSS)) {
            if (k == FU_PC) { build_menu(M_PC); audio_play(SFX_TOOL); }
            else if (k == FU_PHONE) { build_menu(M_PHONE); audio_play(SFX_TOOL); }
            else if (k == FU_BENCH) { build_menu(M_BENCH); audio_play(SFX_TOOL); }
            else { new_day(); audio_play(SFX_START);
                   snprintf(msg, sizeof(msg), "DIA %d - NOVAS CASAS E SERVICOS", day); msg_time = 3.0f; }
        }
    }
}

static void new_game(void)
{
    cash = 6000; day = 1; houses_sold = jobs_done = total_profit = 0;
    pro_tools = discount = 0; has_owned = 0; tool = 0; paint_sel = 0; paused = 0;
    init_hub(); gen_day();
    enter_hub();
    say("BEM-VINDO! USE O COMPUTADOR PARA COMPRAR UMA CASA", 5.0f);
}

/* ====================== Desenho: base ====================== */

#define RGB(r, g, b) GS_SETREG_RGBAQ((r), (g), (b), 0x80, 0x00)
#define RGBA(r, g, b, a) GS_SETREG_RGBAQ((r), (g), (b), (a), 0x00)
#define R(x, y, w, h, r, g, b) rect(gs, (x), (y), (w), (h), RGB(r, g, b))
#define CW(scale) (16.0f * (scale) * 0.95f)   /* largura de caractere usada no layout */
#define FONT_K 0.667f                          /* a fonte real do gsKit e ~1.5x mais larga */

static GSFONTM *font;

static void rect(GSGLOBAL *gs, float x, float y, float w, float h, u64 color)
{
    /* cor opaca: sem blend (mais seguro); so sombras usam transparencia */
    gs->PrimAlphaEnable = (((color >> 24) & 0xff) != 0x80) ? GS_SETTING_ON : GS_SETTING_OFF;
    gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, color);
}

static void text(GSGLOBAL *gs, float x, float y, float scale, u64 color, const char *s)
{
    gs->PrimAlphaEnable = GS_SETTING_ON;   /* o texto precisa de transparencia */
    gsKit_fontm_print_scaled(gs, font, x, y, 3, scale * FONT_K, color, s);
}

static void text_c(GSGLOBAL *gs, float y, float scale, u64 color, const char *s)
{
    text(gs, (gs->Width - (float)strlen(s) * CW(scale)) / 2.0f, y, scale, color, s);
}

/* ====================== Motor 3D (software + gsKit) ====================== */
/* Unidade do mundo: 1.0 = 1 tile (~1,5 m). x e z no plano do chao, y para cima. */

#define WALL_H   1.9f
#define EYE_H    1.12f
#define NEAR_Z   0.10f
#define FAR_Z    70.0f
#define FOV_DEG  72.0f
#define FOG_NEAR 9.0f
#define FOG_FAR  26.0f
#define MAX_POLY 12
#define GUARD_PX 1100.0f   /* margem fora da tela: o GS so aceita coordenadas limitadas */

typedef struct { float x, y, z, u, v; } v3;

static float cam_x, cam_y, cam_z;
static float cs_y, sn_y, cs_p, sn_p, proj_f, scr_cx, scr_cy, guard_k;
#define FOG_R 0x16
#define FOG_G 0x18
#define FOG_B 0x24

static const u8 *paint_col(const house_t *h, int room) { return paint_pal[h->paint_idx[room] % N_PAINT]; }

static void cam_setup(GSGLOBAL *gs)
{
    cam_x = pl.x; cam_z = pl.y; cam_y = EYE_H;
    cs_y = cosf(yaw); sn_y = sinf(yaw); cs_p = cosf(pitch); sn_p = sinf(pitch);
    proj_f = (gs->Width * 0.5f) / tanf(FOV_DEG * 0.5f * 3.14159265f / 180.0f);
    scr_cx = gs->Width * 0.5f; scr_cy = gs->Height * 0.5f;
    guard_k = GUARD_PX / proj_f;
}

static v3 to_cam(float wx, float wy, float wz)
{
    float dx = wx - cam_x, dy = wy - cam_y, dz = wz - cam_z;
    float a = dx * cs_y + dz * sn_y;          /* para a direita */
    float b = dx * sn_y - dz * cs_y;          /* para a frente (horizontal) */
    v3 r;
    r.u = r.v = 0.0f;
    r.x = a;
    r.z = b * cs_p + dy * sn_p;
    r.y = -b * sn_p + dy * cs_p;
    return r;
}

static float plane_dist(const v3 *p, int plane)
{
    switch (plane) {
    case 0:  return p->z - NEAR_Z;
    case 1:  return guard_k * p->z + p->x;
    case 2:  return guard_k * p->z - p->x;
    case 3:  return guard_k * p->z + p->y;
    default: return guard_k * p->z - p->y;
    }
}

static int clip_plane(const v3 *in, int n, v3 *out, int plane)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const v3 *a = &in[i], *b = &in[(i + 1) % n];
        float da = plane_dist(a, plane), db = plane_dist(b, plane);
        if (da >= 0) out[m++] = *a;
        if ((da >= 0) != (db >= 0)) {
            float t = da / (da - db);
            out[m].x = a->x + (b->x - a->x) * t;
            out[m].y = a->y + (b->y - a->y) * t;
            out[m].z = a->z + (b->z - a->z) * t;
            out[m].u = a->u + (b->u - a->u) * t;
            out[m].v = a->v + (b->v - a->v) * t;
            m++;
        }
    }
    return m;
}

static unsigned tri_count = 0;

/* ---------- texturas geradas por codigo (64x64, 32 bits) ---------- */
#define TEXSZ 64
enum { TX_WOOD, TX_TILE, TX_CARPET, TX_WALL, N_TEX };
static GSTEXTURE tex_t[N_TEX];
static int tex_ok = 0;
static GSTEXTURE *cur_tex = NULL;

static unsigned tx_hash(int x, int y, int k)
{
    unsigned h = (unsigned)(x * 374761393 + y * 668265263 + k * 2147483647);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static int clampi(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

static u32 tx_pixel(int kind, int x, int y)
{
    int r, g, b, n = (int)(tx_hash(x, y, kind) & 15) - 8;
    if (kind == TX_WOOD) {
        int plank = y / 16, py = y % 16;
        int joint = (plank * 23) % 64;
        int px = (x + joint) % 64;
        int vr = (int)(tx_hash(plank, (x + joint) / 32, 7) % 30) - 15;
        float grain = sinf((float)x * 0.35f + plank * 4.0f + sinf((float)y * 0.5f) * 1.5f) * 7.0f;
        r = 0xc4 + vr + (int)grain + n / 2; g = 0x8e + vr + (int)grain + n / 2; b = 0x58 + vr / 2 + n / 3;
        if (py == 0)  { r -= 70; g -= 60; b -= 40; }
        if (py == 15) { r += 12; g += 10; b += 8; }
        if (px == 0 || px == 63) { r -= 55; g -= 48; b -= 32; }
    } else if (kind == TX_TILE) {
        int tx = x % 32, ty = y % 32;
        int chk = ((x / 32) + (y / 32)) & 1;
        r = chk ? 0xdc : 0xf0; g = chk ? 0xe6 : 0xf4; b = chk ? 0xea : 0xf6;
        r += n / 2; g += n / 2; b += n / 2;
        if (tx < 2 || ty < 2) { r = 0x98; g = 0xa2; b = 0xa8; }
        else if (tx == 2 || ty == 2) { r -= 18; g -= 18; b -= 18; }
    } else if (kind == TX_CARPET) {
        int coarse = (int)(tx_hash(x / 2, y / 2, 3) & 15) - 8;
        r = g = b = 0xd2 + n + coarse;
    } else {
        int sp = (tx_hash(x / 3, y / 3, 5) & 7) - 4;
        r = g = b = 0xf0 + n / 3 + sp;
        if ((tx_hash(x, y, 11) & 63) == 0) { r -= 24; g -= 24; b -= 24; }
    }
    return (u32)clampi(r) | ((u32)clampi(g) << 8) | ((u32)clampi(b) << 16) | (0x80u << 24);
}

static void tex_init(GSGLOBAL *gs)
{
    tex_ok = 0;
    for (int k = 0; k < N_TEX; k++) {
        GSTEXTURE *t = &tex_t[k];
        memset(t, 0, sizeof(*t));
        t->Width = TEXSZ; t->Height = TEXSZ; t->PSM = GS_PSM_CT32;
        t->Mem = (u32 *)memalign(128, gsKit_texture_size_ee(TEXSZ, TEXSZ, GS_PSM_CT32));
        if (!t->Mem) return;
        u32 *px = (u32 *)t->Mem;
        for (int y = 0; y < TEXSZ; y++)
            for (int x = 0; x < TEXSZ; x++) px[y * TEXSZ + x] = tx_pixel(k, x, y);
        t->Filter = GS_FILTER_LINEAR;
        t->Vram = gsKit_vram_alloc(gs, gsKit_texture_size(TEXSZ, TEXSZ, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
        if (t->Vram == GSKIT_ALLOC_ERROR) return;
        gsKit_texture_upload(gs, t);
    }
    tex_ok = 1;
}

static void emit_poly(GSGLOBAL *gs, const v3 *p, int n, float cr, float cg, float cb)
{
    float sx[MAX_POLY], sy[MAX_POLY];
    int iz[MAX_POLY];
    u64 col[MAX_POLY];
    const float inv_near = 1.0f / NEAR_Z, inv_far = 1.0f / FAR_Z;

    for (int i = 0; i < n; i++) {
        float z = p[i].z;
        float inv = 1.0f / z;
        sx[i] = scr_cx + proj_f * p[i].x * inv;
        sy[i] = scr_cy - proj_f * p[i].y * inv;
        float zz = (inv - inv_far) / (inv_near - inv_far);
        if (zz < 0.0f) zz = 0.0f;
        if (zz > 1.0f) zz = 1.0f;
        iz[i] = 1 + (int)(zz * 16000000.0f);
        float f = (z - FOG_NEAR) / (FOG_FAR - FOG_NEAR);
        if (f < 0.0f) f = 0.0f;
        if (f > 1.0f) f = 1.0f;
        float r = cr * (1.0f - f) + FOG_R * f;
        float g = cg * (1.0f - f) + FOG_G * f;
        float b = cb * (1.0f - f) + FOG_B * f;
        if (cur_tex) { r *= 0.5f; g *= 0.5f; b *= 0.5f; }       /* textura: 0x80 = cor original */
        col[i] = GS_SETREG_RGBAQ((int)(r > 255 ? 255 : r), (int)(g > 255 ? 255 : g), (int)(b > 255 ? 255 : b), 0x80, 0x00);
    }
    if (cur_tex) {
        for (int i = 1; i + 1 < n; i++) {
            gsKit_prim_triangle_goraud_texture_3d(gs, cur_tex,
                sx[0], sy[0], iz[0], p[0].u, p[0].v,
                sx[i], sy[i], iz[i], p[i].u, p[i].v,
                sx[i + 1], sy[i + 1], iz[i + 1], p[i + 1].u, p[i + 1].v,
                col[0], col[i], col[i + 1]);
            tri_count++;
        }
        return;
    }
    for (int i = 1; i + 1 < n; i++) {
        gsKit_prim_triangle_gouraud_3d(gs, sx[0], sy[0], iz[0],
                                           sx[i], sy[i], iz[i],
                                           sx[i + 1], sy[i + 1], iz[i + 1],
                                           col[0], col[i], col[i + 1]);
        tri_count++;
    }
}

/* Desenha um poligono (3 ou 4 vertices) dado em coordenadas do mundo. */
static void draw_poly(GSGLOBAL *gs, const v3 *w, int n, float r, float g, float b, float lit)
{
    v3 buf[2][MAX_POLY];
    int outcnt[5] = { 0, 0, 0, 0, 0 };
    int any = 0;

    for (int i = 0; i < n; i++) {
        buf[0][i] = to_cam(w[i].x, w[i].y, w[i].z);
        buf[0][i].u = w[i].u; buf[0][i].v = w[i].v;
        for (int pl_i = 0; pl_i < 5; pl_i++)
            if (plane_dist(&buf[0][i], pl_i) < 0) outcnt[pl_i]++;
    }
    for (int pl_i = 0; pl_i < 5; pl_i++) {
        if (outcnt[pl_i] == n) return;       /* totalmente fora */
        if (outcnt[pl_i]) any = 1;
    }
    int cur_b = 0, m = n;
    if (any) {
        for (int pl_i = 0; pl_i < 5 && m >= 3; pl_i++) {
            if (!outcnt[pl_i]) continue;
            m = clip_plane(buf[cur_b], m, buf[cur_b ^ 1], pl_i);
            cur_b ^= 1;
        }
        if (m < 3) return;
    }
    emit_poly(gs, buf[cur_b], m, r * lit, g * lit, b * lit);
}

/* quad horizontal em y (x0,z0)-(x1,z1) */
static void floor_quad(GSGLOBAL *gs, float x0, float z0, float x1, float z1, float y,
                       float r, float g, float b, float lit)
{
    v3 p[4] = { { x0, y, z0 }, { x1, y, z0 }, { x1, y, z1 }, { x0, y, z1 } };
    draw_poly(gs, p, 4, r, g, b, lit);
}

/* quad vertical entre (x0,z0) e (x1,z1), de y0 a y1 */
static void wall_quad(GSGLOBAL *gs, float x0, float z0, float x1, float z1, float y0, float y1,
                      float r, float g, float b, float lit)
{
    v3 p[4] = { { x0, y0, z0 }, { x1, y0, z1 }, { x1, y1, z1 }, { x0, y1, z0 } };
    draw_poly(gs, p, 4, r, g, b, lit);
}

#define UV0 0.5f
#define UV1 63.5f
/* piso texturado de um tile; flip gira a textura para nao repetir igual */
static void floor_quad_tex(GSGLOBAL *gs, int tex, float x0, float z0, float x1, float z1, float y,
                           float r, float g, float b, float lit, int flip)
{
    v3 p[4] = { { x0, y, z0, UV0, UV0 }, { x1, y, z0, UV1, UV0 }, { x1, y, z1, UV1, UV1 }, { x0, y, z1, UV0, UV1 } };
    if (flip & 1) for (int i = 0; i < 4; i++) { float t = p[i].u; p[i].u = p[i].v; p[i].v = t; }
    if (flip & 2) for (int i = 0; i < 4; i++) p[i].u = (UV0 + UV1) - p[i].u;
    cur_tex = &tex_t[tex];
    draw_poly(gs, p, 4, r, g, b, lit);
    cur_tex = NULL;
}

static void wall_quad_tex(GSGLOBAL *gs, int tex, float x0, float z0, float x1, float z1, float y0, float y1,
                          float r, float g, float b, float lit)
{
    v3 p[4] = { { x0, y0, z0, UV0, UV1 }, { x1, y0, z1, UV1, UV1 }, { x1, y1, z1, UV1, UV0 }, { x0, y1, z0, UV0, UV0 } };
    cur_tex = &tex_t[tex];
    draw_poly(gs, p, 4, r, g, b, lit);
    cur_tex = NULL;
}

/* caixa: so desenha as faces voltadas para a camera */
static void box3(GSGLOBAL *gs, float x0, float y0, float z0, float x1, float y1, float z1,
                 int r, int g, int b)
{
    if (cam_y > y1) floor_quad(gs, x0, z0, x1, z1, y1, r, g, b, 1.00f);
    if (cam_y < y0) floor_quad(gs, x0, z0, x1, z1, y0, r, g, b, 0.55f);
    if (cam_x > x1) wall_quad(gs, x1, z0, x1, z1, y0, y1, r, g, b, 0.82f);
    if (cam_x < x0) wall_quad(gs, x0, z0, x0, z1, y0, y1, r, g, b, 0.64f);
    if (cam_z > z1) wall_quad(gs, x0, z1, x1, z1, y0, y1, r, g, b, 0.90f);
    if (cam_z < z0) wall_quad(gs, x0, z0, x1, z0, y0, y1, r, g, b, 0.72f);
}

/* ---- pisos (texturas por padrao de cor) ---- */
static int hash2(int a, int b) { return ((a * 73856093) ^ (b * 19349663)) & 0x7fffffff; }

static void floor_tile(GSGLOBAL *gs, int c, int r, int room, const house_t *h)
{
    float x = (float)c, z = (float)r;
    float dx = x + 0.5f - cam_x, dz = z + 0.5f - cam_z;
    float d2 = dx * dx + dz * dz;
    int near_ = d2 < 49.0f;
    int clean = (room >= 0) ? h->painted[room] : 1;
    int type = (room >= 0) ? lay->rooms[room].floor : F_WOOD;
    int hv = hash2(c, r) % 3;

    if (room < 0) { floor_quad(gs, x, z, x + 1, z + 1, 0, 0xb0, 0x84, 0x56, 0.95f); return; }

    if (tex_ok) {
        int fl = (hv + (c & 1)) & 3;
        if (type == F_WOOD) {
            if (clean) floor_quad_tex(gs, TX_WOOD, x, z, x + 1, z + 1, 0, 255, 255, 255, 0.95f, fl & 2);
            else       floor_quad_tex(gs, TX_WOOD, x, z, x + 1, z + 1, 0, 150, 138, 128, 0.95f, fl & 2);
        } else if (type == F_TILE) {
            if (clean) floor_quad_tex(gs, TX_TILE, x, z, x + 1, z + 1, 0, 255, 255, 255, 0.95f, 0);
            else       floor_quad_tex(gs, TX_TILE, x, z, x + 1, z + 1, 0, 140, 150, 136, 0.95f, 0);
        } else {
            const u8 *pc = paint_col(h, room);
            if (clean) floor_quad_tex(gs, TX_CARPET, x, z, x + 1, z + 1, 0, pc[0], pc[1], pc[2], 0.95f, fl);
            else       floor_quad_tex(gs, TX_CARPET, x, z, x + 1, z + 1, 0, 120, 112, 108, 0.95f, fl);
        }
        return;
    }

    if (type == F_WOOD) {
        float br = clean ? 0xc4 : 0x7a, bg = clean ? 0x8e : 0x62, bb = clean ? 0x58 : 0x4a;
        if (near_) {
            for (int s = 0; s < 2; s++) {
                float v = 1.0f + (((hv + s) % 3) - 1) * 0.08f;
                floor_quad(gs, x, z + s * 0.5f, x + 1, z + s * 0.5f + 0.5f, 0, br * v, bg * v, bb * v, 0.95f);
            }
        } else floor_quad(gs, x, z, x + 1, z + 1, 0, br, bg, bb, 0.95f);
    } else if (type == F_TILE) {
        float ar = clean ? 0xe6 : 0x8a, ag = clean ? 0xee : 0x94, ab = clean ? 0xf2 : 0x8c;
        float br = clean ? 0xc6 : 0x72, bg = clean ? 0xd2 : 0x7c, bb = clean ? 0xd8 : 0x74;
        if (near_) {
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    int chk = ((c * 2 + i) + (r * 2 + j)) & 1;
                    floor_quad(gs, x + i * 0.5f, z + j * 0.5f, x + i * 0.5f + 0.5f, z + j * 0.5f + 0.5f, 0,
                               chk ? br : ar, chk ? bg : ag, chk ? bb : ab, 0.95f);
                }
        } else floor_quad(gs, x, z, x + 1, z + 1, 0, (ar + br) / 2, (ag + bg) / 2, (ab + bb) / 2, 0.95f);
    } else {
        const u8 *pc = paint_col(h, room);
        float v = 1.0f + (hv - 1) * 0.05f;
        if (clean) floor_quad(gs, x, z, x + 1, z + 1, 0, pc[0] * 0.78f * v, pc[1] * 0.78f * v, pc[2] * 0.78f * v, 0.95f);
        else       floor_quad(gs, x, z, x + 1, z + 1, 0, 0x6a * v, 0x60 * v, 0x5c * v, 0.95f);
    }
}

/* ---- moveis ---- */
static void part(GSGLOBAL *gs, const furn_t *f, float fx0, float fz0, float fx1, float fz1,
                 float y0, float y1, int r, int g, int b)
{
    box3(gs, f->c + fx0 * f->w, y0, f->r + fz0 * f->h, f->c + fx1 * f->w, y1, f->r + fz1 * f->h, r, g, b);
}

static void draw_furn3d(GSGLOBAL *gs, const furn_t *f)
{
    switch (f->kind) {
    case FU_BED: case FU_MYBED:
        part(gs, f, 0, 0, 1, 1, 0, .35f, 0x6a, 0x44, 0x28);
        part(gs, f, .04f, .04f, .96f, .96f, .35f, .55f, 0xf2, 0xf0, 0xe8);
        if (f->kind == FU_MYBED) part(gs, f, .04f, .38f, .96f, .96f, .55f, .62f, 0x2a, 0x9a, 0x7a);
        else                     part(gs, f, .04f, .38f, .96f, .96f, .55f, .62f, 0x4a, 0x78, 0xc0);
        part(gs, f, .15f, .06f, .85f, .30f, .55f, .70f, 0xff, 0xff, 0xff);
        part(gs, f, 0, 0, 1, .05f, 0, 1.0f, 0x5a, 0x38, 0x20);
        break;
    case FU_SOFA:
        part(gs, f, 0, 0, 1, 1, 0, .40f, 0x8a, 0x3a, 0x4a);
        part(gs, f, 0, .72f, 1, 1, .40f, 1.0f, 0x6c, 0x2a, 0x38);
        part(gs, f, 0, 0, .10f, .72f, .40f, .65f, 0x74, 0x2e, 0x3c);
        part(gs, f, .90f, 0, 1, .72f, .40f, .65f, 0x74, 0x2e, 0x3c);
        part(gs, f, .10f, .05f, .90f, .70f, .40f, .50f, 0x9a, 0x46, 0x56);
        break;
    case FU_TV:
        part(gs, f, 0, .35f, 1, 1, 0, .45f, 0x3a, 0x2c, 0x20);
        part(gs, f, .12f, .50f, .88f, .62f, .45f, 1.15f, 0x14, 0x16, 0x1e);
        part(gs, f, .15f, .62f, .85f, .64f, .50f, 1.10f, 0x3a, 0x7a, 0xc8);
        break;
    case FU_TABLE:
        part(gs, f, 0, 0, 1, 1, .70f, .78f, 0xb8, 0x82, 0x4c);
        part(gs, f, .04f, .04f, .12f, .12f, 0, .70f, 0x8a, 0x5e, 0x3a);
        part(gs, f, .88f, .04f, .96f, .12f, 0, .70f, 0x8a, 0x5e, 0x3a);
        part(gs, f, .04f, .88f, .12f, .96f, 0, .70f, 0x8a, 0x5e, 0x3a);
        part(gs, f, .88f, .88f, .96f, .96f, 0, .70f, 0x8a, 0x5e, 0x3a);
        part(gs, f, .42f, .42f, .58f, .58f, .78f, .81f, 0xf4, 0xf4, 0xf0);
        break;
    case FU_STOVE:
        part(gs, f, 0, 0, 1, 1, 0, .85f, 0x9a, 0x9e, 0xa6);
        part(gs, f, .12f, .12f, .40f, .40f, .85f, .88f, 0x2a, 0x2a, 0x30);
        part(gs, f, .60f, .12f, .88f, .40f, .85f, .88f, 0x2a, 0x2a, 0x30);
        part(gs, f, .12f, .60f, .40f, .88f, .85f, .88f, 0x2a, 0x2a, 0x30);
        part(gs, f, .60f, .60f, .88f, .88f, .85f, .88f, 0x2a, 0x2a, 0x30);
        break;
    case FU_FRIDGE:
        part(gs, f, .04f, .04f, .96f, .96f, 0, 1.55f, 0xe8, 0xec, 0xf0);
        part(gs, f, .80f, .96f, .88f, 1.03f, .20f, .70f, 0x60, 0x64, 0x70);
        part(gs, f, .80f, .96f, .88f, 1.03f, 1.0f, 1.4f, 0x60, 0x64, 0x70);
        break;
    case FU_SINK:
        part(gs, f, 0, 0, 1, 1, 0, .80f, 0xd8, 0xdc, 0xe0);
        part(gs, f, 0, 0, 1, 1, .80f, .86f, 0xe8, 0xe8, 0xec);
        part(gs, f, .20f, .20f, .80f, .80f, .86f, .88f, 0x7a, 0xa8, 0xc8);
        part(gs, f, .45f, .05f, .55f, .15f, .88f, 1.0f, 0x60, 0x60, 0x68);
        break;
    case FU_TOILET:
        part(gs, f, .25f, .35f, .75f, .95f, 0, .40f, 0xf8, 0xf8, 0xfc);
        part(gs, f, .25f, .05f, .75f, .35f, 0, .80f, 0xf0, 0xf0, 0xf4);
        part(gs, f, .28f, .38f, .72f, .92f, .40f, .44f, 0xc8, 0xd8, 0xe8);
        break;
    case FU_TUB:
        part(gs, f, 0, 0, 1, 1, 0, .55f, 0xf4, 0xf4, 0xf8);
        part(gs, f, .08f, .12f, .92f, .88f, .55f, .58f, 0x80, 0xc0, 0xe8);
        break;
    case FU_WARDROBE:
        part(gs, f, 0, 0, 1, 1, 0, 1.7f, 0x7a, 0x52, 0x32);
        part(gs, f, .04f, 1.0f, .96f, 1.03f, .05f, 1.65f, 0x92, 0x66, 0x40);
        part(gs, f, .49f, 1.03f, .51f, 1.05f, .05f, 1.65f, 0x2a, 0x1a, 0x0c);
        break;
    case FU_DESK: case FU_PC:
        part(gs, f, 0, .15f, 1, 1, .70f, .76f, 0x9a, 0x6a, 0x3a);
        part(gs, f, .03f, .20f, .10f, .95f, 0, .70f, 0x7a, 0x52, 0x32);
        part(gs, f, .90f, .20f, .97f, .95f, 0, .70f, 0x7a, 0x52, 0x32);
        part(gs, f, .30f, .30f, .70f, .42f, .76f, 1.10f, 0x20, 0x24, 0x30);
        if (f->kind == FU_PC) part(gs, f, .33f, .42f, .67f, .44f, .80f, 1.06f, 0x50, 0xf0, 0xff);
        else                  part(gs, f, .33f, .42f, .67f, .44f, .80f, 1.06f, 0x3a, 0x7a, 0xc8);
        part(gs, f, .30f, .65f, .70f, .85f, .76f, .79f, 0xd8, 0xd8, 0xd8);
        break;
    case FU_PLANT:
        part(gs, f, .30f, .30f, .70f, .70f, 0, .30f, 0xa0, 0x5a, 0x38);
        part(gs, f, .15f, .15f, .85f, .85f, .30f, .90f, 0x2a, 0x7a, 0x3a);
        part(gs, f, .30f, .30f, .70f, .70f, .90f, 1.10f, 0x3a, 0x9a, 0x4a);
        break;
    case FU_PHONE:
        part(gs, f, .15f, .15f, .85f, .85f, 0, .70f, 0x8a, 0x5e, 0x3a);
        part(gs, f, .30f, .30f, .70f, .70f, .70f, .76f, 0x20, 0x20, 0x28);
        part(gs, f, .42f, .35f, .58f, .50f, .76f, .79f, 0x40, 0xe0, 0x70);
        break;
    case FU_BENCH:
        part(gs, f, .02f, .15f, .98f, .85f, 0, .80f, 0x5a, 0x40, 0x2a);
        part(gs, f, 0, .10f, 1, .90f, .80f, .90f, 0x7a, 0x58, 0x38);
        part(gs, f, .10f, .25f, .28f, .75f, .90f, 1.10f, 0xc0, 0x30, 0x28);
        part(gs, f, .15f, .45f, .23f, .55f, 1.10f, 1.16f, 0xf0, 0xc8, 0x30);
        part(gs, f, .70f, .30f, .85f, .70f, .90f, 1.05f, 0x7a, 0x80, 0x88);
        break;
    }
}

/* ---- tarefas ---- */
static int find_target(int type);

static void draw_task3d(GSGLOBAL *gs, const task_t *t, int is_target)
{
    float x = t->x, z = t->y;
    if (t->type == T_TRASH) {
        box3(gs, x - .18f, 0, z - .15f, x + .18f, .38f, z + .15f, 0x2a, 0x2a, 0x30);
        box3(gs, x - .05f, .38f, z - .05f, x + .05f, .46f, z + .05f, 0x2a, 0x2a, 0x30);
        box3(gs, x + .25f, 0, z + .05f, x + .38f, .10f, z + .18f, 0xe8, 0xe4, 0xd0);
        box3(gs, x - .40f, 0, z + .10f, x - .30f, .14f, z + .20f, 0xc0, 0x40, 0x40);
    } else if (t->type == T_STAIN) {
        floor_quad(gs, x - .42f, z - .30f, x + .42f, z + .30f, .02f, 0x4a, 0x40, 0x22, 0.9f);
        floor_quad(gs, x - .28f, z - .44f, x + .12f, z - .28f, .03f, 0x4a, 0x40, 0x22, 0.9f);
        floor_quad(gs, x - .20f, z - .15f, x + .26f, z + .18f, .04f, 0x36, 0x2e, 0x18, 0.9f);
        floor_quad(gs, x - .38f, z - .05f, x - .26f, z + .07f, .05f, 0x4a, 0x6a, 0x2a, 0.9f);
    } else if (t->type == T_LEAK) {
        floor_quad(gs, x - .40f, z - .32f, x + .40f, z + .32f, .02f, 0x30, 0x70, 0xc0, 0.9f);
        floor_quad(gs, x - .22f, z - .18f, x + .20f, z + .16f, .03f, 0x50, 0x98, 0xe0, 0.9f);
        box3(gs, x - .05f, 0, z - .30f, x + .05f, .80f, z - .20f, 0x80, 0x84, 0x8c);
        box3(gs, x - .05f, .70f, z - .30f, x + .22f, .80f, z - .20f, 0x80, 0x84, 0x8c);
        box3(gs, x + .17f, .45f, z - .27f, x + .21f, .70f, z - .23f, 0x40, 0x90, 0xf0);
        box3(gs, x - .08f, .28f, z - .33f, x + .08f, .36f, z - .17f, 0xb0, 0x40, 0x30);
    } else if (t->type == T_HOLE) {
        box3(gs, x - .35f, 0, z - .06f, x + .35f, .95f, z + .06f, 0xc8, 0xc4, 0xb8);
        box3(gs, x - .14f, .30f, z - .08f, x + .14f, .62f, z + .08f, 0x1c, 0x18, 0x14);
        box3(gs, x - .10f, 0, z + .08f, x + .20f, .10f, z + .26f, 0xe0, 0xdc, 0xd0);
        box3(gs, x + .24f, 0, z + .10f, x + .36f, .06f, z + .22f, 0xb8, 0xb0, 0xa0);
    } else if (t->type == T_WINDOW) {
        box3(gs, x - .34f, 0, z - .05f, x + .34f, .08f, z + .05f, 0x6a, 0x48, 0x28);
        box3(gs, x - .34f, .08f, z - .05f, x - .27f, .95f, z + .05f, 0x6a, 0x48, 0x28);
        box3(gs, x + .27f, .08f, z - .05f, x + .34f, .95f, z + .05f, 0x6a, 0x48, 0x28);
        box3(gs, x - .34f, .95f, z - .05f, x + .34f, 1.02f, z + .05f, 0x6a, 0x48, 0x28);
        box3(gs, x - .27f, .08f, z - .02f, x + .27f, .95f, z + .02f, 0x78, 0x80, 0x78);
        box3(gs, x - .27f, .45f, z - .03f, x + .27f, .50f, z + .03f, 0x6a, 0x48, 0x28);
    } else if (t->type == T_MOLD) {
        floor_quad(gs, x - .40f, z - .30f, x + .38f, z + .34f, .02f, 0x20, 0x38, 0x1c, 0.9f);
        floor_quad(gs, x - .20f, z - .42f, x + .22f, z - .26f, .03f, 0x2c, 0x4c, 0x22, 0.9f);
        box3(gs, x - .22f, 0, z - .18f, x + .22f, .40f, z + .18f, 0x70, 0x62, 0x48);
        box3(gs, x - .22f, .40f, z - .18f, x + .22f, .46f, z + .18f, 0x3c, 0x6a, 0x2c);
        box3(gs, x - .10f, .46f, z - .08f, x + .10f, .52f, z + .08f, 0x58, 0x90, 0x40);
    } else if (t->type == T_WIRE) {
        box3(gs, x - .20f, .25f, z - .12f, x + .20f, .85f, z + .12f, 0x60, 0x66, 0x70);
        box3(gs, x - .14f, .35f, z + .12f, x + .14f, .75f, z + .15f, 0x20, 0x20, 0x24);
        box3(gs, x - .03f, 0, z - .03f, x + .03f, .25f, z + .03f, 0x50, 0x54, 0x5c);
        floor_quad(gs, x + .05f, z + .12f, x + .09f, z + .55f, .02f, 0xd0, 0x30, 0x30, 0.9f);
        floor_quad(gs, x - .05f, z + .12f, x - .01f, z + .48f, .02f, 0x30, 0x60, 0xd0, 0.9f);
        box3(gs, x + .12f, .55f, z + .15f, x + .20f, .63f, z + .22f, 0xff, 0xe0, 0x30);
    } else {
        box3(gs, x - .25f, .38f, z - .25f, x + .25f, .44f, z + .25f, 0x9a, 0x66, 0x36);
        box3(gs, x - .25f, 0, z - .25f, x - .19f, .38f, z - .19f, 0x7a, 0x4e, 0x28);
        box3(gs, x + .19f, 0, z - .25f, x + .25f, .38f, z - .19f, 0x7a, 0x4e, 0x28);
        box3(gs, x - .25f, .44f, z + .18f, x + .25f, .95f, z + .24f, 0x9a, 0x66, 0x36);
        box3(gs, x + .10f, 0, z + .26f, x + .50f, .06f, z + .32f, 0x7a, 0x4e, 0x28);
    }
    if (is_target) {
        float bob = ((frames / 8) % 2) ? 0.04f : 0.0f;
        box3(gs, x - .07f, 1.0f + bob, z - .07f, x + .07f, 1.14f + bob, z + .07f, 0xff, 0xe0, 0x40);
    }
}

/* tarefa mais proxima, na frente do jogador */
static int find_target(int type)
{
    int best = -1;
    float bestd = 1.7f * 1.7f;
    float fx = sinf(yaw), fz = -cosf(yaw);
    for (int i = 0; i < cur->n_tasks; i++) {
        const task_t *t = &cur->tasks[i];
        if (t->done || t->type != type) continue;
        float dx = t->x - pl.x, dz = t->y - pl.y, d2 = dx * dx + dz * dz;
        if (d2 >= bestd) continue;
        if (d2 > 0.25f) {                       /* fora de perto, precisa estar na mira */
            float inv = 1.0f / sqrtf(d2);
            if ((dx * fx + dz * fz) * inv < 0.70f) continue;
        }
        bestd = d2; best = i;
    }
    return best;
}

/* ---- mundo ---- */
static void draw_world(GSGLOBAL *gs, const house_t *h)
{
    gsKit_clear(gs, GS_SETREG_RGBAQ(FOG_R, FOG_G, FOG_B, 0x80, 0x00));
    gsKit_set_test(gs, GS_ZTEST_ON);
    cam_setup(gs);
    tri_count = 0;

    /* pisos */
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            if (lay->map[r][c] == '#') continue;
            float dx = c + 0.5f - cam_x, dz = r + 0.5f - cam_z;
            if (dx * dx + dz * dz > 30.0f * 30.0f) continue;
            floor_tile(gs, c, r, lay_room(lay, c, r), h);
        }

    /* tetos e lampadas */
    for (int i = 0; i < lay->n_rooms; i++) {
        const room_t *rm = &lay->rooms[i];
        int clean = h->painted[i];
        float x0 = (float)rm->c0, x1 = (float)(rm->c1 + 1), z0 = (float)rm->r0, z1 = (float)(rm->r1 + 1);
        floor_quad(gs, x0, z0, x1, z1, WALL_H, clean ? 0xec : 0xb8, clean ? 0xea : 0xb4, clean ? 0xe4 : 0xa8, 0.92f);
        float mx = (x0 + x1) * 0.5f, mz = (z0 + z1) * 0.5f;
        box3(gs, mx - .25f, WALL_H - .07f, mz - .25f, mx + .25f, WALL_H, mz + .25f, 0xff, 0xf4, 0xc8);
    }
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
            if (lay->map[r][c] != '#' && lay_room(lay, c, r) < 0)
                floor_quad(gs, (float)c, (float)r, c + 1.0f, r + 1.0f, WALL_H, 0xc8, 0xc4, 0xb8, 0.88f);

    /* paredes: so as faces voltadas para algum comodo */
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            if (lay->map[r][c] != '#') continue;
            float cdx = c + 0.5f - cam_x, cdz = r + 0.5f - cam_z;
            if (cdx * cdx + cdz * cdz > 34.0f * 34.0f) continue;
            for (int side = 0; side < 4; side++) {
                static const int dc[4] = { 0, 0, -1, 1 }, dr[4] = { -1, 1, 0, 0 };
                int nc = c + dc[side], nr = r + dr[side];
                if (nc < 0 || nr < 0 || nc >= COLS || nr >= ROWS || lay->map[nr][nc] == '#') continue;
                int room = lay_room(lay, nc, nr);
                float wr, wg, wb;
                if (room >= 0 && h->painted[room]) {
                    const u8 *pc = paint_col(h, room); wr = pc[0]; wg = pc[1]; wb = pc[2];
                } else { wr = 0xa8; wg = 0xa4; wb = 0x9a; }
                float x0, z0, x1, z1, lit;
                if (side == 0)      { x0 = c;     z0 = r;     x1 = c + 1; z1 = r;     lit = 0.72f; }   /* face norte (-z) */
                else if (side == 1) { x0 = c;     z0 = r + 1; x1 = c + 1; z1 = r + 1; lit = 0.92f; }   /* face sul (+z)   */
                else if (side == 2) { x0 = c;     z0 = r;     x1 = c;     z1 = r + 1; lit = 0.66f; }   /* face oeste (-x) */
                else                { x0 = c + 1; z0 = r;     x1 = c + 1; z1 = r + 1; lit = 0.84f; }   /* face leste (+x) */
                if (tex_ok) wall_quad_tex(gs, TX_WALL, x0, z0, x1, z1, 0.16f, WALL_H, wr, wg, wb, lit);
                else        wall_quad(gs, x0, z0, x1, z1, 0.16f, WALL_H, wr, wg, wb, lit);
                wall_quad(gs, x0, z0, x1, z1, 0.0f, 0.16f, wr * 0.55f, wg * 0.55f, wb * 0.55f, lit);   /* rodape */
                if (side == 1 && r == 0 && room >= 0 && (c % 4) == 2) {                               /* janela */
                    float o = 0.012f;
                    wall_quad(gs, c + .12f, r + 1 - o, c + .88f, r + 1 - o, .80f, 1.60f, 0xf0, 0xf0, 0xf4, 1.0f);
                    wall_quad(gs, c + .20f, r + 1 - 2 * o, c + .80f, r + 1 - 2 * o, .90f, 1.50f, 0x8a, 0xc8, 0xf0, 1.0f);
                }
            }
        }

    /* moveis */
    for (int i = 0; i < lay->n_furn; i++) {
        const furn_t *f = &lay->furn[i];
        v3 c = to_cam(f->c + f->w * 0.5f, 0.8f, f->r + f->h * 0.5f);
        if (c.z < -2.5f) continue;
        draw_furn3d(gs, f);
    }

    /* tarefas */
    int target = (state == ST_HOUSE && tool != T_PAINT) ? find_target(tool) : -1;
    for (int i = 0; i < h->n_tasks; i++) {
        const task_t *t = &h->tasks[i];
        if (t->done) continue;
        v3 c = to_cam(t->x, 0.4f, t->y);
        if (c.z < -1.0f) continue;
        draw_task3d(gs, t, i == target);
    }

    gsKit_set_test(gs, GS_ZTEST_OFF);   /* HUD e menus por cima de tudo */
}

/* ====================== Desenho: HUD, menus, titulo ====================== */

static void draw_hud(GSGLOBAL *gs)
{
    char buf[128];
    u64 white = RGB(0xe0, 0xe8, 0xff), gold = RGB(0xff, 0xe0, 0x70), grey = RGB(0xa0, 0xa8, 0xc0);

    rect(gs, 0, 0, gs->Width, MAP_Y, RGB(0x10, 0x12, 0x1a));
    snprintf(buf, sizeof(buf), "DIA %d   CAIXA $%d", day, cash);
    text(gs, 12, 6, 0.7f, RGB(0x80, 0xf0, 0x90), buf);

    if (state == ST_HOUSE && cur->mode == MODE_FLIP) {
        snprintf(buf, sizeof(buf), "VALOR ATUAL $%d   MERCADO $%d", house_value(cur), cur->market);
        text(gs, 260, 6, 0.6f, gold, buf);
        snprintf(buf, sizeof(buf), "%s %s  PAGOU $%d  GASTOU $%d  TAREFAS %d/%d",
                 layouts[cur->layout].name, cur->name, cur->price, cur->spent, tasks_done(cur), tasks_total(cur));
        text(gs, 12, 28, 0.55f, grey, buf);
    } else if (state == ST_HOUSE) {
        snprintf(buf, sizeof(buf), "%s %s  PAGA $%d", job_kind[cur->kind], cur->name, cur->reward);
        text(gs, 260, 6, 0.6f, gold, buf);
        snprintf(buf, sizeof(buf), "%s  TAREFAS %d/%d  MATERIAL POR CONTA DO CLIENTE",
                 layouts[cur->layout].name, tasks_done(cur), tasks_total(cur));
        text(gs, 12, 28, 0.55f, grey, buf);
    } else {
        snprintf(buf, sizeof(buf), "CASAS VENDIDAS %d   SERVICOS %d   LUCRO TOTAL $%d", houses_sold, jobs_done, total_profit);
        text(gs, 12, 28, 0.55f, grey, buf);
        snprintf(buf, sizeof(buf), "COR DA MODA: %s", paint_name[trend]);
        text(gs, 250, 6, 0.6f, gold, buf);
        if (has_owned) text(gs, 490, 6, 0.6f, gold, "CASA COMPRADA!");
        /* amostra da cor da moda */
        R(gs->Width - 30, 26, 18, 18, 0xff, 0xff, 0xff);
        R(gs->Width - 28, 28, 14, 14, paint_pal[trend][0], paint_pal[trend][1], paint_pal[trend][2]);
    }

    float fy = MAP_Y + ROWS * TILE;
    rect(gs, 0, fy, gs->Width, gs->Height - fy, RGB(0x10, 0x12, 0x1a));
    if (state == ST_HOUSE) {
        const u8 *tc = tool_color[tool];
        snprintf(buf, sizeof(buf), "USANDO: %s", tool_name[tool]);
        text(gs, 12, fy + 6, 0.7f, RGB(tc[0], tc[1], tc[2]), buf);
        if (tool == T_PAINT) {
            const u8 *pc = paint_pal[paint_sel];
            R(246, fy + 4, 22, 22, 0xff, 0xff, 0xff);
            R(248, fy + 6, 18, 18, pc[0], pc[1], pc[2]);
            snprintf(buf, sizeof(buf), "%s%s", paint_name[paint_sel], (paint_sel == trend) ? " *MODA*" : "");
            text(gs, 274, fy + 8, 0.55f, white, buf);
        } else {
            int left = 0;
            for (int i = 0; i < cur->n_tasks; i++) left += (!cur->tasks[i].done && cur->tasks[i].type == tool);
            snprintf(buf, sizeof(buf), "RESTAM %d  (%s)", left, tool_target[tool]);
            text(gs, 300, fy + 9, 0.5f, gold, buf);
        }
        for (int i = 0; i < N_TOOLS; i++) {            /* barra de ferramentas */
            const u8 *hc = tool_color[i];
            R(6, MAP_Y + 8 + i * 20, 18, 18, i == tool ? 0xff : 0x30, i == tool ? 0xff : 0x34, i == tool ? 0xff : 0x40);
            R(8, MAP_Y + 10 + i * 20, 14, 14, hc[0], hc[1], hc[2]);
        }
        int r = lay_room(lay, (int)pl.x, (int)pl.y);
        if (r >= 0) text(gs, 430, fy + 27, 0.55f, white, lay->rooms[r].name);
        text(gs, 12, fy + 28, 0.5f, grey, cur->mode == MODE_FLIP
             ? "X USAR  QUAD/L2 FERRAMENTA  L1/R1 COR  TRI VENDER  CIR SAIR"
             : "X USAR  QUAD/L2 FERRAMENTA  L1/R1 COR  CIR CANCELAR");
    } else {
        text(gs, 12, fy + 6, 0.7f, white, prompt);
        text(gs, 12, fy + 28, 0.5f, grey, "ANALOGICO ANDA E OLHA   X INTERAGIR");
    }

    if (!menu_open) {
        float cx = gs->Width / 2.0f, cy = gs->Height / 2.0f;
        R(cx - 9, cy - 1, 6, 2, 0xff, 0xff, 0xff); R(cx + 3, cy - 1, 6, 2, 0xff, 0xff, 0xff);
        R(cx - 1, cy - 9, 2, 6, 0xff, 0xff, 0xff); R(cx - 1, cy + 3, 2, 6, 0xff, 0xff, 0xff);
        if (work_progress > 0) {
            R(cx - 30, cy + 22, 60, 8, 0x10, 0x12, 0x1a);
            R(cx - 28, cy + 24, 56 * work_progress, 4, 0x60, 0xf0, 0x70);
        }
        if (state == ST_HOUSE) {                       /* ferramenta na mao */
            const u8 *tc = tool_color[tool];
            float hx = gs->Width - 120, hy = MAP_Y + ROWS * TILE - 70;
            R(hx + 20, hy + 20, 34, 60, 0x2a, 0x2a, 0x34);
            R(hx + 24, hy + 8, 26, 24, tc[0], tc[1], tc[2]);
            R(hx + 26, hy + 12, 22, 6, tc[0] / 2, tc[1] / 2, tc[2] / 2);
        }
    }

    if (msg_time > 0) {
        float w = (float)strlen(msg) * CW(0.65f) + 24;
        rect(gs, (gs->Width - w) / 2, MAP_Y + 140, w, 36, RGB(0x10, 0x12, 0x1a));
        text_c(gs, MAP_Y + 150, 0.65f, RGB(0xff, 0xff, 0xff), msg);
    }
}

static void draw_menu(GSGLOBAL *gs)
{
    float pw = 560, ph = 56 + menu_n * 26, px = (gs->Width - pw) / 2, py = MAP_Y + 20;
    rect(gs, px - 2, py - 2, pw + 4, ph + 4, RGB(0xb0, 0xd8, 0xff));
    rect(gs, px, py, pw, ph, RGB(0x12, 0x18, 0x2c));
    text(gs, px + 14, py + 8, 0.7f, RGB(0xff, 0xe0, 0x70),
         menu_kind == M_PC ? "CASAS A VENDA" : menu_kind == M_PHONE ? "SERVICOS DISPONIVEIS" : "BANCADA");
    for (int i = 0; i < menu_n; i++) {
        float iy = py + 36 + i * 26;
        if (i == menu_sel) rect(gs, px + 8, iy - 3, pw - 16, 24, RGB(0x2a, 0x48, 0x88));
        text(gs, px + 16, iy, 0.6f, i == menu_sel ? RGB(0xff, 0xff, 0xff) : RGB(0xa8, 0xb4, 0xd0), menu_item[i]);
    }
    text(gs, px + 14, py + ph - 20, 0.5f, RGB(0xa0, 0xa8, 0xc0), "CIMA/BAIXO ESCOLHER   X CONFIRMAR   CIRCULO VOLTAR");
}

static void draw_pause(GSGLOBAL *gs)
{
    float w = 300, h = 90, x = (gs->Width - w) / 2, y = MAP_Y + 110;
    rect(gs, x - 2, y - 2, w + 4, h + 4, RGB(0xb0, 0xd8, 0xff));
    rect(gs, x, y, w, h, RGB(0x12, 0x18, 0x2c));
    text_c(gs, y + 14, 1.0f, RGB(0xff, 0xe0, 0x70), "PAUSADO");
    text_c(gs, y + 56, 0.55f, RGB(0xe0, 0xe8, 0xff), "START CONTINUAR");
}

static void draw_title(GSGLOBAL *gs)
{
    float W = gs->Width;
    gsKit_clear(gs, RGB(0x10, 0x12, 0x2a));
    gsKit_set_test(gs, GS_ZTEST_OFF);
    /* ceu em faixas (por do sol) */
    for (int i = 0; i < 12; i++) {
        int rr = 0x1a + i * 18, gg = 0x2a + i * 9, bb = 0x5a + (i < 6 ? i * 6 : (11 - i) * 6);
        rect(gs, 0, i * 36, W, 37, RGB(rr > 255 ? 255 : rr, gg, bb));
    }
    R(W - 150, 190, 60, 60, 0xff, 0xe0, 0x90);
    R(W - 144, 184, 48, 6, 0xff, 0xe0, 0x90); R(W - 144, 250, 48, 6, 0xff, 0xe0, 0x90);
    /* skyline */
    static const int bw[8] = { 48, 36, 60, 40, 52, 34, 58, 44 }, bh[8] = { 90, 130, 70, 110, 140, 80, 100, 120 };
    float bx = 0;
    for (int i = 0; i < 8 && bx < W; i++) {
        R(bx, 340 - bh[i], bw[i], bh[i] + 110, 0x20, 0x24, 0x3a);
        for (int wy = 0; wy < bh[i] - 14; wy += 18)
            for (int wx = 8; wx < bw[i] - 8; wx += 14)
                if (((wx + wy + i) / 7) % 3) R(bx + wx, 340 - bh[i] + 10 + wy, 6, 8, 0xf0, 0xd0, 0x70);
        bx += bw[i] + 4;
    }
    R(0, 380, W, 80, 0x2a, 0x5a, 0x3a);
    /* casa */
    float hx = W / 2 - 80;
    R(hx, 300, 160, 90, 0xd8, 0xc4, 0xa0);
    for (int i = 0; i < 10; i++) R(hx - 12 + i * 4, 300 - i * 6 - 6, 184 - i * 8, 6, 0xa0, 0x40, 0x38);
    R(hx + 62, 336, 28, 54, 0x6a, 0x44, 0x28);
    R(hx + 80, 362, 4, 4, 0xe8, 0xc8, 0x50);
    R(hx + 14, 322, 32, 28, 0x8a, 0xc8, 0xf0); R(hx + 29, 322, 2, 28, 0xf0, 0xf0, 0xf4);
    R(hx + 114, 322, 32, 28, 0x8a, 0xc8, 0xf0); R(hx + 129, 322, 2, 28, 0xf0, 0xf0, 0xf4);
    /* placa */
    R(hx + 176, 340, 4, 52, 0x6a, 0x44, 0x28);
    R(hx + 150, 336, 56, 24, 0xf0, 0xf0, 0xe8);
    R(hx + 156, 342, 44, 6, 0xd8, 0x30, 0x30); R(hx + 156, 351, 30, 4, 0xa0, 0xa0, 0xa8);

    /* titulo */
    text_c(gs, 50 + 3, 1.6f, RGB(0x10, 0x12, 0x2a), "HOUSE FLIPPER");
    text_c(gs, 50, 1.6f, RGB(0xff, 0xe0, 0x70), "HOUSE FLIPPER");
    text_c(gs, 100, 0.8f, RGB(0xe0, 0xe8, 0xff), "EDICAO PLAYSTATION 2");
    if ((frames / 30) % 2 == 0) text_c(gs, 170, 0.9f, RGB(0xff, 0xff, 0xff), "APERTE START");
    text_c(gs, gs->Height - 40, 0.5f, RGB(0xc0, 0xc8, 0xe0), "COMPRE  LIMPE  CONSERTE  PINTE  VENDA");
}

/* ====================== main ====================== */

int main(void)
{
    SifInitRpc(0);

    /* configuracao padrao do gsKit (Z-buffer e double buffer ligados), igual aos exemplos oficiais */
    GSGLOBAL *gs = gsKit_init_global();
    gs->PrimAlphaEnable = GS_SETTING_ON;   /* texto e sombras */

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF,
                D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);

    font = gsKit_init_fontm();
    gsKit_fontm_upload(gs, font);
    tex_init(gs);
    font->Spacing = 0.95f;

    pad_setup();
    int audio_ok = (audio_init() == 0);
    if (!audio_ok) printf("jogo: seguindo sem audio\n");
    audio_play(SFX_START);

    const float dt = (gs->Mode == GS_MODE_PAL) ? (1.0f / 50.0f) : (1.0f / 60.0f);
    u32 prev_pad = 0;
    init_hub();

    while (1) {
        u32 pad = pad_read(), prev = prev_pad;
        frames++;

        if (state == ST_TITLE) {
            if (PRESSED(PAD_START) || PRESSED(PAD_CROSS)) {
                srand(frames * 2654435761u);
                new_game();
                audio_play(SFX_START);
            }
            draw_title(gs);
        } else {
            if (PRESSED(PAD_START)) paused = !paused;
            if (!paused) {
                if (state == ST_HUB) update_hub(dt, pad, prev);
                else                 update_house(dt, pad, prev);
            }
            draw_world(gs, cur);
            draw_hud(gs);
            if (state == ST_HUB && menu_open) draw_menu(gs);
            if (paused) draw_pause(gs);
        }
        prev_pad = pad;

        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }

    audio_shutdown();
    return 0;
}
