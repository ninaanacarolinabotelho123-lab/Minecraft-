#include <stdio.h>
#include <stdlib.h>
#include "audio.h"

static int ficheiro_existe(const char *caminho) {
    FILE *f = fopen(caminho, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static void reproduzir_wav_se_existir(const char *caminho) {
    if (!ficheiro_existe(caminho)) {
        printf("\a");
        fflush(stdout);
        return;
    }

#ifdef _WIN32
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "powershell -c \"(New-Object Media.SoundPlayer '%s').PlaySync()\" >nul 2>&1",
             caminho);
    system(cmd);
#elif __APPLE__
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "afplay \"%s\" >/dev/null 2>&1 &", caminho);
    system(cmd);
#else
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "aplay -q \"%s\" >/dev/null 2>&1 &", caminho);
    system(cmd);
#endif
}

void tocar_som(TipoSom som) {
    switch (som) {
        case SOM_PECA:
            reproduzir_wav_se_existir("sons/peca.wav");
            break;
        case SOM_DNA:
            reproduzir_wav_se_existir("sons/dna.wav");
            break;
        case SOM_TROCA:
            reproduzir_wav_se_existir("sons/troca.wav");
            break;
        case SOM_PERIGO:
            reproduzir_wav_se_existir("sons/perigo.wav");
            break;
    }
}
