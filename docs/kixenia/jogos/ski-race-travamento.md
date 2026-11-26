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

## Duas threads no mesmo dispositivo D3D (medido com --log_lr_at_instruction)

- O bloco de coerência truncado é emitido por 0x823C2AF8 (11 palavras, sem
  checar espaço se `dev+48 <= dev+56`), chamado de 0x823C3760, que zera o
  binding de textura e escreve no cursor `dev+48`.
- A partir do quadro ~104 a thread principal (`01000028`, saída de `main`)
  chama 0x823C3760 várias vezes por quadro no dispositivo 0x414B1400. A thread
  de renderização (`F8000068`, entrada 0x824547E8) está ao mesmo tempo dentro
  do Present (0x823C9760), rodando o gancho da NUI. As chamadas aparecem
  intercaladas no log.
- A thread principal protege essas chamadas com uma seção crítica do objeto
  (`obj+836`, entrada em 0x824C9E38), mas a thread de renderização nunca
  entra nela. Ela não impede as duas de mexer no cursor `dev+48` juntas, e o
  resultado é exatamente o segmento com comandos sobrepostos.

## Posse do dispositivo e fluxo das threads

- O D3D do jogo guarda o dono do dispositivo em `dev+0x2B08`:
  0x823CA7B8 grava o id da thread (KTHREAD+332), 0x823CA7F8 zera e
  0x823CA808 consulta. É só contabilidade: não bloqueia nem confere nas
  chamadas.
- No quadro 0 a thread principal libera a posse (0x82454B60) e a de
  renderização a pega (0x82454800). Depois disso a thread principal não
  volta a pegá-la, mas no quadro ~104 chama 0x823C3760 (desvincula a textura
  e emite flush de coerência) a partir da atualização do jogo
  (0x82454DA0 → 0x82436D14 → … → 0x824C9E08 → 0x824C1F40).
- No quadro 63 a thread principal cria 9 objetos pela rotina 0x823CA5B8,
  cada um com uma thread própria (0x82545310); eles também usam o campo de
  posse. Ainda não foi visto se isso tem relação com o travamento.
- O laço da thread de renderização (0x824547E8) toca um vídeo/decodificador
  por interface COM (0x824960B8, status 0x16660026/0x166600E8) e chama o
  Present a cada quadro. Não foi achada espera que a pare enquanto a thread
  principal mexe no D3D.

## Medições de tempo e de posse (patches em ab-teste/ski)

- Present: mediana de 49 ms por quadro, 90% do tempo da thread de
  renderização. Quase tudo é espera pela GPU antes do gancho; o gancho da NUI
  leva 0,03 ms.
- O travamento acontece aos ~12 s de jogo em qualquer velocidade: com
  `guest_display_refresh_cap` ligado para por volta do quadro 105, desligado
  por volta do 155. O gatilho é a thread principal começar a liberar texturas
  nesse ponto, não o número de quadros.
- Em vários quadros a thread principal chama 0x823C3760 de 0,002 a 0,05 ms
  depois do gancho da NUI. As duas threads escrevem no cursor quase juntas.
- Posse lida em `dev+0x2B08` a cada chamada: as 81 chamadas de 0x823C3760 da
  thread principal (id 6) no dispositivo 0x414B1400 acontecem com o dono
  registrado igual à thread de renderização (id E). O id em `KTHREAD+0x14C`
  está certo nas duas threads.
- O jogo sabe usar a posse: em 0x824385FC ele gira até
  `QueryThreadOwnership == GetCurrentThreadId` e em 0x8245A454 escolhe o
  caminho conforme a posse. Os caminhos 0x824C1F40 e 0x824D2D18 (liberação de
  textura na atualização do jogo) não fazem essa verificação.

## Hipótese atual

O jogo chama o D3D a partir da thread principal sem ser dono do dispositivo,
e com isso escreve no mesmo cursor que a thread de renderização. Pelo que foi
medido, a corrida é do próprio jogo. No console ela pode ser rara por questão
de tempo; aqui as duas threads acordam juntas logo depois da espera pela GPU.
Não foi achado nada que o emulador faça errado. Uma correção fiel exigiria
achar por que as threads acordam juntas no emulador e não no console.

## O relógio de execução (KTHREAD+0x58)

No kernel 17559 a interrupção de relógio soma 1 por ms (o tempo do sistema
anda 10000 × 100 ns por interrupção) em `KTHREAD+0x58` da thread que está
rodando em cada CPU (0x80077218, 0x8007727C..84); a thread ociosa (KPCR+768)
não é cobrada (0x80077274). O emulador agora faz o mesmo
(`GuestScheduler::ChargeClockTick`).

Uma medição anterior viu o 007 Blood Stone cair de ~900 para 69..111 quadros
com o relógio ligado. Ela não se repetiu: com o relógio, 3 rodadas com cache
quente (897, 899, 900 quadros) e 1 com os caches de módulos e shaders frios
(878), todas sem "GPU is hung". Gears of Wars 3, Just Dance 2019, Kinect
Adventures e Kinect Sports também rodam sem o aviso. O crash do Dance Central 3
na thread 0x01000028 acontece igual com e sem o relógio. O Ski Race continua
mostrando o aviso no quadro ~100, porque ali a GPU está presa de verdade.

## Experimentos de escalonamento (2026-11-26)

- Afinidades pedidas pelo jogo (`KeSetAffinityThread`): a thread de
  renderização (F8000068, entrada 0x824547E8) vai para a CPU 4 (máscara 0x10);
  a thread principal não muda a sua e fica na CPU 0. No console as duas também
  ficam em núcleos diferentes e rodam ao mesmo tempo; a afinidade não as
  serializa.
- 0x824C1F40, de onde a thread principal chega ao D3D, é um "parallel for" do
  sistema de tarefas do jogo: divide o trabalho em blocos numa fila e a thread
  principal ajuda a processar (0x824C2020) até a fila esvaziar.
- Ski Race, 45 s cada: padrão 98 quadros (26 "GPU is hung");
  `--kinect_disabled=true` 101 (14), mas a câmera continuou transmitindo, então
  não é um teste sem sensor; `--ignore_thread_affinities=false` 106 (26);
  `--ignore_thread_priorities=true` 93, sem "GPU is hung" nem overflow, com a
  thread principal parada em outro ponto (lr 0x83130EB0) e a F800003C rodando:
  outro travamento, no mesmo instante.
- Nenhuma mudança de escalonamento muda o ponto do travamento (93 a 106
  quadros, ~12 s). Uma corrida de tempo rara no console deveria variar com
  isso; ela não varia. Isso enfraquece a hipótese de "só azar de tempo" e
  aponta para algo que o jogo passa a fazer aos ~12 s e que no console não
  faria (por exemplo, por um estado que o emulador entrega). Não provado.

## Quem usa o dispositivo e quando (2026-11-26, medido com log_lr_at_instruction)

- Correção: a thread principal chama 0x823C3760 **1610 vezes** a partir do
  quadro 68 (747 pelo caminho 82454D14 → 82436D14 → … → 824C9E9C → 824C1F40
  e 863 por 82454D50 → 8243573C → 824642DC → 824AC01C → 82531B6C → 824D2D1C);
  a thread de renderização não chama essa função.
- No quadro 0 a thread principal devolve a posse do dispositivo 0x414B1400
  (Release em 0x82454B60) e a F8000068 (0x824547E8) a toma (0x82454800) e fica
  com ela; só devolve no fim do seu laço (0x82454B18). Ela é a thread de
  renderização do jogo inteiro, não só do carregamento.
- A partir do quadro 59 a thread principal chama Acquire/Release
  (0x825451C4/0x82545390) em **outros** objetos com o mesmo layout
  (0x401DF000, 0x401E5100, …), não no dispositivo.
- A função 0x824C1D88 (que leva a 0x823C3760) pega o dispositivo do global do
  jogo 0x8356027C (= 0x414B1400), o mesmo que a thread de renderização usa, e
  escreve constantes nele (+1956..+1964) antes de chamar 0x823C3760.
- Acquire (0x823CA7B8) só registra o dono em dev+0x2B08 (com uma chamada extra
  se já houver dono); não bloqueia.
- O gancho do Present (0x82ADA980) faz bastante trabalho de D3D no próprio
  dispositivo ([obj+44]) além de liberar o lock da NUI.

Hipótese em teste (não provada): o lock assíncrono da NUI, liberado quando o
gancho do Present e o callback da GPU chegam, é o que acorda a thread
principal para atualizar as texturas; se a liberação vem antes de o gancho
terminar de escrever no ring, as duas escrevem juntas.

## O vídeo de abertura não termina a tempo (2026-11-26)

- A F8000068 é a thread de **vídeo de carregamento** (objeto 0x8351F918): toma
  a posse do dispositivo, toca vídeos XMV pedidos pela thread principal e, no
  fim, grava `+80 = 1` ("terminei"), espera `+56`, devolve a posse
  (0x82454B18) e sinaliza `+40`. A thread principal (0x82473C58, todo quadro a
  partir do ~58) só para a F8000068 e toma a posse (0x82453E90) depois de ver
  `+80`; até lá ela segue chamando a função de quadro 0x82454C80, que passa a
  usar o D3D aos ~12 s.
- Os 108 Presents até o travamento vêm todos de 0x824960B8 (chamada em
  0x8245496C): o laço **bloqueante** de reprodução, que apresenta quadro a
  quadro e só sai quando o decodificador devolve 0x16660026 (fim) ou erro;
  0x166600E8 = quadro ainda não pronto.
- Lendo a memória: o 1º vídeo começa no quadro 1; aos 5,3 s a principal pede o
  seguinte (`+60 = 0x41252090`, `+64 = 0x73AED` = 473.837 bytes = tamanho de
  `AM\Movies\XMV\360FAAC7`, `+68 = F800006C`); `+80` fica 0 até o travamento.
- Os três vídeos (`AM\Movies\XMV\360FAAC7`, `364D8C19`, `369677BB`, em ASF)
  duram 5,33 s, 4,91 s e 4,91 s (objeto File Properties, PlayDuration −
  Preroll).
- No emulador a reprodução anda a ~9 quadros/s (Present de ~49 ms, quase todo
  esperando a GPU): um vídeo de ~5 s não termina em 12 s. A thread principal,
  que segue o relógio, começa a usar o D3D enquanto a F8000068 ainda toca o 1º
  vídeo, e daí vem a escrita simultânea no ring.
- `--readback_resolve=false`, com e sem `--guest_display_refresh_cap=false`:
  89 a 132 quadros, trava igual. O que deixa o Present lento ainda não foi
  achado.

Causa provável (medida, não corrigida): o vídeo XMV toca mais devagar que o
tempo real no emulador. Próximo passo: descobrir o que a GPU espera em cada
Present durante o vídeo.

## Causa: o carregamento termina cedo demais (2026-11-26, medido)

- Tempos medidos na mesma rodada (relativos ao início do convidado): o vídeo
  de abertura começa em 0,15 a 0,19 s; a thread principal termina de carregar
  (0x82473C58 passa a perguntar pela thread de vídeo) em 2,18 a 2,30 s e
  começa a usar o D3D em **4,18 a 4,19 s**, com ou sem
  `--guest_display_refresh_cap`. O vídeo dura 5,33 s.
- O vídeo anda um quadro por decode e não é lento: sem limite de taxa ele
  apresenta ~37 quadros/s (150 quadros até travar), mais que os 30 do arquivo.
  O laço de reprodução só termina no fim do arquivo (0x16660026) ou se o
  jogador apertar A/Start (0x82720150 → `+88` → flag `+12` do reprodutor).
- **Experimento:** atraso artificial em cada `NtReadFile` (patch temporário,
  `ab-teste/ski/kxdbg-io-delay.patch`), 45 s cada:

  | Atraso por leitura | Quadros | "GPU is hung" |
  |---|---|---|
  | 0 | 111 | 24 |
  | 2 ms | 133 | 24 |
  | 5 ms | **1031** | 0 |
  | 10 ms | **881** | 0 |

  Com leitura mais lenta o carregamento termina depois do vídeo e o jogo segue.

**Conclusão:** o jogo supõe que o vídeo de abertura já acabou quando ele termina
de carregar. No emulador, os arquivos vêm do disco do host e o carregamento
acaba ~3 s antes do que precisaria; a thread principal passa a usar o
dispositivo do D3D enquanto a de vídeo ainda o usa, e o ring da GPU se
corrompe. Não é um defeito de sincronização do emulador; é a velocidade de E/S
diferente da do console. Uma correção teria de simular a latência de leitura
do armazenamento do console (decisão de projeto, não feita).
