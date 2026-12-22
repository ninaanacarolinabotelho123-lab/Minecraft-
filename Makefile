# Makefile do jogo de PS2 (PS2SDK + gsKit + audsrv)
# Build local (com o toolchain ps2dev instalado):  make
# Build via Docker:  docker run --rm -v "$PWD":/src -w /src ps2dev/ps2dev:latest make

EE_BIN = meujogo.elf

EE_OBJS = main.o audio.o audsrv_irx.o

GSKIT ?= $(PS2DEV)/gsKit

EE_INCS += -I$(GSKIT)/include
EE_LDFLAGS += -L$(GSKIT)/lib
EE_LIBS = -lgskit -ldmakit -lpad -laudsrv -lm -lc -lkernel
EE_CFLAGS += -Wall -O2

all: $(EE_BIN)

# Embute o audsrv.irx dentro do ELF (gera audsrv_irx.c com bin2c)
audsrv_irx.c: $(PS2SDK)/iop/irx/audsrv.irx
	$(PS2SDK)/bin/bin2c $< $@ audsrv_irx

clean:
	rm -f $(EE_BIN) $(EE_OBJS) audsrv_irx.c

run: $(EE_BIN)
	ps2client execee host:$(EE_BIN)

reset:
	ps2client reset

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
