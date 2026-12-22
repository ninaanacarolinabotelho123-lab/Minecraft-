#ifndef AUDIO_H
#define AUDIO_H

typedef enum {
    SFX_TOOL = 0,   /* trocar de ferramenta */
    SFX_WORK,       /* tique enquanto trabalha */
    SFX_DONE,       /* tarefa concluida */
    SFX_SOLD,       /* casa vendida */
    SFX_DENY,       /* sem dinheiro / acao negada */
    SFX_START,      /* jingle da tela inicial */
    SFX_COUNT
} sfx_id;

/* Carrega os modulos de IOP (libsd + audsrv), inicia o audsrv e
 * gera os efeitos sonoros em memoria. Retorna 0 se deu certo. */
int audio_init(void);

/* Toca um efeito sonoro (corta o que estiver tocando). */
void audio_play(sfx_id id);

/* Libera os buffers. */
void audio_shutdown(void);

#endif
