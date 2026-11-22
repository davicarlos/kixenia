# Dance Central 3: o aborto em 0x82311A94

Notas de 2026-11-22 sobre o aborto do Dance Central 3 (`default.xex` solto, imagem em `danccent3`; `.text` 0x822D0000). O jogo roda cerca de 21,8 s (quadro ~430 a ~480, conforme a rodada) e cai.

## O que se prova

- A instrução em **0x82311A94** é `stw r10, 0(0)` (palavra `0x91400000`, com `li r10, 1` logo antes): escreve 1 no endereço 0. O Xenia a reporta como violação de acesso de escrita em `0x100000000` (o endereço 0 do convidado). O console real cairia do mesmo jeito.
- Ela está na função **0x82311A68**, que guarda o argumento num global (0x82D6B804), chama 0x827FBC80 com o ponteiro 0x82B11A40 e então faz essa escrita.
- **Correção de uma leitura anterior desta nota:** 0x82313028, que chama 0x82311A68 (em 0x82313050), **não é um tratador de asserções, é o `main` do jogo**: recebe `(argc, argv, 0)` de **0x827FC5DC**, a função que lê a linha de comando e a divide em argumentos (espaço, tabulação e aspas). O endereço 0x82313010 e a linha 339, vistos antes, são de outra rotina e não têm relação com a queda. O ponto da queda é, portanto, **o fim do `main`**: a escrita no endereço 0 é como esse jogo termina; quando o `main` volta, o processo cai ali.
- O crash dump novo, com os deslocamentos da pilha, confirma a cadeia: `+58: 82313054` (retorno para o `main`) e `+C8: 827FC5E0` (retorno para quem chamou o `main`).

## O que se descartou

- **Áudio do Kinect.** O log mostra `Kinect: camera open, audio device not found` quando `kinect_audio_firmware_path` não está preenchido. Com o firmware informado (`$SystemUpdate/FFFE07DF00000001`) aparece `audio firmware running` e `audio device open`, e o jogo **cai igual** no quadro ~429. Não é o microfone.

## O que não se prova

- **Por que o `main` volta.** O jogo decide encerrar cerca de 21,8 s depois de abrir, no mesmo instante em que a thread de entrada 0x82310C80 (carrega `grammar\en-us\*.cfg`, a gramática de voz) e a `Bink Snd` terminam. Pode ser um pedido de saída (notificação do sistema, perfil, Live, atualização) ou uma falha de inicialização que o jogo trata saindo. Nenhuma cadeia de texto de erro foi encontrada na pilha nem nos registradores.
- A suspeita sobre `xlrc.xex` (o log lista `XLRC: 2.0.21173.0`) ou a rede (`XMsgStartIORequestEx: app 0xF1 undefined (message 0x800002)`, `XNetStartup`, `WSAStartup`) continua só suspeita.

## Contexto do log

`update:\gen`, `update:\Database.xmplr`, `update:\NuiIdentity.bin.be` e `UPDATE:\nuisp1033` não existem (dispositivo de atualização ausente). A mensagem do app 0xF1 ficou sem tratador.

## Como seguir

Descobrir quem manda o jogo sair: observar as notificações (`XNotifyGetNext`) e os eventos do sistema entregues ao título nos últimos segundos, ou os resultados das chamadas de rede e perfil que o jogo faz logo antes. Com o `main` encerrando de propósito, o ponto é uma condição de saída, não uma falha do emulador.
