/*
 * audio.c - som para PS2 usando audsrv.
 *
 * Nao precisa de arquivos de audio: os efeitos sao gerados em memoria
 * (ondas quadradas) na inicializacao. Para usar seus proprios sons depois,
 * carregue um WAV/PCM 16-bit e chame audsrv_play_audio() do mesmo jeito.
 */
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <audsrv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "audio.h"

/* Gerado pelo Makefile com bin2c a partir de audsrv.irx */
extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;

#define SAMPLE_RATE 44100

typedef struct {
    int16_t *data;
    int bytes;
} sfx_buffer;

static sfx_buffer sfx[SFX_COUNT];
static int audio_ready = 0;

/* Soma uma nota de onda quadrada com envelope simples em buf.
 * freq0 -> freq1 faz um "slide" de afinacao durante a nota. */
static int add_tone(int16_t *buf, int start, float seconds,
                    float freq0, float freq1, float volume)
{
    int n = (int)(seconds * SAMPLE_RATE);
    float phase = 0.0f;
    for (int i = 0; i < n; i++) {
        float t = (float)i / (float)n;
        float f = freq0 + (freq1 - freq0) * t;
        phase += f / (float)SAMPLE_RATE;
        if (phase >= 1.0f) phase -= 1.0f;
        float env = 1.0f - t;          /* some aos poucos */
        float s = (phase < 0.5f) ? 1.0f : -1.0f;
        buf[start + i] = (int16_t)(s * env * volume * 32767.0f);
    }
    return start + n;
}

/* Aloca buffer com tamanho multiplo de 64 bytes (o audsrv gosta disso). */
static int make_buffer(sfx_buffer *b, float total_seconds)
{
    int samples = (int)(total_seconds * SAMPLE_RATE);
    samples = (samples + 31) & ~31;
    b->bytes = samples * (int)sizeof(int16_t);
    b->data = (int16_t *)calloc(samples, sizeof(int16_t));
    return b->data != NULL;
}

static void build_effects(void)
{
    int pos;

    /* Trocar ferramenta: clique curto agudo */
    if (make_buffer(&sfx[SFX_TOOL], 0.08f))
        add_tone(sfx[SFX_TOOL].data, 0, 0.05f, 800.0f, 1000.0f, 0.20f);

    /* Trabalhando: tique grave e curto */
    if (make_buffer(&sfx[SFX_WORK], 0.07f))
        add_tone(sfx[SFX_WORK].data, 0, 0.04f, 180.0f, 120.0f, 0.22f);

    /* Tarefa concluida: duas notas subindo (si e mi) */
    if (make_buffer(&sfx[SFX_DONE], 0.30f)) {
        pos = add_tone(sfx[SFX_DONE].data, 0, 0.08f, 988.0f, 988.0f, 0.22f);
        add_tone(sfx[SFX_DONE].data, pos, 0.20f, 1319.0f, 1319.0f, 0.22f);
    }

    /* Casa vendida: arpejo de do maior (C5 E5 G5 C6) */
    if (make_buffer(&sfx[SFX_SOLD], 0.70f)) {
        pos = add_tone(sfx[SFX_SOLD].data, 0, 0.14f, 523.0f, 523.0f, 0.22f);
        pos = add_tone(sfx[SFX_SOLD].data, pos, 0.14f, 659.0f, 659.0f, 0.22f);
        pos = add_tone(sfx[SFX_SOLD].data, pos, 0.14f, 784.0f, 784.0f, 0.22f);
        add_tone(sfx[SFX_SOLD].data, pos, 0.26f, 1047.0f, 1047.0f, 0.22f);
    }

    /* Jingle de abertura: do mi sol do (mais longo no final) */
    if (make_buffer(&sfx[SFX_START], 0.85f)) {
        pos = add_tone(sfx[SFX_START].data, 0, 0.12f, 392.0f, 392.0f, 0.20f);
        pos = add_tone(sfx[SFX_START].data, pos, 0.12f, 523.0f, 523.0f, 0.20f);
        pos = add_tone(sfx[SFX_START].data, pos, 0.12f, 659.0f, 659.0f, 0.20f);
        add_tone(sfx[SFX_START].data, pos, 0.40f, 784.0f, 784.0f, 0.22f);
    }

    /* Negado: buzina grave */
    if (make_buffer(&sfx[SFX_DENY], 0.22f))
        add_tone(sfx[SFX_DENY].data, 0, 0.18f, 150.0f, 110.0f, 0.25f);
}

int audio_init(void)
{
    int ret;
    audsrv_fmt_t fmt;

    SifInitRpc(0);

    /* libsd vem na BIOS e precisa estar carregada antes do audsrv */
    ret = SifLoadModule("rom0:LIBSD", 0, NULL);
    if (ret < 0) {
        printf("audio: falha ao carregar LIBSD (%d)\n", ret);
        return -1;
    }

    /* audsrv.irx embutido no ELF */
    ret = SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, NULL);
    if (ret < 0) {
        printf("audio: falha ao carregar audsrv.irx (%d)\n", ret);
        return -2;
    }

    ret = audsrv_init();
    if (ret != 0) {
        printf("audio: audsrv_init falhou: %s\n", audsrv_get_error_string());
        return -3;
    }

    fmt.freq = SAMPLE_RATE;
    fmt.bits = 16;
    fmt.channels = 1;
    ret = audsrv_set_format(&fmt);
    if (ret != AUDSRV_ERR_NOERROR) {
        printf("audio: set_format falhou: %s\n", audsrv_get_error_string());
        return -4;
    }
    audsrv_set_volume(MAX_VOLUME);

    build_effects();
    audio_ready = 1;
    return 0;
}

void audio_play(sfx_id id)
{
    if (!audio_ready || id < 0 || id >= SFX_COUNT || !sfx[id].data)
        return;

    audsrv_stop_audio();

    int offset = 0;
    while (offset < sfx[id].bytes) {
        int wrote = audsrv_play_audio((const char *)sfx[id].data + offset,
                                      sfx[id].bytes - offset);
        if (wrote <= 0)
            break;                      /* fila cheia: corta o resto do efeito */
        offset += wrote;
    }
}

void audio_shutdown(void)
{
    for (int i = 0; i < SFX_COUNT; i++) {
        free(sfx[i].data);
        sfx[i].data = NULL;
    }
    if (audio_ready) {
        audsrv_stop_audio();
        audsrv_quit();
        audio_ready = 0;
    }
}
