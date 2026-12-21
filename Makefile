CC       ?= gcc
CFLAGS   ?= -Wall -Wextra -std=c11
TARGET   ?= jogo
SRC      := main.c

# Variaveis opcionais para ambiente PS2SDK (ps2dev)
EE_CC     := ee-gcc
EE_CFLAGS := -D_EE -O2 -G0 -Wall
EE_TARGET := jurassic_rebirth.elf

.PHONY: all run ps2 clean help

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET)

run: $(TARGET)
	./$(TARGET)

ps2: $(SRC)
	@echo "Compilando para PS2 (requer PS2SDK configurado)..."
	$(EE_CC) $(EE_CFLAGS) $(SRC) -o $(EE_TARGET)

clean:
ifeq ($(OS),Windows_NT)
	-del /Q $(TARGET).exe $(EE_TARGET) 2>nul
else
	rm -f $(TARGET) $(EE_TARGET)
endif

help:
	@echo "Comandos disponiveis:"
	@echo "  make       -> Compila o executavel para o computador"
	@echo "  make run   -> Compila e executa o jogo no terminal"
	@echo "  make ps2   -> Tenta compilar um .elf usando ee-gcc (PS2SDK)"
	@echo "  make clean -> Remove arquivos compilados"
