#ifndef AUDIO_H
#define AUDIO_H

typedef enum {
    SOM_PECA = 0,
    SOM_DNA,
    SOM_TROCA,
    SOM_PERIGO
} TipoSom;

void tocar_som(TipoSom som);

#endif
