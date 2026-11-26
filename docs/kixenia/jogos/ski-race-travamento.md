# Ski Race / Three Point Contest: travamento por volta dos 12 s

Ski Race (584112A1) e Three Point Contest, jogos XBLA de Kinect da mesma
família, param de apresentar quadros por volta do quadro 110. O watchdog do
emulador mostra duas threads em execução e as demais bloqueadas.

## O que está provado

- As duas threads ficam no laço de espera de GPU do Direct3D do jogo.
  A função 0x823CA1B8 é um passo dessa espera com detector de GPU travada:
  mede o progresso pelo bloco de writeback da GPU (`dev+0x2B10`, em
  0xFFCA3000) e, sem progresso por 5000 ticks do relógio de execução da
  thread (`KTHREAD+0x58`), chama o tratador 0x823E4F20, que imprime o
  diagnóstico e tenta parar no depurador.
- Os laços externos (0x823CD3C0, 0x823CE9C4, 0x823D66A0, 0x823CDA28,
  0x823C9F28, 0x823E5224, 0x823E5CE8) esperam fences e espaço no ring.
- Com o relógio de execução ligado (ver abaixo), o próprio D3D do jogo escreve:

      ERR[D3D]: The GPU is hung!  D3D 21076.0, kernel 17559, frame 72
      CPU fence 0x4e9, GPU fence 0x3cb
      It appears there is a deadlock on a NUI internal asynchronous lock.
      The semaphore involved (0xd123001a) hasn't been signaled.

  O diagnóstico (0x823E4668) lê SCRATCH_REG2 da GPU = 0x1800001A: a última
  marca da GPU foi uma espera pelo semáforo interno nº 0x1A da biblioteca NUI.
- Logo antes (quadro ~69) o processador de comandos falha em dois buffers
  indiretos: `ExecutePacketType3 overflow (read count C8, packet count
  0x10000)` e `ExecutePacketType0 overflow (read count 0x10, packet count
  0x2EB8)`.
- `ExecutePacketType3_WAIT_REG_MEM` (src/xenia/gpu/pm4_command_processor_implement.h)
  espera sem limite; um semáforo nunca sinalizado prende a GPU.

## O lock assíncrono da NUI (provado no código do jogo)

- Aquisição (D3D, 0x823D5D00): pega o slot `contador % 63` da tabela
  `dev+0x5F68` (slots de 128 bytes), zera a palavra `slot+108` e devolve o
  handle `0xD1230000 | slot`. No ring emite `SCRATCH_REG2 = 0x18000000|slot`
  (0x10000000 sem o bit 0x20000000 da flag), `WAIT_REG_MEM mem slot+108 ==
  0xFFFFFFFF` e um INDIRECT_BUFFER para o próprio slot.
- Liberação (0x823D63A8): grava no slot `SET_BIN_SELECT_HI` e
  INDIRECT_BUFFERs predicados para os segmentos da NUI, preenche o resto com
  NOPs tipo 2 e só então `sync; stw -1, slot+108`.
- A NUI (0x82AD5288) só libera quando o contador do objeto (+44) chega a 2:
  uma vez pela função 0x82ADA980 (a que adquire os locks e insere o callback
  de GPU 0x82ADA670 via 0x823CEF38) e outra pelo próprio callback 0x82ADA670.
  0x82ADA980 roda no Present (gancho `dev+0x365C`, chamado em 0x823C9F6C),
  na thread de renderização.
- Callback de GPU (0x823CEA00): SCRATCH_REG4/5 = função/contexto,
  SCRATCH_REG0 = tipo, esperas no bloco `dev+0x2B14`, PM4_INTERRUPT e, com a
  flag 4, espera a CPU zerar o bloco.

## O que a instrumentação da GPU mostrou (patch em ab-teste/ski)

Cada rodada trava de um jeito, sempre depois de um buffer mal formado:

- Rodada com slot: a GPU executou o slot 6 (IB de 6 palavras) e ele falhou
  na palavra 2; depois ficou presa no `WAIT slot7+108 == -1`.
- O segmento `1FBDE900` (260 palavras) tem, depois dos desenhos, um bloco de
  coerência de cache (`A31`, `00010A2F tamanho base`, `WAIT A31`) que perde
  4 palavras: logo após o tamanho começa a inserção do callback da NUI
  (`0001057C 82ADA670 …`). O pacote declara 2 registradores e o seguinte já
  é outro comando, então o resto do segmento é lido fora de alinhamento.
- O bloco de coerência é gravado por 0x823CDFA8..0x823CE03C num espaço
  reservado antes, reivindicado com `ldarx/stdcx.` de 64 bits em `r28`;
  também há a variante 0x823CE060..0x823CE0F4.

## Hipótese atual

O espaço reservado para o bloco de coerência é preenchido depois e maior do
que o reservado, ou com o ponteiro já ultrapassado pela inserção da NUI. Pode
ser corrida real do guest que o console não expõe, ou a CPU emulada errando
algo nessa reivindicação atômica (`ldarx/stdcx.` 64 bits com
`mfmsr/mtmsrd`). Próximo passo: achar quem reserva esse espaço e de quantas
palavras, e registrar na CPU os acessos a 0x823CDFA8 com o valor de `r28`
e de `r9`.

## O relógio de execução (KTHREAD+0x58)

No kernel 17559 a interrupção de relógio soma 1 por ms em `KTHREAD+0x58` da
thread que está rodando em cada CPU (0x80077218, 0x8007727C..84). O emulador
nunca mexe nesse campo. Ligá-lo (stash "relogio KTHREAD+0x58") é fiel ao
kernel, mas faz o detector acima disparar também quando a GPU emulada só
demora mais que a do console: o 007 Blood Stone passou de ~900 para 69..111
quadros. Fica de fora até a GPU não atrasar a esse ponto ou até haver um
jeito de não disparar o falso positivo.
