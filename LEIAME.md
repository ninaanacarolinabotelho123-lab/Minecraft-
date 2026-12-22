# Together Play (PS2)

> **Importante - tela branca/travada no console:** abra primeiro o `together_diagnostico.elf` (veja a seção
> "Se a tela ficar branca ou travar" abaixo).

Chat, amigos e biblioteca de jogos para o PlayStation 2, com tema laranja, login por QR Code
e contador de horas jogadas.

## Arquivos

- `togetherplay.iso`: para emuladores (ARMSX2, PCSX2). Coloque numa pasta de jogos e abra como um jogo.
- `together.elf`: para o console (uLaunchELF, OPL, wLaunchELF...).
- `capturas/`: imagens do app rodando no emulador. As que começam com `demo_` usam jogos de exemplo
  (uma versão especial só para os prints); as com `tela_` são da versão final.
- `servidor/`: servidor de referência do login por QR Code e a descrição do protocolo.
- `codigo-fonte/`: tudo para compilar (veja o fim deste arquivo).

## Controles

| Botão | Função |
|---|---|
| ←→ ou L1/R1 | Trocar de seção (Início, Amigos, Mensagens, Chat, Jogos, Config) |
| ↑↓ | Selecionar |
| X | Confirmar / abrir / escrever |
| Círculo | Voltar / cancelar |
| Quadrado | Apagar (teclado) / ordenar (Jogos) |
| Triângulo | Atualizar a lista de jogos |
| Start | Enviar (teclado) / abrir o OPL (Jogos) |
| Select | Menu de status |

## Jogos (USB e HD)

Na aba **Jogos**, aperte X para procurar. O app carrega os drivers de USB e de HD, e lê as pastas
`DVD` e `CD` de cada dispositivo, no mesmo padrão do OPL:

```
DVD/SLUS_209.05.God of War II.iso
CD/SCES_525.32.Jak and Daxter.iso
```

Quem executa o jogo é o **Neutrino** (o app só monta os argumentos, como
`neutrino.elf -bsd=usb -dvd=mass:DVD/<jogo>.iso`). Instale o Neutrino em um destes lugares:
`mc0:/neutrino/`, `mc1:/neutrino/` ou `mass:/neutrino/` (pendrive). O app procura nessa ordem.
A tecla **Start** abre o OPL (`OPNPS2LD.ELF` em `mc0:/OPL/`, `mass:/OPL/`...), se você preferir.

Dispositivos aceitos: pendrive e HD **formatados em FAT32 ou exFAT** (via BDM).
Ainda não aceitos: HD no formato APA/HDLoader e jogos por rede (SMB).

## Horas jogadas

Quando você aperta **Jogar**, o app guarda o horário de início no cartão de memória e abre o jogo.
O PS2 não permite que o app continue rodando durante o jogo, então o tempo é contado **quando você
volta ao Together Play**: ele mostra "Bem-vindo de volta!", com o tempo desde que você saiu, e você
confirma (ou ajusta de 5 em 5 minutos). As horas aparecem em cada jogo, no detalhe e na tela Início.
Usa o relógio do PS2, então ele precisa estar com a hora certa.

## Login por QR Code

Na primeira abertura aparece a tela de login com um QR Code (`togetherplay://pair?c=...&d=...`) e o
código para digitar. Em **Config > Conta Together Play** dá para abrir de novo. Nesta versão **não há
rede no PS2 ainda**, então a conexão não se completa: use "Continuar sem conta". O servidor e o
protocolo estão prontos em `servidor/` para o app de celular.

## Configurações

Foto de perfil, apelido, status (Disponível, Ausente, Não perturbar, Invisível e status personalizado),
tema e cor de destaque, densidade e horário das mensagens, repetição das teclas e mais. Tudo é salvo
sozinho no cartão de memória (pasta `TOGETHERPLAY`). Cartão novo precisa ser formatado: o app oferece.

## O que ainda é de exemplo

Amigos, conversas e servidores são dados de exemplo até existir a rede.

## Compilar

Precisa do toolchain ps2dev (ps2sdk + gsKit) e de Python 3 com Pillow.

```
python3 build_assets.py     # gera assets.h (fonte Inter, círculos, ícones)
python3 build_avatars.py    # gera avatars.h (as 8 fotos de perfil)
make                        # gera together.elf
```

## Se a tela ficar branca ou travar (console de verdade)

1. **Use o `together.elf` (ou o diagnóstico), aberto por uLaunchELF, wLaunchELF ou pelo menu Apps do OPL.**
   A `.iso` é para emuladores: abrir pelo OPL como se fosse um jogo simula o CDVD e atrapalha o app.
2. Abra o **`together_diagnostico.elf`** e tire uma foto da tela. Ele mostra o modo de vídeo, de onde foi aberto,
   quais módulos da BIOS carregaram, o cartão de memória e o relógio.
3. Abra o `together.elf`. Agora o vídeo liga **primeiro** e cada etapa aparece na tela ("Módulos de controle ok",
   "Cartão de memória ok"...). Se parar, **anote a última linha**.
4. Se mesmo assim ficar tudo branco: foi uma versão antiga. As primeiras versões que mandei tinham um erro de
   transparência: no emulador dava tela preta e no console (memória de vídeo clara no início) dava tela branca.

Na pasta `capturas/` estão `diag_elf.png` (o que o diagnóstico mostra) e `boot_final_elf.png`.

## Servidor (rede)

Veja `servidor/PROTOCOLO.md`. O `server.py` (SQLite) já faz servidores com código de convite, canais de texto e
voz, mensagens com histórico, DMs com privacidade e a voz híbrida com o celular, e foi testado (29 verificações).
**O cliente do PS2 ainda não fala com ele** (falta a parte de rede no app: próxima etapa).

## Fotos de perfil

24 personagens originais, inspirados em estilos de anime e de jogos (veja `capturas/avatares_24.png`).
Em Config > Foto de perfil, aperte X para abrir a grade.
