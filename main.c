/*
 * main.c - HOUSE FLIPPER para PS2 (PS2SDK + gsKit + audsrv).
 *
 * Voce tem uma casa-base (hub). Dela voce:
 *   - COMPUTADOR: ve casas a venda, compra uma, reforma e revende mais caro
 *   - TELEFONE:   pega servicos aleatorios de clientes (faxina, reparos, pintura)
 *   - BANCADA:    compra melhorias de ferramentas
 *   - CAMA:       dorme e passa para o proximo dia (novas casas e servicos)
 *
 * Controles:
 *   D-pad       andar            X        usar / confirmar (segurar para trabalhar)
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
    /* espera o controle ficar pronto, mas sem travar se nao houver controle */
    for (int i = 0; i < 2000000; i++) {
        state = padGetState(0, 0);
        if (state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1) break;
    }
    return 0;
}

static u32 pad_read(void)
{
    struct padButtonStatus status;
    int st = padGetState(0, 0);
    if (st != PAD_STATE_STABLE && st != PAD_STATE_FINDCTP1)
        return 0;
    if (padRead(0, 0, &status) == 0)
        return 0;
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

enum { T_TRASH = 0, T_STAIN, T_BROKEN, T_PAINT, N_TOOLS };
static const char *tool_name[N_TOOLS] = { "LUVA", "ESPONJA", "MARTELO", "ROLO DE TINTA" };
static const u8 tool_color[N_TOOLS][3] = {
    { 0xd0, 0xd0, 0xd0 }, { 0x60, 0xc0, 0xff }, { 0xff, 0x90, 0x40 }, { 0xff, 0x60, 0xa0 },
};
static const float task_hp[3] = { 20.0f, 60.0f, 80.0f };
static const int task_weight[3] = { 1, 2, 3 };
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
static const char *job_kind[4] = { "FAXINA", "REPAROS", "PINTURA", "REFORMA" };

static house_t hub_house, owned, active_job, lst[3], jobs[3];
static int has_owned = 0;

/* ====================== Estado global ====================== */

enum { ST_TITLE, ST_HUB, ST_HOUSE };
static int state = ST_TITLE;
static unsigned frames = 0;
static int paused = 0;

typedef struct { float x, y; } vec_t;
static vec_t pl;
static int face_x = 0, face_y = 1;
#define PSIZE 18.0f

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

static int cost_fix(void)   { return (cur->mode == MODE_JOB) ? 0 : (discount ? COST_FIX * 7 / 10 : COST_FIX); }
static int cost_paint(void) { return (cur->mode == MODE_JOB) ? 0 : (discount ? COST_PAINT * 7 / 10 : COST_PAINT); }

/* ====================== Geracao ====================== */

static int too_close(const house_t *h, float x, float y)
{
    for (int i = 0; i < h->n_tasks; i++) {
        float dx = h->tasks[i].x - x, dy = h->tasks[i].y - y;
        if (dx * dx + dy * dy < 40.0f * 40.0f) return 1;
    }
    return 0;
}

static void gen_tasks(house_t *h, const layout_t *L, int nt, int ns, int nb)
{
    int plan[3] = { nt, ns, nb };
    h->n_tasks = 0;
    for (int t = 0; t < 3; t++) {
        for (int k = 0; k < plan[t]; k++) {
            if (h->n_tasks >= MAX_TASKS) return;
            for (int tries = 0; tries < 120; tries++) {
                int c = 1 + rand() % (COLS - 2), r = 1 + rand() % (ROWS - 2);
                if (lay_solid(L, c, r) || lay_room(L, c, r) < 0) continue;
                float x = c * TILE + TILE / 2.0f, y = r * TILE + TILE / 2.0f;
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
    h->valid = 1; h->mode = MODE_FLIP; h->need_paint = 1;
    h->layout = rand() % 3;
    h->pal = rand() % 6;
    const layout_t *L = &layouts[h->layout];
    int d = rand() % 3;                                  /* nivel de sujeira */
    h->price = (L->base_price * (60 + rand() % 23) / 100) / 50 * 50;
    h->market = (h->price * (135 + rand() % 41) / 100) / 50 * 50;
    snprintf(h->name, sizeof(h->name), "%s", hoods[rand() % 6]);
    reset_paint(h);
    gen_tasks(h, L, 3 + L->size * 2 + d * 2 + rand() % 3,
                    2 + L->size + d + rand() % 2,
                    1 + L->size + rand() % 3);
}

static void gen_job(house_t *h)
{
    memset(h, 0, sizeof(*h));
    h->valid = 1; h->mode = MODE_JOB;
    h->layout = rand() % 3;
    h->pal = rand() % 6;
    h->kind = rand() % 4;
    const layout_t *L = &layouts[h->layout];
    int nt = 0, ns = 0, nb = 0;
    if (h->kind == 0 || h->kind == 3) { nt = 4 + L->size * 2 + rand() % 3; ns = 3 + L->size + rand() % 2; }
    if (h->kind == 1 || h->kind == 3) { nb = 2 + L->size + rand() % 2; }
    h->need_paint = (h->kind == 2 || h->kind == 3);
    reset_paint(h);
    gen_tasks(h, L, nt, ns, nb);
    int rw = 40 + rand() % 60 + (h->need_paint ? L->n_rooms * 110 : 0);
    for (int i = 0; i < h->n_tasks; i++)
        rw += (h->tasks[i].type == T_TRASH) ? 28 : (h->tasks[i].type == T_STAIN) ? 50 : 80;
    h->reward = rw / 10 * 10;
    snprintf(h->name, sizeof(h->name), "%s", clients[rand() % 6]);
}

static void gen_day(void)
{
    trend = rand() % N_PAINT;
    for (int i = 0; i < 3; i++) { gen_listing(&lst[i]); gen_job(&jobs[i]); }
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
    float x1 = x + PSIZE, y1 = y + PSIZE;
    return lay_solid(lay, (int)(x / TILE),  (int)(y / TILE)) ||
           lay_solid(lay, (int)(x1 / TILE), (int)(y / TILE)) ||
           lay_solid(lay, (int)(x / TILE),  (int)(y1 / TILE)) ||
           lay_solid(lay, (int)(x1 / TILE), (int)(y1 / TILE));
}

static void move_player(float dt, u32 pad)
{
    float sp = 120.0f * dt, dx = 0, dy = 0;
    if (pad & PAD_LEFT)  dx -= sp;
    if (pad & PAD_RIGHT) dx += sp;
    if (pad & PAD_UP)    dy -= sp;
    if (pad & PAD_DOWN)  dy += sp;
    if (dx != 0 && dy != 0) { dx *= 0.7071f; dy *= 0.7071f; }   /* diagonal na mesma velocidade */
    if (dx != 0 && !blocked(pl.x + dx, pl.y)) pl.x += dx;
    if (dy != 0 && !blocked(pl.x, pl.y + dy)) pl.y += dy;
    if (dx != 0 || dy != 0) { face_x = (dx > 0) - (dx < 0); face_y = (dy > 0) - (dy < 0); }
}

static void place_player(void)
{
    pl.x = lay->start_c * TILE + 7; pl.y = lay->start_r * TILE + 7;
    face_x = 0; face_y = 1;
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
        int r = lay_room(lay, (int)((pl.x + PSIZE / 2) / TILE), (int)((pl.y + PSIZE / 2) / TILE));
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
        int best = -1; float bestd = 40.0f * 40.0f;
        float cx = pl.x + PSIZE / 2, cy = pl.y + PSIZE / 2;
        for (int i = 0; i < cur->n_tasks; i++) {
            const task_t *t = &cur->tasks[i];
            if (t->done || t->type != tool) continue;
            float dx = t->x - cx, dy = t->y - cy, d = dx * dx + dy * dy;
            if (d < bestd) { bestd = d; best = i; }
        }
        if (best >= 0) {
            task_t *t = &cur->tasks[best];
            if (t->type == T_BROKEN && cash < cost_fix()) {
                if (msg_time <= 0) { say("SEM DINHEIRO PARA O CONSERTO", 1.5f); audio_play(SFX_DENY); }
                return;
            }
            t->hp -= rate * dt;
            work_progress = 1.0f - t->hp / task_hp[t->type];
            worked = 1;
            if (t->hp <= 0) {
                t->done = 1;
                if (t->type == T_BROKEN) { cash -= cost_fix(); cur->spent += cost_fix(); }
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
    float cx = pl.x + PSIZE / 2, cy = pl.y + PSIZE / 2;
    for (int i = 0; i < lay->n_furn; i++) {
        const furn_t *f = &lay->furn[i];
        if (f->kind < FU_PC) continue;
        float x0 = f->c * TILE, y0 = f->r * TILE, x1 = x0 + f->w * TILE, y1 = y0 + f->h * TILE;
        float dx = (cx < x0) ? x0 - cx : (cx > x1 ? cx - x1 : 0);
        float dy = (cy < y0) ? y0 - cy : (cy > y1 ? cy - y1 : 0);
        if (dx * dx + dy * dy < 22.0f * 22.0f) return i;
    }
    return -1;
}

static void build_menu(int kind)
{
    menu_kind = kind; menu_sel = 0; menu_open = 1;
    if (kind == M_PC) {
        for (int i = 0; i < 3; i++) {
            if (lst[i].valid)
                snprintf(menu_item[i], sizeof(menu_item[i]), "%s %s $%d VALE $%d",
                         layouts[lst[i].layout].name, lst[i].name, lst[i].price, lst[i].market);
            else
                snprintf(menu_item[i], sizeof(menu_item[i]), "(VENDIDA)");
        }
        snprintf(menu_item[3], sizeof(menu_item[3]), has_owned ? "IR PARA A CASA COMPRADA" : "(SEM CASA COMPRADA)");
        snprintf(menu_item[4], sizeof(menu_item[4]), "FECHAR");
        menu_n = 5;
    } else if (kind == M_PHONE) {
        for (int i = 0; i < 3; i++) {
            if (jobs[i].valid)
                snprintf(menu_item[i], sizeof(menu_item[i]), "%s %s %s PAGA $%d",
                         job_kind[jobs[i].kind], layouts[jobs[i].layout].name, jobs[i].name, jobs[i].reward);
            else
                snprintf(menu_item[i], sizeof(menu_item[i]), "(JA ATENDIDO)");
        }
        snprintf(menu_item[3], sizeof(menu_item[3]), "FECHAR");
        menu_n = 4;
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
        if (s < 3) {
            if (!lst[s].valid) { deny("ESSA CASA JA FOI VENDIDA"); return; }
            if (has_owned)     { deny("VENDA SUA CASA ATUAL ANTES"); return; }
            if (cash < lst[s].price) { deny("DINHEIRO INSUFICIENTE"); return; }
            cash -= lst[s].price;
            owned = lst[s]; owned.spent = 0; owned.mode = MODE_FLIP;
            lst[s].valid = 0; has_owned = 1;
            audio_play(SFX_DONE);
            enter_house(&owned);
            say("COMPROU! LIMPE, CONSERTE E PINTE", 4.0f);
        } else if (s == 3) {
            if (!has_owned) { deny("VOCE NAO TEM CASA COMPRADA"); return; }
            enter_house(&owned);
        } else menu_open = 0;
    } else if (menu_kind == M_PHONE) {
        if (s < 3) {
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

/* ====================== Desenho: texturas de piso ====================== */

static const u8 *paint_col(const house_t *h, int room) { return paint_pal[h->paint_idx[room] % N_PAINT]; }

static void draw_floor(GSGLOBAL *gs, const room_t *rm, int clean, const u8 *pc)
{
    float x = rm->c0 * TILE, y = MAP_Y + rm->r0 * TILE;
    float w = (rm->c1 - rm->c0 + 1) * TILE, h = (rm->r1 - rm->r0 + 1) * TILE;

    if (rm->floor == F_WOOD) {
        u64 line = clean ? RGB(0xa8, 0x72, 0x3e) : RGB(0x5c, 0x48, 0x34);
        rect(gs, x, y, w, h, clean ? RGB(0xc4, 0x8e, 0x58) : RGB(0x7a, 0x62, 0x4a));
        for (float py = 0; py < h; py += 12) {
            rect(gs, x, y + py, w, 1, line);
            float off = (((int)py / 12) % 2) * 40.0f;
            for (float px = off; px < w; px += 80) rect(gs, x + px, y + py, 1, 12, line);
        }
    } else if (rm->floor == F_TILE) {
        u64 grout = clean ? RGB(0xb0, 0xbc, 0xc6) : RGB(0x5e, 0x68, 0x62);
        rect(gs, x, y, w, h, clean ? RGB(0xe6, 0xee, 0xf2) : RGB(0x8a, 0x94, 0x8c));
        for (float px = 0; px < w; px += 16) rect(gs, x + px, y, 1, h, grout);
        for (float py = 0; py < h; py += 16) rect(gs, x, y + py, w, 1, grout);
        if (clean)
            for (float py = 0; py < h; py += 32)
                for (float px = 0; px < w; px += 32) rect(gs, x + px + 2, y + py + 2, 5, 2, RGB(0xff, 0xff, 0xff));
    } else {
        rect(gs, x, y, w, h, clean ? RGB(pc[0] * 3 / 4, pc[1] * 3 / 4, pc[2] * 3 / 4) : RGB(0x6a, 0x60, 0x5c));
        u64 dot = clean ? RGB(pc[0] * 7 / 8, pc[1] * 7 / 8, pc[2] * 7 / 8) : RGB(0x58, 0x4e, 0x4a);
        for (int gy = 0; gy < (int)h; gy += 16)
            for (int gx = 0; gx < (int)w; gx += 16) {
                int hsh = (gx * 7 + gy * 13 + gx * gy) % 11;
                rect(gs, x + gx + hsh, y + gy + (hsh * 3) % 12, 2, 2, dot);
            }
    }
}

/* ====================== Desenho: moveis ====================== */

static void draw_furn(GSGLOBAL *gs, int kind, float x, float y, float w, float h)
{
    rect(gs, x + 3, y + 3, w, h, RGBA(0, 0, 0, 0x40));
    switch (kind) {
    case FU_BED: case FU_MYBED:
        R(x, y, w, h, 0x6a, 0x44, 0x28);
        R(x + 3, y + 3, w - 6, h - 6, 0xf2, 0xf0, 0xe8);
        if (kind == FU_MYBED) R(x + 3, y + h * 0.38f, w - 6, h * 0.62f - 3, 0x2a, 0x9a, 0x7a);
        else                  R(x + 3, y + h * 0.38f, w - 6, h * 0.62f - 3, 0x4a, 0x78, 0xc0);
        R(x + 8, y + 7, w - 16, 12, 0xff, 0xff, 0xff);
        R(x + 8, y + 18, w - 16, 1, 0xc8, 0xc8, 0xd0);
        break;
    case FU_SOFA:
        R(x, y, w, h, 0x8a, 0x3a, 0x4a);
        R(x, y + h - 9, w, 9, 0x6c, 0x2a, 0x38);
        R(x, y, 6, h, 0x74, 0x2e, 0x3c); R(x + w - 6, y, 6, h, 0x74, 0x2e, 0x3c);
        for (float cx = 32; cx < w - 6; cx += 32) R(x + cx, y + 3, 1, h - 12, 0x5a, 0x22, 0x2e);
        break;
    case FU_TV:
        R(x, y + 16, w, 14, 0x3a, 0x2c, 0x20);
        R(x + 4, y + 3, w - 8, 15, 0x14, 0x16, 0x1e);
        R(x + 6, y + 5, w - 12, 11, 0x3a, 0x7a, 0xc8);
        R(x + 8, y + 6, 10, 3, 0x8a, 0xc0, 0xf0);
        break;
    case FU_TABLE:
        R(x - 6, y + h / 2 - 6, 6, 12, 0x8a, 0x5e, 0x3a); R(x + w, y + h / 2 - 6, 6, 12, 0x8a, 0x5e, 0x3a);
        R(x + 2, y + 2, w - 4, h - 4, 0xb8, 0x82, 0x4c);
        R(x + 5, y + 5, w - 10, h - 10, 0xc8, 0x94, 0x58);
        R(x + w / 2 - 4, y + h / 2 - 4, 8, 8, 0xf4, 0xf4, 0xf0);
        break;
    case FU_STOVE:
        R(x + 1, y + 1, w - 2, h - 2, 0x9a, 0x9e, 0xa6);
        R(x + 4, y + 4, 10, 10, 0x2a, 0x2a, 0x30); R(x + 17, y + 4, 10, 10, 0x2a, 0x2a, 0x30);
        R(x + 4, y + 17, 10, 10, 0x2a, 0x2a, 0x30); R(x + 17, y + 17, 10, 10, 0x2a, 0x2a, 0x30);
        R(x + 7, y + 7, 4, 4, 0xd8, 0x50, 0x30);
        break;
    case FU_FRIDGE:
        R(x + 1, y + 1, w - 2, h - 2, 0xe8, 0xec, 0xf0);
        R(x + 1, y + h / 2, w - 2, 2, 0xb0, 0xb8, 0xc0);
        R(x + w - 8, y + 5, 2, 8, 0x60, 0x64, 0x70); R(x + w - 8, y + h / 2 + 5, 2, 8, 0x60, 0x64, 0x70);
        break;
    case FU_SINK:
        R(x + 1, y + 1, w - 2, h - 2, 0xd8, 0xdc, 0xe0);
        R(x + 6, y + 8, w - 12, h - 15, 0x7a, 0xa8, 0xc8);
        R(x + w / 2 - 2, y + 3, 4, 4, 0x60, 0x60, 0x68);
        break;
    case FU_TOILET:
        R(x + 6, y + 2, w - 12, 9, 0xf0, 0xf0, 0xf4);
        R(x + 7, y + 11, w - 14, h - 14, 0xf8, 0xf8, 0xfc);
        R(x + 10, y + 14, w - 20, h - 20, 0xc8, 0xd8, 0xe8);
        break;
    case FU_TUB:
        R(x, y + 1, w, h - 2, 0xf4, 0xf4, 0xf8);
        R(x + 4, y + 5, w - 8, h - 10, 0x80, 0xc0, 0xe8);
        R(x + w - 8, y + 3, 4, 4, 0x70, 0x70, 0x78);
        break;
    case FU_WARDROBE:
        R(x, y, w, h, 0x7a, 0x52, 0x32);
        R(x + 2, y + 2, w - 4, h - 4, 0x92, 0x66, 0x40);
        R(x + w / 2, y + 2, 1, h - 4, 0x4a, 0x30, 0x1c);
        R(x + w / 2 - 4, y + h / 2 - 1, 2, 6, 0xe8, 0xc8, 0x50); R(x + w / 2 + 3, y + h / 2 - 1, 2, 6, 0xe8, 0xc8, 0x50);
        break;
    case FU_DESK: case FU_PC:
        R(x, y + 8, w, h - 8, 0x9a, 0x6a, 0x3a);
        R(x + w / 2 - 10, y + 2, 20, 14, 0x20, 0x24, 0x30);
        if (kind == FU_PC) {
            R(x + w / 2 - 8, y + 4, 16, 9, 0x50, 0xf0, 0xff);
            rect(gs, x + w / 2 - 14, y + 16, 28, 8, RGBA(0x60, 0xe0, 0xff, 0x30));
        } else R(x + w / 2 - 8, y + 4, 16, 9, 0x3a, 0x7a, 0xc8);
        R(x + w / 2 - 9, y + h - 9, 18, 5, 0xd8, 0xd8, 0xd8);
        break;
    case FU_PLANT:
        R(x + 10, y + 18, 12, 11, 0xa0, 0x5a, 0x38);
        R(x + 6, y + 6, 20, 14, 0x2a, 0x7a, 0x3a);
        R(x + 9, y + 3, 14, 10, 0x3a, 0x9a, 0x4a);
        R(x + 13, y + 8, 6, 6, 0x5a, 0xc0, 0x60);
        break;
    case FU_PHONE:
        R(x + 3, y + 8, w - 6, h - 12, 0x8a, 0x5e, 0x3a);
        R(x + 9, y + 12, 14, 10, 0x20, 0x20, 0x28);
        R(x + 12, y + 14, 8, 4, 0x40, 0xe0, 0x70);
        R(x + 7, y + 22, 18, 3, 0x30, 0x30, 0x38);
        break;
    case FU_BENCH:
        R(x, y + 4, w, h - 6, 0x5a, 0x40, 0x2a);
        R(x + 2, y + 6, w - 4, h - 10, 0x7a, 0x58, 0x38);
        R(x + 6, y + 8, 22, 14, 0xc0, 0x30, 0x28);
        R(x + 6, y + 8, 22, 3, 0x90, 0x20, 0x1c);
        R(x + 12, y + 5, 10, 3, 0xf0, 0xc8, 0x30);
        R(x + w - 22, y + 9, 14, 12, 0x7a, 0x80, 0x88);
        R(x + 40, y + 12, 16, 4, 0x80, 0x58, 0x30); R(x + 52, y + 10, 6, 8, 0x70, 0x74, 0x7c);
        break;
    }
}

/* ====================== Desenho: mundo ====================== */

static void draw_task(GSGLOBAL *gs, const task_t *t)
{
    float x = t->x, y = MAP_Y + t->y;
    if (t->type == T_TRASH) {
        R(x - 7, y - 5, 14, 12, 0x2a, 0x2a, 0x30);
        R(x - 2, y - 8, 4, 4, 0x2a, 0x2a, 0x30);
        R(x + 6, y + 2, 6, 6, 0xe8, 0xe4, 0xd0);
        R(x - 12, y + 4, 5, 7, 0xc0, 0x40, 0x40);
    } else if (t->type == T_STAIN) {
        R(x - 12, y - 8, 24, 16, 0x4a, 0x40, 0x22);
        R(x - 8, y - 11, 14, 6, 0x4a, 0x40, 0x22);
        R(x - 5, y - 5, 12, 10, 0x36, 0x2e, 0x18);
        R(x + 4, y + 8, 3, 5, 0x4a, 0x40, 0x22);
        R(x - 10, y - 2, 4, 4, 0x4a, 0x6a, 0x2a);
    } else {
        R(x - 10, y - 8, 20, 14, 0x9a, 0x66, 0x36);
        R(x - 10, y - 8, 20, 3, 0xb8, 0x82, 0x4c);
        R(x - 10, y + 6, 3, 8, 0x7a, 0x4e, 0x28); R(x + 7, y + 6, 3, 8, 0x7a, 0x4e, 0x28);
        R(x - 4, y + 9, 12, 3, 0x7a, 0x4e, 0x28);
        R(x - 1, y - 8, 2, 14, 0x20, 0x12, 0x08);
    }
    if (!t->done && t->type == tool && state == ST_HOUSE) {
        float bob = ((frames / 8) % 2) ? 1.0f : 0.0f;
        R(x - 2, y - 20 + bob, 4, 4, 0xff, 0xe0, 0x40);
    }
}

static void draw_player(GSGLOBAL *gs)
{
    float x = pl.x, y = MAP_Y + pl.y;
    rect(gs, x + 1, y + PSIZE - 3, PSIZE, 5, RGBA(0, 0, 0, 0x50));
    R(x + 2, y + 9, PSIZE - 4, 9, 0x30, 0x38, 0x58);        /* calca */
    R(x, y + 4, PSIZE, 8, 0x2a, 0x5a, 0xd8);                /* camisa */
    R(x + 3, y - 3, 12, 9, 0xff, 0xd9, 0xb0);               /* rosto */
    R(x + 2, y - 5, 14, 4, 0xd8, 0x40, 0x30);               /* bone */
    const u8 *tc = tool_color[tool];
    if (state == ST_HOUSE)
        R(x + PSIZE / 2 - 3 + face_x * 12, y + 8 + face_y * 8, 6, 6, tc[0], tc[1], tc[2]);
    if (work_progress > 0) {
        R(x - 4, y - 14, PSIZE + 8, 6, 0x20, 0x20, 0x28);
        R(x - 3, y - 13, (PSIZE + 6) * work_progress, 4, 0x60, 0xf0, 0x70);
    }
}

static void draw_world(GSGLOBAL *gs, const house_t *h)
{
    gsKit_clear(gs, RGB(0x2e, 0x30, 0x3c));               /* topo das paredes */

    for (int i = 0; i < lay->n_rooms; i++)
        draw_floor(gs, &lay->rooms[i], h->painted[i], paint_col(h, i));

    /* portas e passagens */
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
            if (lay->map[r][c] != '#' && lay_room(lay, c, r) < 0)
                R(c * TILE, MAP_Y + r * TILE, TILE, TILE, 0xb0, 0x84, 0x56);

    /* frente das paredes: ganha a cor da tinta do comodo */
    for (int r = 0; r < ROWS - 1; r++)
        for (int c = 0; c < COLS; c++) {
            if (lay->map[r][c] != '#' || lay->map[r + 1][c] == '#') continue;
            float x = c * TILE, y = MAP_Y + r * TILE + TILE - 16;
            int room = lay_room(lay, c, r + 1);
            if (room >= 0 && h->painted[room]) {
                const u8 *pc = paint_col(h, room);
                R(x, y, TILE, 16, pc[0], pc[1], pc[2]);
                R(x, y + 12, TILE, 4, pc[0] / 2, pc[1] / 2, pc[2] / 2);
            } else {
                R(x, y, TILE, 16, 0x8d, 0x8a, 0x82);
                R(x + 6, y + 3, 1, 8, 0x6a, 0x68, 0x60);         /* rachadura */
                R(x, y + 12, TILE, 4, 0x4a, 0x48, 0x44);
            }
            if (r == 0 && room >= 0 && (c % 4) == 2) {            /* janela */
                R(x + 7, y + 2, 18, 9, 0xf0, 0xf0, 0xf4);
                R(x + 8, y + 3, 16, 7, 0x8a, 0xc8, 0xf0);
                R(x + 15, y + 3, 2, 7, 0xf0, 0xf0, 0xf4);
            }
        }

    for (int i = 0; i < lay->n_furn; i++) {
        const furn_t *f = &lay->furn[i];
        draw_furn(gs, f->kind, f->c * TILE, MAP_Y + f->r * TILE, f->w * TILE, f->h * TILE);
    }
    for (int i = 0; i < h->n_tasks; i++)
        if (!h->tasks[i].done) draw_task(gs, &h->tasks[i]);

    draw_player(gs);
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
            snprintf(buf, sizeof(buf), "COR DA MODA: %s", paint_name[trend]);
            text(gs, 300, fy + 9, 0.5f, gold, buf);
        }
        int r = lay_room(lay, (int)((pl.x + PSIZE / 2) / TILE), (int)((pl.y + PSIZE / 2) / TILE));
        if (r >= 0) text(gs, 430, fy + 27, 0.55f, white, lay->rooms[r].name);
        text(gs, 12, fy + 28, 0.5f, grey, cur->mode == MODE_FLIP
             ? "X USAR  QUAD TROCAR  L1/R1 COR  TRI VENDER  CIR SAIR"
             : "X USAR  QUAD TROCAR  L1/R1 COR  CIR CANCELAR");
    } else {
        text(gs, 12, fy + 6, 0.7f, white, prompt);
        text(gs, 12, fy + 28, 0.5f, grey, "D-PAD ANDAR   X INTERAGIR");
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
