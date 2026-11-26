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

## Hipótese (não provada)

O emulador executa ou interpreta mal um buffer de comandos assíncrono da
biblioteca NUI e perde o comando que sinaliza o semáforo 0x1A. Próximo passo:
registrar endereço/ref/máscara do WAIT_REG_MEM parado e os dois buffers que
falharam, e ver quem deveria escrever nesse endereço.

## O relógio de execução (KTHREAD+0x58)

No kernel 17559 a interrupção de relógio soma 1 por ms em `KTHREAD+0x58` da
thread que está rodando em cada CPU (0x80077218, 0x8007727C..84). O emulador
nunca mexe nesse campo. Ligá-lo (stash "relogio KTHREAD+0x58") é fiel ao
kernel, mas faz o detector acima disparar também quando a GPU emulada só
demora mais que a do console: o 007 Blood Stone passou de ~900 para 69..111
quadros. Fica de fora até a GPU não atrasar a esse ponto ou até haver um
jeito de não disparar o falso positivo.
