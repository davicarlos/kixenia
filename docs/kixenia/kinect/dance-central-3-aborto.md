# Dance Central 3: o aborto em 0x82311A94

Notas de 2026-11-22 sobre o aborto do Dance Central 3 (`default.xex` solto, imagem em `danccent3`; `.text` 0x822D0000). O jogo roda cerca de 21,8 s (quadro ~430 a ~480, conforme a rodada) e cai.

## O que se prova

- A instrução em **0x82311A94** é `stw r10, 0(0)` (palavra `0x91400000`, com `li r10, 1` logo antes): escreve 1 no endereço 0. O Xenia a reporta como violação de acesso de escrita em `0x100000000` (o endereço 0 do convidado). O console real cairia do mesmo jeito.
- Ela está na função **0x82311A68**, que guarda o argumento num global (0x82D6B804), chama 0x827FBC80 com o ponteiro 0x82B11A40 e então faz essa escrita.
- **Correção de uma leitura anterior desta nota:** 0x82313028, que chama 0x82311A68 (em 0x82313050), **não é um tratador de asserções, é o `main` do jogo**: recebe `(argc, argv, 0)` de **0x827FC5DC**, a função que lê a linha de comando e a divide em argumentos (espaço, tabulação e aspas). O endereço 0x82313010 e a linha 339, vistos antes, são de outra rotina e não têm relação com a queda. O ponto da queda é, portanto, **o fim do `main`**: a escrita no endereço 0 é como esse jogo termina; quando o `main` volta, o processo cai ali.
- O crash dump novo, com os deslocamentos da pilha, confirma a cadeia: `+58: 82313054` (retorno para o `main`) e `+C8: 827FC5E0` (retorno para quem chamou o `main`).

## O que se descartou

- **Áudio do Kinect.** O log mostra `Kinect: camera open, audio device not found` quando `kinect_audio_firmware_path` não está preenchido. Com o firmware informado (`$SystemUpdate/FFFE07DF00000001`) aparece `audio firmware running` e `audio device open`, e o jogo **cai igual** no quadro ~429. Não é o microfone.

## O que o log de depuração mostrou (`--log_level=3`, 2026-11-22)

- **A saída é um desligamento ordenado, sem chamada de saída do sistema.** Nenhuma chamada a `XamLoaderLaunchTitle`, `XamLoaderTerminateTitle` ou similar. A sequência final da thread principal é: libera mutantes, devolve a prioridade da thread (`KeSetBasePriorityThread` 16 → 0), `XamBackgroundDownloadSetMode(1)`, fecha handles, as threads de trabalho terminam por `ExTerminateThread`; só depois vem a escrita em 0. O `main` volta sozinho, no fluxo normal do jogo.
- **Acontece no mesmo tempo de relógio com o sensor ligado, não no mesmo número de quadros** (com a gravação do Kinect muda; ver abaixo). A saída acontece com `uptime_ms` ≈ 21.825 a 21.918 em todas as rodadas, enquanto o quadro varia (382 a 476) conforme a velocidade do emulador (o log de depuração deixa a execução mais lenta). Isso aponta para um limite de tempo do próprio jogo (por exemplo, um tempo sem jogador, sem sessão ou sem resposta de algo), e não para uma contagem de quadros.
- Antes da saída o jogo estava carregando texturas e renderizando normalmente. A última chamada de configuração é `ExGetXConfigSetting(3, 9)`, e `XNotifyPositionUI(2)` aparece ~1 s antes.
- Nenhuma das 3429 alocações físicas falha.

## Experimento com gravação do Kinect (2026-11-22)

Com `--kinect_replay_path=<gravação kinect_rec_aovivo2>` (3812 quadros de cor e de profundidade, cerca de 127 s) no lugar do sensor ligado, o jogo **sai mais tarde**: com `uptime_ms` ≈ **46.900** (quadro ~1369), contra ≈ 21.800 com o sensor. A gravação ainda tem quadros nesse ponto, então não é o fim dela. O log mostra `0 tracked` nos dois casos, de modo que a diferença não vem de um jogador rastreado visível no log. A saída depende, portanto, de **alguma coisa do fluxo do Kinect** (cadência, atraso, estado das câmeras ou um tempo sem dados), e não de um tempo fixo.

### Comparação das chamadas de Kinect (log de depuração, sensor × gravação)

| Chamada | Sensor ligado | Gravação |
|---|---|---|
| `PsCamDeviceRequest` | 4013 | 7250 |
| `XamVoiceGetMicArrayUnderrunStatus` | 8274 | 0 |
| `XamVoiceGetMicArrayAudioEx` | 2760 | 1 |
| `XamNuiCameraTiltReportStatus` | 78 | 0 |
| `XamNuiGetDeviceSerialNumber` | 1 | 0 |
| `XAudioRegisterRenderDriverMECClient` | sim | não |

Com o sensor o jogo lê o microfone o tempo todo (~125 leituras por segundo); com a gravação ele para de ler depois de uma chamada, ou seja, **trata o microfone como ausente** e o jogo vive mais (~46,9 s). Mesmo assim, com o firmware de áudio carregado e o microfone aberto, a saída com o sensor ficou no mesmo ponto, então o microfone, só, não explica os 21,8 s. Os códigos de `PsCamDeviceRequest` distintos são os mesmos nos dois casos (0, 27, 35, 24, 33, 13, 14, 25, 5, 36) e nenhum quadro de esqueleto traz jogador rastreado. **Ainda não há hipótese provada**; o que sobra a investigar é a rotina 0x82312690 do jogo.

### Com o rastreamento de funções ligado (build com `--enable-ftrace`, `--cpu_trace_mask=4 --cpu_trace_after_ms=8000`)

Com o rastreamento de chamadas ligado o convidado fica muito mais lento. Em 90 s o jogo chegou ao quadro **1012** (2,8 milhões de linhas de chamadas) e **não saiu**, enquanto sem rastreamento sai em ~21,8 s, quadro ~430. Portanto a saída **não é um limite de tempo de relógio puro nem uma contagem de quadros**: depende da relação entre o ritmo do convidado e o fluxo do Kinect (que continua em tempo real). Combinado com o experimento da gravação, a hipótese que melhor cabe é um **tempo ou contagem de quadros do Kinect sem jogador**, medido em dados do sensor. Não está provada.

### Rastreamento só da thread principal e experimento do xlrc

- Com `--cpu_trace_mask=4 --cpu_trace_thread=6 --cpu_trace_after_ms=9000` (build com `--enable-ftrace`) o jogo também **não saiu** em 70 s (quadro 1893), e o log dessa rodada **não tem** `NetDll_XNetStartup` nem `WSAStartup` (o jogo não chegou à etapa de rede), ao contrário das rodadas que saem, em que a rede inicia no quadro ~207 e a saída vem ~150 quadros depois.
- Depois da rede, a sequência da thread principal nas rodadas que saem é: `XamNotifyCreateListener(0xA7)`, `XamUserGetSigninInfo(0, 2)`, `XamGetLiveHiveValueA`, `NetDll_XNetGetTitleXnAddr` (o Xenia devolve ETHERNET|STATIC pelo System Link), `XMsgStartIORequest(0xF1, 0x800002, ...)` com overlapped e `xeRtlNtStatusToDosError 103 => 3E5` (o jogo vê a requisição pendente).
- **Experimento:** responder **sucesso** à mensagem 0x800002 do xlrc (em vez de `E_FAIL`) não muda nada: saída no mesmo ponto (quadro ~356, `uptime_ms` ≈ 22.070). A resposta do xlrc não é a causa.
- Ainda **não há causa provada**. O que separa as rodadas que saem das que não saem é passar ou não pela etapa de rede e login (`XamUserGetSigninInfo`, `XNetGetTitleXnAddr`), o que sugere que o jogo sai por algo dessa etapa (sessão, Live ou perfil), e não do Kinect em si.

### Rede desligada (opção nova `network_offline`)

Com `--network_offline=true` (sem link Ethernet, sem endereço, System Link desligado) e também só com `--systemlink_transport=off`, o jogo sai **igual** (quadros 390 e 398, `uptime_ms` 22.792 e 23.036). A rede, ligada ou desligada, não é a causa da saída.

### Registro das últimas chamadas (`--cpu_trace_ring`, build com `--enable-ftrace`)

O anel guarda as últimas chamadas de função de cada thread (sem gravar tudo no log) e o crash dump lista as da thread que cai, com o texto apontado por `r3` e `r4` quando é legível. Com ele o jogo **volta a sair** como sempre (~27 a 28 s de execução com o anel ligado). O que se leu nas últimas 80 mil chamadas da thread principal:

- A rotina `Run` (0x823126B0) é a inicialização e o desligamento do jogo (um motor Milo da Harmonix); o laço de quadros está dentro da chamada virtual de 0x82312D74 (objeto global em 0x82D14904, método do deslocamento 88).
- Cada quadro tem ~700 chamadas, marcado por `D3D(phys):Mesh`; o último laço termina por volta do índice 65.672 do anel, e depois vêm ~1500 chamadas de transição antes de a `Run` entrar no desligamento (0x82312D88).
- As chamadas com nomes de `splash` e `stream_end` que aparecem no fim do anel pertencem ao **desligamento** (destruição de objetos), não à causa da saída: uma leitura anterior desta nota as tratou como causa, e estava errada.
- Nenhuma mensagem de saída ou de erro legível aparece (`quit`, `exit`, `error`) antes do fim do laço; só `exit_controller_mode`, `enter_controller_mode`, `has_skeleton`, `num_tracked_skeletons`, `voice_control_enabled`, `joypad_connect` e `speech_reco` surgem na criação de símbolos, e não se sabe se isso é antes ou depois do fim do laço.
- **Ainda não há causa provada.** A decisão de sair está dentro de uma das funções do último quadro (família 0x8252xxxx e 0x8231CCB0), que não foram lidas.

### O que muda no último quadro (comparação com os quadros normais, 8 quadros de ~700 chamadas)

- No trecho depois do último marcador `D3D(phys):Mesh` aparecem **67 funções que nunca aparecem nos quadros anteriores**. O ponto de partida delas é 0x824B2EC8, chamada de **0x824B32C0** (índice ~65.841 do anel). Essa função roda todo quadro (pelo atalho 0x82313778) e normalmente sai cedo; no último quadro ela segue até o fim.
- **0x824B32C0** é o laço de execução de uma **tarefa** do motor (`Task`, objeto com estado em `+56`, fila de itens em `+68`, objeto de espera em `+52` e tempo de execução medido com `mftb`). Quando a fila de `+68` esvazia, ela termina a tarefa chamando **0x824B2EC8** (parar/concluir a tarefa), que avisa o objeto de `+88` pela tabela virtual e zera o estado.
- Em seguida entra a família **0x8252A290/0x8252A420** e as chamadas a 0x8231CCB0 e 0x827DEAC8 (despacho de mensagens) por ~1500 chamadas, e a `Run` vai para o desligamento. Ou seja, **o fim do laço principal acompanha o término de uma tarefa do motor**: quando ela acaba, o jogo encerra em vez de seguir adiante.
- Isso aponta para uma **condição de saída vinda do próprio script do jogo** (os scripts Milo do pacote `gen\main_xbox_*.ark`, em formato compilado `.dtb`): a tarefa é uma sequência de script cuja conclusão leva à saída. Qual script e qual condição (por exemplo uma verificação de jogador, de sessão ou de conteúdo) **não foi lido**: exigiria extrair e decodificar os `.dtb` do `.ark`.

## O que não se prova

- **Por que o `main` volta.** O jogo decide encerrar cerca de 21,8 s depois de abrir, no mesmo instante em que a thread de entrada 0x82310C80 (carrega `grammar\en-us\*.cfg`, a gramática de voz) e a `Bink Snd` terminam. Pode ser um pedido de saída (notificação do sistema, perfil, Live, atualização) ou uma falha de inicialização que o jogo trata saindo. Nenhuma cadeia de texto de erro foi encontrada na pilha nem nos registradores.
- **O app 0xF1 é o `xlrc.xex`** (tabela de apps de sistema do xam 17559, 0x815F9290; tratador 0x8198B8F0): a biblioteca XLRC que o jogo traz (`XLRC: 2.0.21173.0`) manda mensagens a ele. O tratador despacha 0x800001 a 0x800005 para 0x8198BF78, 0x8198BA50, 0x8198BAA0, 0x8198BAF0 e 0x8198BB40. A **0x800002** (a do jogo, logo depois de `XNetStartup` e `WSAStartup`, quadro ~210) pergunta a 0x8168AF28, que é o bit 2 do halfword em 0x8E03860A (na página que o kernel mantém zerada aqui) e, com o bit zerado e a primeira palavra do buffer em 0, **falha com `E_FAIL` (0x80004005)**; com a palavra diferente de 0 segue para 0x81A32C10, que não foi lida. O Xenia respondia "app indefinido" (`E_INVALIDARG`); agora responde `E_FAIL` nesse caso, e o jogo sai **igual**, no quadro ~376: a resposta a essa mensagem não é o motivo da saída.
- Nenhuma abertura de arquivo falha nos últimos ~2 s antes da saída (a thread da gramática de voz abre `grammar\en-us\*.cfg` com sucesso).

## Contexto do log

`update:\gen`, `update:\Database.xmplr`, `update:\NuiIdentity.bin.be` e `UPDATE:\nuisp1033` não existem (dispositivo de atualização ausente). A mensagem do app 0xF1 ficou sem tratador.

## Como seguir

O que falta é saber **qual limite de tempo** do jogo expira (~12 s depois de o jogo abrir). Como o relógio do convidado vem do relógio real, só se muda isso mudando o que o jogo espera: um jogador rastreado pelo Kinect, uma sessão de perfil ou uma resposta de rede. O passo seguinte é achar no código do jogo, dentro da rotina que o `main` chama (0x82312690), a comparação com um tempo de cerca de 10 a 20 s e ver o que ela espera.

(Plano anterior, mantido:)

Descobrir quem manda o jogo sair: observar as notificações (`XNotifyGetNext`) e os eventos do sistema entregues ao título nos últimos segundos, ou os resultados das chamadas de rede e perfil que o jogo faz logo antes. Com o `main` encerrando de propósito, o ponto é uma condição de saída, não uma falha do emulador.

## Os scripts do jogo (`gen/main_xbox.hdr` + `main_xbox_N.ark`)

Para ver se a saída vem de um script, o formato foi decodificado (leitura somente dos arquivos do jogo; nenhuma chave externa é usada, a semente de cada cifra é o primeiro dword do próprio arquivo).

**Provado (decodificado e conferido):**
- `main_xbox.hdr` (333686 B) é cifrado com um gerador de Park-Miller (multiplicador 0x41A7, módulo 0x7FFFFFFF) semeado pelo primeiro dword; o byte do fluxo é o byte baixo do estado. Depois de decifrado o formato é a versão 6: 10 partes (`gen/main_xbox_0..9.ark`, tamanhos u32), blob de strings (128460 B), 12954 deslocamentos de string e **180638 entradas** (deslocamento u64 global, nome, pasta, tamanho, tamanho expandido). O parser consome o arquivo até o último byte.
- Os `.dtb` (246 arquivos, 230 com conteúdo) usam a mesma cifra e são árvores de nós (tipos 0..6, 7..9 com 4 bytes de carga, 0x10 vetor, 0x11 comando, 0x12 texto, 0x13 propriedade, 0x20..0x25 diretivas). Os 230 decodificam sem sobras.
- Nos scripts decodificados **não existe nenhum comando que encerre o jogo** (sem exit/quit/shutdown do aplicativo; só `exit_party_mode`, `game_restart` e telas de confirmação). Em `config/gen/kinect.dtb`: `(speech (enabled TRUE) ...)`. A tela de título só depende de `saveload_mgr`, `speech_mgr`, `platform_mgr`.

**Conclusão:** a decisão de encerrar não está nos scripts; é nativa (no executável), como o resto do laço. Os scripts só descrevem as telas. Logo a causa continua não provada, e o caminho que sobra é seguir o código nativo da tarefa 0x824B32C0 (que objeto ela executa) ou o carregamento de voz (thread 0x82310C80), sem inventar retornos.

Ferramentas (fora do repositório): `~/Documentos/Projeto/ab-teste/{hdr_dec,ark_parse,ark_extract,dtb2txt}.py`.

## Leitura do executável em tempo de execução (2026-11-24)

Imagem carregada lida para um diretório fora do repositório; a memória do jogo em execução foi lida por `/proc/PID/mem` (base do convidado 0x100000000) e a pilha da thread principal foi amostrada a cada 4 ms (ferramenta temporária, não commitada). Correções às notas acima e o que ficou provado:

- **A thread 0x82310C80 não carrega gramática.** Ela cria um ouvinte de notificações (`XamNotifyCreateListener`), bombeia `XNotifyGetNext` e, ao ver `0x0006001A`, chama `XamShowNuiGuideUI`. Ela só termina porque o `Run` zera o flag 0x82D5C790 depois de voltar: é consequência da saída, não causa. A `Bink Snd` provavelmente também.
- **O `Run` (0x823126B0) chama uma única vez o slot 88 do objeto *(0x82D14904)** (= 0x82EE3A00, vtable 0x820B4F94, slot 88 = 0x82705F90) em 0x82312D74. Ao voltar, vai direto para o desligamento. Esse slot é a inicialização e execução do app inteiro; **não há laço nem flag de saída nele**. Ele registra três sinks de evento (`connection_status_changed`, `disk_error`, `kinect_guide_gesture`), chama 0x8262F2D8(this), depois procura a propriedade `augmented_photo` em `ui`, cria um objeto com 0x824B5080 e guarda o resultado de um cast em this+184.
- **0x8262F2D8 não é o laço de quadros.** É uma inicialização grande (lê `[ui.cam]`, cria subsistemas) e termina com `Handle(init)` (0x824BBDD0) enviado ao próprio app: os ~15 s de execução são o tratador DTA de `init`, que roda scripts por `TaskMgr::Start` síncronos (0x8266D200) aninhados, com a `Task::Run` (0x824B32C0) dentro. Quando ele volta, tudo é linear até o desligamento.
- **O fim de 15 s é normal para o fluxo do jogo**: a última coisa que roda é a criação do objeto em 0x827060E4 (uma Task de ~30 ms), e em seguida o 0x82705F90 retorna. O `Run` desliga e, depois que todas as threads terminam, o jogo escreve no endereço 0 em 0x82311A94 (função 0x82311A68, que registra o filtro 0x82311A40 e provoca a falha de propósito) e o Xenia relata a violação de acesso. **Essa escrita é a asserção de saída do jogo, não a causa**: ela vem depois do desligamento.
- **Nenhum import do sistema foi alcançado** nas pilhas nem nas funções lidas; a decisão não está num retorno de kernel ou xam visto até aqui.
- O tempo da saída varia por execução (13,6 a 21,8 s medidos).

**Ainda não provado:** por que o tratador de `init` termina cedo. Hipótese mais forte (SUPOSTO): um comando DTA do `init` falha ou devolve erro e o laço de comandos (0x824BC7F4 → 0x824B1510) o ignora, abortando em silêncio uma sequência que deveria ficar presa no laço final; a segunda é uma propriedade de configuração vazia. Próximo passo: registrar o retorno de cada 0x8266D200 e o tipo do resultado de cada 0x824BBDD0 (tipo 6 = erro).

## Registro das chamadas de `Handle`/`Start` (2026-11-25)

Medido com um gancho temporário na entrada e saída das funções (compilação com `--enable-ftrace`, patch não commitado). O rastro completo de chamadas é lento demais (~1000×) para chegar ao fim da inicialização, então só foram registradas as funções abaixo.

- `0x82705F90` (slot 88) é chamado no quadro 361 e **retorna** no quadro ~440, com r3 = ponteiro para um objeto (`[r3]` = 0x82062438, 0x82062488). A inicialização dura ~80 quadros, não ~15 s.
- `Handle` (`0x824BBDD0`) devolve `{valor, tipo}` em r3. Tipo **6 é `kDataUnhandled`** (não tratado, passa ao próximo tratador); não é erro. Muitas chamadas devolvem `{0, 6}` e isso é o caminho normal.
- O `Handle(init)` do app (lr `0x8262EEDC`, objeto `0x82EE3A00`) recebe o array `{ui my_init ...}` e devolve o inteiro 0 (tipo 0).
- Depois do retorno de `0x82705F90` há mais dois `Handle` com o array `{screen_change ...}`, ambos devolvem `{0, 6}`; ~70 quadros depois chega a escrita de aborto em `0x82311A68`.
- Uma instância antiga do emulador, esquecida em segundo plano, escrevia no mesmo log e contaminou as primeiras execuções; o `pkill` precisa de `-9`.

Não provado: por que o jogo não fica no laço principal depois de `screen_change`. Os `Handle` devolvem o esperado pelo padrão Milo; a causa mais provável continua fora dos imports de sistema.

## Escala do tempo do convidado (2026-11-27)

Depois da correção de 50 divergências do kernel e do xam nesta data (commits até `8a79e654d`), a saída continua igual (~21,9 s, quadro ~448). Com `--time_scalar=0.5` (relógio do convidado à metade) o jogo sai no **quadro 754** e com **17,5 s** de relógio real; com 1,0, no quadro 448 e 21,9 s. A saída não é um número fixo de quadros nem um tempo fixo do convidado: muda com a relação entre o tempo do convidado e o tempo real, o que é coerente com as rodadas lentas (rastreamento) que não saíram. Continua não provado o que é comparado.

## Gancho nas tarefas do motor (2026-11-27)

Gancho temporário (não commitado) na entrada de `0x824B2EC8` (concluir tarefa), `0x8266D200` (`TaskMgr::Start`) e `0x82705F90` (slot 88), registrando argumentos e textos do objeto.

- **É uma corrida.** Com o gancho pesado (texto de dois níveis de cada objeto em cada chamada) a thread principal fica mais lenta durante o carregamento dos `.milo` (quadro ~323) e o jogo **não sai** em 45 s (quadro 1238), como nas rodadas com rastreamento. Com o gancho leve (só o nome) ele sai como sempre (quadro 435).
- **A última coisa carregada é `ui/augmented_photo.milo`** (quadro ~369), na mesma sequência de `ui/cursor.milo`, `flow/nav_player.milo`, `ui/common.milo` e `ui/movie_overlay.milo`. É a propriedade `augmented_photo` que o slot 88 procura no fim; depois dela o slot 88 volta e a `Run` desliga.
- O slot 88 chama `0x8262F2D8(this)` (inicialização com `Handle(init)`) e em seguida `0x82758A28(this+196)`; a `Run` (`0x823126B0`) não tem laço depois do slot 88 (`0x82312D78` em diante é só desligamento). Logo, no console o slot 88 não pode voltar durante o jogo: o laço de quadros tem de estar dentro dele ou das tarefas que ele dispara.
- Perto da saída não há erro de E/S, notificação ou evento de sistema no log; todas as threads estão bloqueadas normalmente.

Próximo passo: ler `0x82758A28` e o fim de `0x8262F2D8` para achar onde o console fica preso (um laço ou uma espera) e qual condição, dependente de tempo, o emulador satisfaz cedo demais.
