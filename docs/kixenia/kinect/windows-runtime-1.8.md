# Kinect for Windows Runtime 1.8 (x64): como o Windows fala com o sensor

Engenharia reversa somente leitura dos pacotes `KinectDrivers-v1.8-x64.WHQL.msi` e `KinectRuntime-v1.8-x64.msi`, extraídos em `~/Documentos/Projeto/kinect-win`. Nada foi executado. As ferramentas foram `llvm-objdump`, `llvm-readobj`, `strings` e scripts `python3 -I`. O objetivo é comparar com o que o Kixenia faz.

Relacionado: [kinect-sdk-windows](kinect-sdk-windows.md) (enums e constantes da API), [kinect-er-usb-e-protocolos](kinect-er-usb-e-protocolos.md), [kinect-audio-firmware-e-cemd](kinect-audio-firmware-e-cemd.md).

**Convenções**
- Os endereços são **RVAs**:
  - `kinectcamera.sys`: ImageBase 0x10000. O disassembler mostra VA = RVA + 0x10000.
  - `Kinect10.dll`: ImageBase 0x180000000.
  - `KinectManagementService.exe`: ImageBase 0x140000000.
- **[PROVADO]**: lido direto do binário (instrução, constante, string ou tabela).
- **[DEDUÇÃO]**: conclusão a partir de indícios. Pode estar errada.
- Segredos (chaves, certificados embutidos, tabelas de cripto) **não** foram copiados. A seção 5 descreve só o fluxo.

---

## 0. Resumo

| Componente | PID (VID 045E) | Interface | Quem fala com ele | Como |
|---|---|---|---|---|
| Câmera (cor, IR, profundidade) | 02AE (Xbox), 02BF (K4W) | MI_00 ou o dispositivo inteiro | `kinectcamera.sys` (KMDF 1.9) | ISO IN, URBs montadas à mão; IOCTLs `0x2200xx`; quadros por `ReadFile` |
| Motor do modelo 1414 | 02B0 (e 02AF) | dispositivo | WinUSB, a partir de `Kinect10.dll` | control transfer vendor (0x40/0x31, 0xC0/0x32) |
| Áudio no bootloader | 02AD (Xbox), 02BE (K4W) | dispositivo | WinUSB, a partir do `KinectManagementService.exe` | bulk: envio do `UAC.BIN` (magic 0x06022009, cmd 3/4) |
| Matriz de áudio com o firmware rodando | 02BB, 02C3 | MI_00 | WinUSB, a partir de `Kinect10.dll` e do serviço | bulk CEMD (0x06022009): motor 0x803B, status 0x8032, LED 0x10 |
| Microfones (áudio) | 02BB, 02C3 | classe de áudio | `usbaudio` do Windows + `KinectAudio10.dll` (DMO AEC) | endpoint de captura (`KSCATEGORY_CAPTURE`) |
| Security Control | 02BB, 02C3 | MI_01 | WinUSB, a partir de `Kinect10.dll` | control transfer vendor/interface 0x41 (OUT) e 0xC1/0x89 (IN, polling) |

O **esqueleto roda no PC**, dentro de `Kinect10.dll`. A DLL traz uma floresta de decisão de 25,5 MB embutida como recurso: 3 árvores de 2^20−1 nós e 31 classes de partes do corpo. O sensor só manda profundidade crua de 11 bits e cor.

---

## 1. Pilha de dispositivos USB (INFs)

[PROVADO] pelos INFs (`Driver_*_inf`, todos com `ClassGuid {3A0339CD-B5F0-421C-8661-F243EEF1528C}`, classe "Kinect for Windows", DriverVer 1.6.0.476):

| INF | Hardware IDs | Driver | DeviceInterfaceGUID |
|---|---|---|---|
| `kinectcamera.inf` | `PID_02AE`, `PID_02AE&MI_00`, `PID_02BF`, `PID_02BF&MI_00` | `kinectcamera.sys` (`KmdfService = KinectCamera`, KMDF 1.9) | registrada pelo próprio driver: `{00873FDF-61A8-11D1-EF5E-00C04F2D728B}` (RVA 0x94E0, passada a `WdfDeviceCreateDeviceInterface` em 0x2D248) |
| `kinectdevice.inf` | `PID_02AF`, `PID_02B0` | WinUSB | `{E4CFCB17-3651-4BDA-8607-528812E60503}` (com `ResetPortEnabled` e `CyclePortEnabled` = 1) |
| `kinectaudio.inf` | `PID_02AD`, `PID_02BE` | WinUSB | `{F9DBE212-F689-4fdf-A75D-532E951FBD0A}` |
| `kinectaudioarray.inf` | `PID_02BB&MI_00`, `PID_02C3&MI_00` | WinUSB | `{F9DBE212-…}` (a mesma do áudio) |
| `kinectsecurity.inf` | `PID_02BB&MI_01`, `PID_02C3&MI_01` | WinUSB | `{69151671-6D3C-403E-B3D7-48438FB6F6CE}` |

- O INF da câmera grava `HKR,"Parameters","MaximumTransferSize",0x10001,65536`. **[PROVADO]** o `kinectcamera.sys` não lê esse valor: as únicas strings UTF-16 do binário são `KmdfLibrary` e `KinectCameraDebugLevel`. A única leitura de registro (`WdfDriverOpenParametersRegistryKey` em 0x2C202, depois `WdfRegistryQueryULong` em 0x2C230) é do nível de debug. [DEDUÇÃO] O valor é herança de modelo. O driver monta URBs de 32 pacotes × wMaxPacketSize, o que cabe em 64 KB.
- **Os 7 GUIDs registrados** [PROVADO]: `Kinect10.dll` guarda uma tabela em RVA 0x1B20–0x1B80: hub USB `{F18A0E88-…}`, Device, Audio, `KSCATEGORY_CAPTURE {65E8773D-…}`, Camera, `{C3B5F022-…}` e Security. Um laço registra os 7 com `RegisterDeviceNotificationA` (DEV_BROADCAST_DEVICEINTERFACE, tamanho 0x20, tipo 5) em 0xC81F9–0xC8258, para o hot-plug.
- **Descoberta dos dispositivos** [PROVADO]: `Kinect10.dll` usa `SetupDiGetClassDevs` e `SetupDiEnumDeviceInterfaces`. As cópias dos GUIDs que o código usa ficam em RVA 0x21128–0x21158 e 0x230B0. Em 0xA87B1–0xA8A46 a DLL procura, em sequência, Device+Audio (motor), Camera, `KSCATEGORY_CAPTURE` (endpoint do microfone) e Security.
- **Topologia por hub e tipo de dispositivo** [PROVADO] em 0xC189E–0xC1A01:
  - percorre o hub pai com `IOCTL_USB_GET_NODE_INFORMATION` (0x220408) e `IOCTL_USB_GET_NODE_CONNECTION_INFORMATION_EX` (0x220448);
  - aceita VID 045E com PID 02AE, 02BF, 02AF, 02B0, 02BB, 02C3, 02AD e 02BE (0xC1941–0xC199F);
  - com hub **045E:02C2** e PID em {02BF, 02BE, 02C3}, grava **tipo 3** (0xC19F1). Com hub 02C2 e qualquer outro PID da lista, grava **tipo 2** (0xC19CD);
  - com hub **0409:005A** (NEC), grava **tipo 1** (0xC19D5–0xC19F9).
  - Logo: tipo 1 = 1414, tipo 2 = 1473 e tipo 3 = Kinect for Windows. O motor usa esse tipo (seção 3.4).
  - Os ajustes de câmera "UVC" só existem no tipo 3: o escritor de registradores (0xC3000) devolve `E_NOINTERFACE` (0x80004002) se `tipo != 3` (`cmpl $0x3, 0x8(%r12)` em 0xC3040).
- **Troca de PID depois do firmware** [PROVADO no serviço e no classificador; a ordem temporal é DEDUÇÃO]. O tratador de chegada de dispositivo do serviço (0x553F–0x5826) testa o caminho com `wcsstr`:
  - `USB#VID_045E&PID_02AD#` ou `…02BE#` → `CAudioDownload::UpdateDevice` (0x55D6–0x55E1), que envia o firmware;
  - `…02BB&MI_00#` cujo pai é `VID_0409&PID_005A` → só marca o dispositivo (0x56D1 → 0x582B);
  - `…02BB&MI_00#` cujo pai é `VID_045E&PID_02C2` → `SetLedOnDevice` (0x578B → 0x5826) e marca;
  - `…02C3&MI_00#` → `SetLedOnDevice` (0x5800 → 0x5826) e marca.
  - Ou seja, o serviço trata 02AD/02BE como bootloader e 02BB/02C3 como o dispositivo com o firmware rodando. O 02BB aparece atrás dos dois hubs do Xbox (1414 e 1473), e o `Kinect10.dll` agrupa 02C3 com 02BF/02BE (tipo 3). Daí: **02AD → 02BB** (1414 e 1473) e **02BE → 02C3** (K4W).
  - Não há uma espera explícita pelo novo PID depois do comando 4: `CAudioDownload::Run` fecha o dispositivo (0x40B5 → 0x10D80), e a troca chega como um novo evento de PnP.
- O serviço também conhece os caminhos `…02BF#`, `…02AE#`, `…02B0#`, `USB#VID_0409&PID_005A#` e `USB#VID_045E&PID_02C2#` (strings UTF-16 do `KinectManagementService.exe`).

---

## 2. `kinectcamera.sys` (KMDF 1.9, "KMDF Driver For Microsoft NUI Camera", 1.6.0.476)

### 2.1 A tabela do WDF
- Imports só de `WDFLDR.SYS` (`WdfVersionBind`/`Unbind`) e poucos de `ntoskrnl` e `HAL`.
- Todas as chamadas do WDF são `call [rip+X]` para uma tabela estática em RVA **0x2A480**. O `WdfDriverGlobals` fica em RVA 0x2B108.
- Índice = (X − 0x2A480)/8, na ordem do `wdffuncenum.h` do KMDF 1.9. A base foi validada por cinco chamadas coerentes com os argumentos:

| Índice | Função | Onde | Por que confere |
|---|---|---|---|
| 116 | `WdfDriverCreate` | 0x2E810, no INIT | |
| 360 | `WdfUsbInterfaceSelectSetting` | 0x470 | params Size 0x10, Type 0x11 (`…SelectSettingTypeSetting`) |
| 333 | `WdfUsbTargetDeviceSendControlTransferSynchronously` | 0x5DE | com setup packet |
| 356 | `WdfUsbTargetPipeFormatRequestForUrb` | 0x52B2 | logo após montar uma URB |
| 77 | `WdfDeviceCreateDeviceInterface` | 0x2D248 | com o GUID da câmera |

- Outros índices usados:
  - 322–325 e 330: criação do alvo USB e `SelectConfig`;
  - 341: `PipeGetInformation`;
  - 342: `IsInEndpoint`;
  - 345: `SetNoMaximumPacketSizeCheck`;
  - 353: `PipeResetSynchronously`;
  - 358 e 365: endpoints do interface;
  - 366: `WdfUsbTargetPipeWdmGetPipeHandle`;
  - 386: `WdfUsbInterfaceGetNumSettings`;
  - 337: `CyclePortSynchronously`;
  - 318–320: timers;
  - 152, 154, 158, 165 e 281: filas.

### 2.2 Transferências: isócronas, URB montada à mão
[PROVADO] Em 0x518C–0x52B2 (montagem da URB) e 0x567D–0x5889 (alocação):
- `WdfUsbTargetPipeGetInformation` dá o `MaximumPacketSize` (r12d ← offset +4 da estrutura).
- A URB tem 0x218 bytes. `Function = 0x000A` (**URB_FUNCTION_ISOCH_TRANSFER**, em 0x5254), `PipeHandle` vem do idx 366 e `TransferFlags = 5` (`USBD_TRANSFER_DIRECTION_IN | USBD_START_ISO_TRANSFER_ASAP`, em 0x5273).
- `NumberOfPackets = 0x20` (+0x84). Um laço de 32 iterações em 0x528E preenche `IsoPacket[i].Offset = i × MaxPacketSize`.
- A URB vai na request por `WdfUsbTargetPipeFormatRequestForUrb` (idx 356). Cada URB é um `WdfMemoryCreate` com tag **'NUIC'** (0x4349554E, em 0x5806).
- São **32 URBs por stream**: o laço termina em `cmp $0x20` em 0x5885.
- São dois streams, cada um com sua rotina de conclusão: índice 0 → 0x4B50 e índice 1 → 0x53C0 (0x5314/0x5322).
- **Endpoints** [PROVADO] em 0x2BE96–0x2BF33 (e na cópia 0x2C0BA–0x2C142):
  - o driver percorre os pipes configurados (idx 358 e 365), guarda só os isócronos (`PipeType == 2`) de entrada (idx 342);
  - o endpoint **0x81** vai para `ctx+0x60`, com o MaxPacketSize em `+0x39A4`;
  - o endpoint **0x82** vai para `ctx+0x58`, com o MaxPacketSize em `+0x39A8`.
  - O stream 1 inicia o alvo de `+0x58` (0x50C3) e o stream 0 o de `+0x60` (0x4FC6). O IOCTL de início da profundidade (0x22001C) inicia o stream 1 (0x6518 → 0x4F20 com edx=1). Então **0x82 é a profundidade e 0x81 é a cor/IR**, igual ao libfreenect e ao Kixenia.
- **Abertura dos streams pelo modo usuário** [PROVADO]:
  - `EvtDeviceFileCreate` (0x2D7D0) lê o número no fim do nome do arquivo (0x2D470–0x2D584) e usa como índice de `WdfUsbInterfaceGetConfiguredPipe`;
  - o pipe vai para o contexto do arquivo, com `SetNoMaximumPacketSizeCheck`;
  - o `Kinect10.dll` abre `<caminho da interface>\PIPE00` para cor e IR (índice 1 em 0xC0F26) e `…\PIPE01` para a profundidade (`StartDepthStream` passa 2 em 0xC0B8E). As strings ficam em RVA 0x230C0 e 0x230C8.
- **Não há bulk** na câmera. Os controles vão pelo endpoint 0.

### 2.3 Protocolo de controle da câmera ("GM"/"RB")
[PROVADO] O helper 0x4E4 envia por `SendControlTransferSynchronously` com setup **bmRequestType 0x40** (OUT, em 0x58A) ou **0xC0** (IN, em 0x586), **bRequest 0, wValue 0, wIndex 0**. O timeout vem de um parâmetro em ms (`imul -10000`).

Cabeçalho do comando: `'GM'` (0x4D47) + nº de palavras + comando + tag. A tag é incrementada em `dev+0x6A8`. Os montadores de comando:

| RVA | Comando | Payload (palavras de 16 bits) | O que é |
|---|---|---|---|
| 0x670 | 0x16 | 5 palavras, a primeira é o ParamID (chamado com 0x40 em 0x2811) | parâmetros de algoritmo (registro cor-profundidade). Igual ao libfreenect |
| 0xB74 | variável, chamado com 3 (0x30AB) | (reg, valor) | **escrita de registrador** (cmd 3) |
| 0x720, 0x7B4 | variável | 1 ou 3 palavras | leitura e outros. O 0x7B4 é chamado com cmd 0x22 em 0x1F94 |
| 0x858 | 0x96 | (1, end, val) | escrita indireta em endereço de 16 bits |
| 0x900 | 0x96 | (1, 0xFF82, v) | janela indireta |
| 0x9A0 | 0x96 | (2, 0xFF80, a, 0xFF81, b) | janela indireta |
| 0xA58 | 0x96 | (1, 0xFF83, v) | janela indireta |
| 0x22A0 | do usuário | até 0xFC palavras | **passthrough** de comando cru (IOCTL 0x22003C) |

- **Resposta e pacotes** [PROVADO] em 0x3D55–0x3DF8: começam com `'RB'` (0x4252). O tipo do pacote é comparado com:
  - 0x7100, 0x7200 e 0x7500: profundidade (início, meio, fim);
  - 0x8100, 0x8200 e 0x8500: cor (início, meio, fim);
  - 0xDEAD, 0xF31F e 0xFADE: marcadores especiais. O emulador não os trata.
- **Máquina de estados e roteiros** [PROVADO]:
  - Os IOCTLs não escrevem registradores direto. Cada um aponta `ctx+0x80` para um **roteiro** de códigos de estado (bytes terminados em 0) e chama a máquina de estados 0x23C8. Por exemplo, 0x33E4 usa o roteiro de RVA 0xA380.
  - Cada estado envia um comando GM. A escrita de registrador (cmd 3) passa por 0x30AB → 0xB74. O valor vem de um de três caminhos:
    - `0x24EC` grava **1** (`r14w`, com r14 = 1 em 0x2409);
    - `0x30A5` grava **0** (`r12w`, com r12 = 0);
    - `0x2543` e `0x295F` gravam o valor carregado antes.
  - Roteiros em `.data` (RVA 0xA380–0xA39B):

| RVA | Usado por | Códigos de estado | O que fazem |
|---|---|---|---|
| 0xA380 | near mode on (0x220068 → 0x33E4) | 13 44 3C | 0x15 ← 7; 0x2EF ← 0; fim |
| 0xA384 | near mode off (0x22006C → 0x3428) | 46 45 3C | 0x15 ← 0x1E; 0x2EF ← 0x190 (400); fim |
| 0xA388 | início da profundidade (0x22001C → 0x346C) | 10 1E 11 12 3B 0F 3C | 0x06 ← 0; 0x12 ← 3; 0x13 ← 1; 0x14 ← 0x1E; 0x105 ← 0; 0x06 ← 2; fim |
| 0xA390 | fim da profundidade (0x220020 → 0x34B0) | 10 3C | 0x06 ← 0; fim |
| 0xA394 | projetor ligado (0x22007C → 0x34F4) | 4A 48 | comando GM **0x86** com payload 1; fim |
| 0xA398 | projetor desligado (0x220080 → 0x3538) | 49 48 | comando GM 0x86 com payload 0; fim |

  - O início da profundidade segue exatamente a ordem do libfreenect: 0x105=0, 0x06=0, 0x12=3, 0x13=1, 0x14=30, 0x06=2.
  - Códigos de estado decodificados da cadeia de comparações em 0x2439, 0x276C, 0x2AF7 e 0x2D9E:
    - 0x0F → 0x06 ← 2; 0x10 → 0x06 ← 0; 0x11 → 0x13 ← 1; 0x12 → 0x14 ← 0x1E; 0x13 → 0x15 ← 7;
    - 0x15 → 0x17 ← 0; 0x18 → 0x05 ← 3; 0x1E → 0x12 ← 3; 0x20 → cmd 0x16 ParamID 0x40;
    - 0x3B → 0x105 ← 0; 0x3C, 0x3D e 0x48 → fim;
    - 0x43 → 0x47 ← 0; 0x44 → 0x2EF ← 0; 0x45 → 0x2EF ← 0x190; 0x46 → 0x15 ← 0x1E;
    - 0x49 / 0x4A → cmd 0x86 com 0 / 1.
- **Todas as escritas de registrador** [PROVADO, valores corrigidos pelos três caminhos acima]. Os nomes são do libfreenect [DEDUÇÃO]:

| Reg | Valores | Libfreenect |
|---|---|---|
| 0x05 | 0, 1, 3 | cor: parar, iniciar Bayer/YUV, iniciar IR |
| 0x06 | 0, 2 | profundidade: parar, iniciar 11 bits |
| 0x0C | 0, 1, 5 | formato da cor |
| 0x0D | 1, 2 | resolução da cor |
| 0x0E | 0x0F, 0x18, 0x1E | fps da cor |
| 0x12 | 3 | formato da profundidade (11 bits empacotado) |
| 0x13 | 1 | resolução da profundidade (640×480) |
| 0x14 | 0x1E | 30 fps da profundidade |
| 0x15 | 7 (near), 0x1E (normal) | parte do near mode |
| 0x17 | 0 | espelho da profundidade desligado |
| 0x19 | 1 | IR e alta resolução, sem nome |
| 0x1A | 2 | IR e alta resolução, sem nome |
| 0x1B | 0x0F | IR e alta resolução, sem nome |
| 0x47 | 0 | espelho da cor desligado |
| 0x105 | 0 | auto-ciclo do projetor desligado |
| **0x2EF** | **0 (near), 0x190 = 400 (normal)** | par do 0x15 no near mode |

- **Registrador 0x2EF** [PROVADO o uso; nome é DEDUÇÃO]: só é escrito pelos roteiros de near mode. Fica 0 com near ligado e 400 com near desligado, sempre junto com 0x15 (7 ou 30). [DEDUÇÃO] É um limite do processamento de profundidade no sensor que o near mode zera. O par 0x15/0x2EF bate com o que o libfreenect usa no near mode do K4W. O nome real não aparece em nenhum binário.

### 2.4 Leitura dos parâmetros e a tabela de profundidade **no kernel**
- [PROVADO] Em 0xD3B–0xD5C, do bloco de parâmetros fixos:
  - +0x5C `dcmos_emitter_dist` → `dev+0x398C`;
  - +0x60 `dcmos_rcmos_dist` → `+0x3990`;
  - +0x64 `reference_distance` → `+0x3980`, **truncada para inteiro** com `cvttss2si`;
  - +0x68 `reference_pixel_size` → `+0x3988`.
  - O `const_shift` (palavra) fica em `+0x6BC` (0x1181).
- [PROVADO] O driver monta uma **tabela de 2047 entradas, de disparidade para mm** em `dev+0x960` (0x1000 bytes, entrada 0 = 0).
  - Normal: função 0x7C44. Near: 0x7D5C.
  - Para i = 1…2047: `x = (i − 4·const_shift) · 0,25 · ref_pixel_size` e `mm = 10 · (Z + x·Z/(B − x))`, com Z = ref_distance inteiro e B = dcmos_emitter_dist.
  - **Só grava valores dentro do alcance**: 800–4000 mm no normal (constantes em RVA 0x9B98 e 0x9BA0) e 400–3000 mm no near (RVA 0x9BA8 e 0x9BB0). Fora disso a entrada fica 0. O 10,0 está em 0x9B88 e o 0,25 em 0x9B90.
  - A fórmula é a do libfreenect, **mas sem o desconto de 0,375** que o libfreenect (e o Kixenia) aplicam.
- [PROVADO] A tabela vai para o modo usuário pelo IOCTL **0x22000C** (copia 0x1000 bytes de `+0x960`, em 0x2DB67). O `Kinect10.dll` lê essa tabela na abertura (0xC0022) e de novo após ligar ou desligar o near mode (0xC2253 e 0xC2353).

### 2.5 Modos de imagem e tamanhos de quadro
[PROVADO] Em 0x3A50–0x3AE9 o modo da cor fica em `dev+0x3C`, e o tamanho do quadro com cabeçalho de 0x20 bytes vai para `+0x39B0`. A profundidade fica em `+0x39B8` (0x3AF0).

| Modo | Tamanho | Conteúdo [DEDUÇÃO pelo tamanho] |
|---|---|---|
| 0 | 0x4B020 | 640×480 Bayer de 8 bits |
| 2 | 0x5F520 | 640×488 IR de 10 bits empacotado |
| 3 | 0x96020 | 640×480 YUV de 16 bits (UYVY) |
| 4, sub 1 | 0x140020 | 1280×1024 Bayer |
| 4, sub 2/3 | 0x12C020 | 1280×960 Bayer |
| 5 | 0x190020 | 1280×1024 IR de 10 bits |
| profundidade | **0x67220** | 640×480 × 11 bits empacotado (0x67200) + 0x20 |

- Os quadros saem por **`ReadFile`**. As filas de leitura têm `EvtIoRead` em 0x4410 (cor, confere o tamanho pelo modo) e 0x4720 (profundidade). A de profundidade exige buffer ≥ 0x96020 (640×480×2 + 0x20), para o modo usuário desempacotar no lugar.
- O `Kinect10.dll` lê com `ReadFile` (0xAE3FA) e desempacota com `InPlaceStreamUnpack11to16` (0xC10D0).
  - Divide por 11 com o multiplicador 0xBA2E8BA3 em 0xC10EF, o que dá grupos de 11 bytes para 8 pixels.
  - Exige saída ≥ 0x96000 (0xC110B).
  - Extrai os bits em big-endian, a partir do bit mais alto (0xC1170–0xC1272).
- O IR passa por `StreamUnpack10to16` (string em RVA 0x65B0).

### 2.6 IOCTLs
Todos são `CTL_CODE(FILE_DEVICE_UNKNOWN=0x22, n, METHOD_BUFFERED, FILE_ANY_ACCESS)`.
- **Fila padrão**: `EvtIoDeviceControl` em 0x2D890, criada em 0x2D0F9. A tabela de saltos fica em 0x2D8FB, com índice em RVA 0x2E59C e alvos em 0x2E54C.
- Os códigos que caem no default (0x2E257) são reenviados com `WdfRequestForwardToIoQueue` a uma **segunda fila**: `EvtIoDeviceControl` em 0x6DE4, criada em 0x756D.
- O nome da função do `Kinect10.dll` vem da string de asserção logo depois da chamada [PROVADO quando há RVA na DLL].

| IOCTL | Handler | Driver [PROVADO / DEDUÇÃO] | Nome no `Kinect10.dll` |
|---|---|---|---|
| 0x220000 | 0x2DA1A | [PROVADO] **descritor de configuração USB**: copia `wTotalLength` (palavra em +2) bytes do buffer `ctx+0x18`, preenchido por `WdfUsbTargetDeviceRetrieveConfigDescriptor` (idx 325, em 0x2C433/0x2C538 e gravado em 0x2C58E). `STATUS_INVALID_DEVICE_STATE` se ainda não foi lido | não usado |
| 0x220004 | 2ª fila, 0x740E → 0x2D678 | marca o estado, esvazia as filas e para os dois streams (0x4E00, 0x4E40 ×2); [DED] "parar tudo" | não usado pelo `Kinect10.dll` |
| 0x220008 | 0x2D9D5 | [PROVADO] **reset do pipe do handle**: pega o pipe do contexto do arquivo (escolhido no `CreateFile` pelo nome `PIPE0n`) e chama `WdfUsbTargetPipeResetSynchronously` (idx 353, em 0x2D5CE). Sem pipe, `STATUS_INVALID_PARAMETER` | não usado |
| 0x22000C | 0x2DAB2 | **tabela de profundidade de 0x1000 bytes** (`+0x960`) | parte da inicialização da câmera (0xC0022) e NearModeOn/Off |
| 0x220010 | 0x2DD7A | 0x34 bytes de `+0x8C8` | [DED] estatísticas |
| 0x220014 / 0x220018 | 0x2DEA5 / 0x2DDFD | 0x1C bytes de `+0x8AC` / `+0x890` | [DED] `ReadStatsFromDevice` |
| 0x22001C / 0x220020 | 2ª fila, 0x6463 / 0x63EA | inicia / para o stream 1 (profundidade) | `StartDepthStream` (0xC0B93) / `StopDepthStream` |
| 0x220024 / 0x220028 | 0x62AF / 0x6878 | inicia Bayer 640×480 / para a cor | `StartBayerStream` (0xC0AC7) / `StopBayerStream` |
| 0x22002C / 0x220030 | 0x6170 (modo 2) / 0x6878 | IR 640×488 | `StartIRStream` (0xC0CA7) / Stop |
| 0x220034 | 0x2E514 | [PROVADO] **sem efeito**: completa com sucesso e 0 bytes (edi = r12 = 0 desde 0x2D8C0) | não usado |
| 0x220038 | 0x2D924 | 0x12 bytes de `+0x6AA` | início da inicialização (0xBFFD6); [DED] versão e identificação |
| 0x22003C | 0x2E0CC → 0x22A0 | **comando GM cru do usuário** (cmd + até 0xFC palavras) | [DED] `ReadParametersFromDevice` |
| 0x220040 / 0x220044 | 0x6031 (modo 3) / 0x6878 | YUV 640×480 | `StartYUVUnCompressedStream` / `Stop…` (0xC0850) |
| 0x220048 / 0x22004C | 0x5EE0 (modo 5) / 0x6878 | IR 1280×1024 | `StartHiResIRStream` (0xC0A07) / Stop |
| 0x220050 / 0x220054 | 0x692A (modo 4) / 0x6878 | Bayer em alta resolução | `StartHiResBayerStream` (0xC08E3) / Stop |
| 0x220058 | 0x2DBFC | 0x74 bytes de `+0x6BE` | [DED] registro (as 29 palavras) |
| 0x22005C | 0x2DC73 | 0xA8 bytes de `+0x732` | [DED] pad e zero plane |
| 0x220060 | 0x2DCF1 | 2 bytes de `+0x6BC` | **const_shift** |
| 0x220064 | 0x2DB76 | 0x2000 bytes de `+0x1960` | [DED] segunda tabela (4096 palavras) |
| 0x220068 / 0x22006C | 0x6801 / 0x678E | **near mode**: liga (tabela 0x7D5C, `+0x7DA = 1`) / desliga (tabela 0x7C44) | `NearModeOn` (0xC22A0) / `NearModeOff` (0xC21A0) |
| 0x220070 | 0x2E2D9 | `WdfUsbTargetDeviceCyclePortSynchronously` (reset da porta) | ? |
| 0x220074 | 0x2E1D4 | [PROVADO] devolve 0x30 bytes de `+0x7DA`. O bloco guarda a flag de near mode (`+0x7DA`, 1 em 0x6804), a de profundidade ativa (`+0x7F2`, 0x6525), a de stream de cor ativo (`+0x7F6`, testada pelos IOCTLs de registrador) e contadores incrementados nas rotinas de conclusão (`+0x7EA`, `+0x7EE`, `+0x7FA`). [DED] Estado e estatísticas dos streams | não usado |
| 0x220078 | 0x2DF41 | entrada de 4 bytes (1, 2 ou 3) → `+0x39AC`, a variante do modo 4 | antes de `StartHiResBayer` (0xC0938) e nos `Stop*` |
| 0x22007C / 0x220080 | 0x672A / 0x66C6 | liga / desliga o **projetor IR** ("Ld" = laser diode) | `TurnLd_On` (0xAFF07) / `TurnLd_Off` (0xAFFD7) |
| 0x220084 | 0x6626 → 0x167C | grava uma tabela de 0x13 pares por cmd 0x96 | `SetBayerColorSettingsOn` (0xAEB2C) |
| 0x220088 | 0x6586 → 0x19DC | grava uma tabela de 0x12 pares | `SetYUVColorSettingsOn` (0xAEAB9) |
| 0x220090 | 0x7376 → 0x1EE8 | entrada de 8 bytes; conta com 33333 µs (0x8235) e envia cmd 0x22 | `NudgeStreamTiming` (0xADE44) |
| 0x220094 | 0x2E346 | [PROVADO] só confere 8 bytes de entrada e completa com sucesso; nesta versão o driver ignora o conteúdo | 0xC2E10, logo depois de cada `CreateFile` de `PIPE0n`, com a entrada `{8, 0x01060000}` (0xC2E57). [DED] negociação de versão da biblioteca (1.6) |
| 0x220098 | 0x2E3BF | [PROVADO] **lê o log interno do driver**: entrada de 4 bytes = cursor; saída ≥ 0x400 bytes. Copia registros do anel em RVA 0xA3A0 (o mesmo que a função de trace 0x8830 grava, com os IDs 0x30, 0x81…) por 0x8854, e devolve o cursor novo | não usado |
| 0x22009C | 0x7282 → 0x1BA8 | [PROVADO] **escrita de 16 bits**: entrada `{end, valor}` → GM 0x96 `(1, end, valor)` | escritor 0xC3000 com largura 16 (0xC306D → 0xC3079) |
| 0x2200A0 | 0x7101 → 0x1C64 | [PROVADO] **leitura de 16 bits**: entrada `end`, saída `{end, valor}` → GM 0x96 `(1, 0xFF82, end)`. O valor vem da resposta em `ctx+0x496`, válido se o bit 0 de `+0x492` estiver ligado | releitura após a escrita de 16 bits (r14 = r13 + 4, em 0xC307F) |
| 0x2200A4 | 0x7010 → 0x1D48 | [PROVADO] **escrita de 8 bits, indireta**: entrada `{end, valor}` → GM 0x96 `(2, 0xFF80, end, 0xFF81, valor)` | escritor 0xC3000 com largura 8 (valor & 0xFF, 0xC3085–0xC3094) |
| 0x2200A8 | 0x6E90 → 0x1E04 | [PROVADO] **leitura de 8 bits, indireta**: entrada `end`, saída `{end, valor}` → GM 0x96 `(1, 0xFF83, end)`, valor em `+0x496` | leitor 0xC2F30 (0xC2FA6) e releitura da escrita de 8 bits |

- O `Kinect10.dll` também passa as funções de parar stream por um auxiliar genérico (0xC0640): `DeviceIoControl` com `OVERLAPPED` e `GetOverlappedResult`.
- **Registradores do ISP** [PROVADO]. Os quatro IOCTLs 0x22009C–0x2200A8 só aceitam endereço em 0xA000–0xCFFF ou ≥ 0xFF00 (0x6FCC e seguintes); fora disso, `STATUS_INVALID_PARAMETER`. Também exigem o stream de cor ativo (`+0x7F6`, senão `STATUS_INVALID_DEVICE_REQUEST`).
  - A janela 0xFF80–0xFF83 funciona assim: 0xFF80/0xFF81 = endereço/valor para escrita indireta de 8 bits; 0xFF82 = leitura de 16 bits; 0xFF83 = leitura indireta de 8 bits.
  - Os ajustes de câmera do `Kinect10.dll` escrevem em 0xCC00 e 0xCC01 (8 bits); 0xCC03 e 0xCC20 (8 bits); 0xCC06, 0xCC08, 0xCC0C, 0xCC0E, 0xCC10, 0xCC12, 0xCC14, 0xCC16, 0xCC18 e 0xCC1E (16 bits); e 0xFF01. Os pontos de chamada ficam em 0xAE827–0xC3A14.

---

## 3. `Kinect10.dll` (API NUI)

### 3.1 Exportações [PROVADO]
| Função | RVA |
|---|---|
| `NuiInitialize` | 0x493F0 |
| `NuiShutdown` | 0x49430 |
| `NuiSetFrameEndEvent` | 0x49500 |
| `NuiImageStreamOpen` | 0x49550 |
| `NuiImageStreamSetImageFrameFlags` / `Get…` | 0x495D0 / 0x49620 |
| `NuiImageStreamGetNextFrame` / `ReleaseFrame` | 0x49670 / 0x49700 |
| `NuiImageGetColorPixelCoordinatesFromDepthPixel` / `…AtResolution` | 0x49770 / 0x49800 |
| `NuiSkeletonTrackingEnable` / `Disable` | 0x498A0 / 0x498F0 |
| `NuiSkeletonGetNextFrame` | 0x49920 |
| `NuiSkeletonSetTrackedSkeletons` | 0x49970 |
| `NuiTransformSmooth` | 0x499B0 |
| `NuiCameraElevationSetAngle` / `GetAngle` | 0x49A00 / 0x49A40 |
| `NuiGetAudioSource` | 0x49A80 |
| `NuiGetSensorCount` | 0x49AC0 |
| `NuiCreateSensorByIndex` / `ById` | 0x49B20 / 0x49C80 |
| `NuiSetDeviceStatusCallback` | 0x49EE0 |
| `NuiSkeletonCalculateBoneOrientations` | 0x47DB0 |
| `NuiCreateCoordinateMapperFromParameters` | 0x27AA0 |
| `NuiCreateDepthFilter` | 0x2EB20 |

### 3.2 Como abre os dispositivos [PROVADO]
- Imports de `SETUPAPI` (`SetupDiGetClassDevs*`, `SetupDiEnumDeviceInterfaces`, `SetupDiGetDeviceInterfaceDetail*`, `CM_Get_Parent`).
- `CreateFileA`/`W`.
- `DeviceIoControl`: 25 chamadas, todas aos IOCTLs da câmera e do hub.
- `WINUSB.DLL`: `Initialize`, `GetAssociatedInterface`, `SetPipePolicy`, `QueryPipe`, `ReadPipe`, `WritePipe`, `ControlTransfer`, `ResetPipe`, `GetOverlappedResult` e `Free`.
- A câmera é aberta pelo caminho da interface `{00873FDF-…}`. A string `KinectDeviceCameraInitializeFromPath(path.data(), deviceType, &_pKinCamera)` fica em RVA 0x6270.
- O motor é aberto por `KinectMotorControl_Initialize(path, &_pKinMotor, DeviceType())` (RVA 0x5CF0), com WinUSB em 0xC95FA.
- A matriz de áudio (CEMD) usa `WinUsb_Initialize` (0xC9059), `WinUsb_GetAssociatedInterface` (0xC9073) e `WinUsb_SetPipePolicy` (0xC90B6).
- [DEDUÇÃO] A segurança usa o `WinUsb_Initialize` de 0xC26C1, que fica na mesma região do transporte de segurança (0xC2BD0).

### 3.3 Sequência de abertura da câmera [PROVADO] (0xBFF4D–0xC01A3)
`DeviceIoControl` em sequência:
1. 0x220038 (versão);
2. 0x22000C (tabela de 4 KB);
3. 0x220064 (8 KB);
4. 0x220058 (0x74);
5. 0x22005C (0xA8);
6. 0x220060 (2 bytes).

Ou seja, a DLL lê a calibração toda pelo driver antes de abrir os streams. É a mesma informação que o Kixenia lê direto da câmera com os comandos 0x04 e 0x16.

### 3.4 Motor, acelerômetro e LED
[PROVADO] A escolha pelo tipo de dispositivo está em 0xBF245–0xBF28B: tipo 1 vai para 0xBFA50; tipos 2 e 3 vão para 0xBF470.

- **Tipo 1 (1414, motor 02B0 por WinUSB)**, no wrapper 0xC9750 (garante pelo menos 10 ms entre comandos, usando `GetTickCount` e `Sleep`):
  - **Definir ângulo**: `bmRequestType 0x40, bRequest 0x31, wValue = 2·ângulo` (`lea (rdx,rdx)` em 0xBFA99; 0x31 em 0xBFAA5; 0x40 em 0xBFAA8), wIndex 0, wLength 0.
  - Em seguida lê `0xC0, bRequest 0x00, wLength 4` (0xBFAC7–0xBFACE).
  - **Estado e acelerômetro**: `0xC0, bRequest 0x32, wValue 0, wIndex 0, wLength 10` (0xBFAD9, 0xBFC95 e 0xBFDC5; chamadas em 0xBFB47, 0xBFCDB e 0xBFE0B). Igual ao `get_tilt_state` do libfreenect.
- **Tipos 2 e 3 (1473 e K4W, pelo áudio, CEMD em bulk)**:
  - O montador 0xC9280 escreve o magic **0x06022009** (0xC92E4), o comando em +0xC (16 bits) e o tamanho da resposta em +8. O payload vai até 0x40 bytes.
  - Envia com `WinUsb_WritePipe` (0xC8B9D) e lê a resposta e o status com `WinUsb_ReadPipe` (0xC8C9D e 0xC8DAC).
  - **0x803B** = definir ângulo (payload de 4 bytes, 0xBF4C0).
  - **0x8032** = estado com resposta de **0x68 (104) bytes** (0xBF50B e seguintes): ângulo e acelerômetro.
- **LED**: o `Kinect10.dll` **não** manda comando de LED. Quem manda é o serviço (seção 4).
- [DEDUÇÃO] O limite de ±27° vem da API pública. Não foi localizado no código.

### 3.5 Formatos de imagem
- [PROVADO] Strings com os tipos e resoluções: `NUI_IMAGE_TYPE_COLOR_RAW_BAYER`, `…COLOR_HD_RAW_BAYER`, `…COLOR_YUV`, `…COLOR_RAW_YUV`, `NUI_IMAGE_TYPE_DEPTH_320x240`, `…DEPTH_AND_PLAYER_INDEX_80x60/320x240/640X480` (RVA 0x14648) e `NUI_IMAGE_RESOLUTION_320x240`.
- [PROVADO] A cor chega crua (Bayer ou YUV, conforme a tabela 2.5). A DLL faz a interpolação (`UnpackBayer`, RVA 0x14310 e 0x143D0; `BGRStage.cpp`). A profundidade chega como disparidade de 11 bits empacotada, é desempacotada no PC (seção 2.5) e convertida pela tabela do driver.
- [PROVADO] O índice do jogador é uma **segmentação calculada no PC**: `SetDepthSegmentationMap320x240x3bits` (RVA 0x11630) e `RunSegmentation` (0x116E0). [DEDUÇÃO] Pela API pública (`NUI_IMAGE_PLAYER_INDEX_SHIFT = 3`), o resultado vai como `profundidade_mm << 3 | jogador`, com o jogador de 0 a 7 nos 3 bits baixos (0 = ninguém). No 1.8 também existe `NUI_DEPTH_IMAGE_PIXEL` (profundidade e jogador separados).
- Resoluções [kinect-sdk-windows](kinect-sdk-windows.md): profundidade 640×480, 320×240 e 80×60; cor 640×480 a 30 fps e 1280×960 a 12 fps (Bayer); YUV 640×480 a 15 fps; IR 640×480.

### 3.6 Rastreamento do esqueleto: **no PC, dentro da DLL**
[PROVADO]
- Recurso `BINARY "DATABASE.WSDF"`: RVA 0xF22F4, 13.795.880 bytes.
  - É zlib (começa com `78 01`). `DATABASE.WSDF.FULLSIZE` (RCDATA, RVA 0xE5BC98) diz 25.555.320.
  - Descomprimido, começa com `"MSODF   "` seguido de (114, **31**, 0, 2943, **3**, **1048575**, …).
  - [DEDUÇÃO] São 31 classes de partes do corpo, 3 árvores e 2^20−1 nós por árvore (profundidade 20). Bate com a floresta de Shotton et al. (2011).
- Recurso `HEADPOSITION.MSHDF`: RVA 0xE1A51C, 246.487 bytes. É zlib e descomprime para 393.236 bytes com magic `"MSHDF"`, a base do detector de cabeça.
- Strings:
  - `resource:\database.wsdf` (0x16A48);
  - `m_spSkeletalTracker->Initialize("resource:\\database.wsdf", "resource:\\HeadPosition.mshdf")` (0x16A60);
  - `m_bodyPartLabeller.LoadForest(spDatabaseStore, cbDatabaseSize)` (0xAEC0);
  - `_StaticSkeletalTrackingProc` (0x17AD0, thread própria);
  - `RunSkeletons` (0x117A0).
  - Estágios do pipeline (nomes de fonte): `exemplarstage.cpp`, `centroidsstage.cpp`, `hdstage.cpp`/`headdetect.cpp`, `modelfittingstage.cpp`, `cdrpstage.cpp`/`CDRPTable.cpp` (registro cor-profundidade) e `BGRStage.cpp`.
- Os imports incluem `Concurrency::` (PPL), por exemplo `_StructuredTaskCollection`. [DEDUÇÃO] A floresta roda na CPU, em paralelo. Não há import de D3D nem de DirectCompute.

---

## 4. Firmware de áudio e `KinectManagementService.exe`
[PROVADO]
- **O que é**: um serviço COM (AppID `{32911B40-67A4-4780-8A8F-666F9F4438C2}`).
  - Descrição: "Provides management of Kinect devices through a COM server. Downloads Audio firmware on device connect." (RVA 0x175E8).
  - Mutex `Global\{C67D4A84-9782-4689-BA81-F9166175A939}`.
  - Classes internas: `CPnP::*` (janela "Kinect Management PnP" com `RegisterDeviceNotificationW`) e `CAudioDownload::{Run, UpdateDevice, SetLed, SetLedOnDevice}`.
- **Quem carrega o firmware**: o serviço. Não é o driver nem o `Kinect10.dll`.
  - `CAudioDownload::UpdateDevice` monta o caminho `UAC.BIN` ao lado do executável com `PathRemoveFileSpecW` + `PathCombineW` (0x3B1C–0x3B41).
  - [DEDUÇÃO] O `UACFirmware` do MSI é instalado com esse nome.
  - `CAudioDownload::Run` (0x3D37):
    1. espera `CMP_WaitNoPendingInstallEvents(30000)`;
    2. lê o arquivo inteiro com `_wfopen_s`, `fseek`, `ftell` e `fread`;
    3. abre o dispositivo de áudio no bootloader (02AD/02BE) com WinUSB;
    4. manda os blocos.
- **Protocolo do bootloader**: cabeçalho de 24 bytes com magic **0x06022009**, tag (incrementada em `+0x15C`), tamanho, comando (16 bits) e endereço.
  - **cmd 3 = gravar**: 0x3F91–0x3FB9 monta o cabeçalho, e 0x108F0 envia os dados com `WinUsb_WritePipe` em pedaços de **0x200** (512) bytes, timeout de 15 s (0x3A98).
  - **cmd 4 = executar**: 0x101CF, com o endereço de entrada.
  - A resposta é lida com `WinUsb_ReadPipe` (0x107FC).
- **Cabeçalho do `UACFirmware`** (145.920 bytes): magic **0xCA77F00D**, versão 0x00010002, build 0x2C5, base 0x00080000, tamanho 0x23A00, entrada 0x00080030. O código é ARM (por exemplo `0040a0e1`). O cabeçalho é o mesmo que o Kixenia espera do `audios.bin`.
- **LED**: `CAudioDownload::SetLed` manda pelo mesmo canal CEMD um comando **0x10** com 4 bytes de argumento (0x436F–0x43D5, 0x14 bytes no total). O serviço define o LED quando o dispositivo conecta.

---

## 5. Security Control (só o fluxo)
- **Interface**: MI_01 do 02BB/02C3, com GUID `{69151671-…}` e WinUSB. Quem usa é o `Kinect10.dll`.
- **Quando**: na inicialização do sensor, de forma assíncrona: `VerifyGenuine_Async` (RVA 0x13790) e `Proxy_VerifyGenuine_Asynchronous` (0x16D48), com evento de cancelamento `m_hGenuineCancelEvent`. [DEDUÇÃO] Se falhar, o status vira `DeviceNotGenuine` / `E_NUI_NOTGENUINE` (0x83010006, ver [kinect-sdk-windows](kinect-sdk-windows.md)).
- **Transporte** [PROVADO] (0xC2BD0):
  - envia um pedido com `bmRequestType 0x41` (vendor, interface, OUT), `bRequest` = código da mensagem, wValue e wIndex 0, e os dados;
  - depois faz polling da resposta com `0xC1 / bRequest 0x89` (vendor, interface, IN), até 0x1000 bytes, com laço por `GetTickCount`;
  - as respostas têm cabeçalho de 6 bytes (o código compara `len − 6`).
- **Sequência** [PROVADO] (0xC27CB–0xC2B3B): códigos 0x81 e 0x82 (respostas curtas), **0x83 "GetHello"** (espera 0x2F bytes, string 0x23188), 0x84, 0x85, 0x86, **0x87 "GetID"** (espera 0x17 bytes, string 0x238B8) e 0x88.
- **Natureza da troca** [PROVADO pelas strings 0x23108–0x23B00; DEDUÇÃO no detalhe]:
  - um **handshake no estilo TLS 1.2**: "Premaster secret", "Master secret", "key expansion", "client finished", "server finished", `PRF_TLS12`, HMAC e "Verify data mismatch";
  - o host gera números aleatórios (`CryptGenRandom`) e cifra um segredo com a chave pública do certificado do sensor (`CryptImportPublicKeyInfo` + `CryptEncrypt`, provedor "Microsoft Enhanced RSA and AES");
  - valida a cadeia do certificado do sensor (`CertGetCertificateChain` / `CertVerifyCertificateChainPolicy`) contra raízes embutidas da linha "Xbox 360 Accessories". Tenta, em ordem, os perfis "Nazca/Agra", "Tikal" e "Test" ("All certs Failed" se nenhum servir);
  - os dois lados trocam e conferem os "finished" com MAC.
  - Entradas: o handle WinUSB e o cancelamento. Saída: genuíno ou não.
- Não foram transcritos chaves, certificados nem tabelas.

---

## 6. Comparação com o Kixenia

O Kixenia já tem uma pilha libusb própria: `src/xenia/hid/kinect/usb_camera_libusb.cc` e `usb_audio_libusb.cc`, `src/xenia/kernel/kinect/kinect_device.*`, `src/xenia/kernel/xboxkrnl/xboxkrnl_pscam.cc`, `src/xenia/kernel/xam/xam_nui*.cc` e `src/xenia/kernel/nui.*`.

**Diferença de arquitetura.** No Xbox, o jogo traz o próprio runtime NUI, com o rastreador de esqueleto na GPU (comentário no topo de `xam_nui.cc`). O kernel (`PsCamDeviceRequest`) só entrega quadros e calibração. O emulador, portanto, **não precisa** da floresta do Windows: precisa entregar ao jogo quadros e tabelas no formato do `PsCam`. No Windows, tudo (esqueleto, segmentação, registro) está no `Kinect10.dll` da CPU.

### 6.1 O que o Windows faz e o Kixenia não faz, ou faz diferente
| Assunto | Windows 1.8 | Kixenia | Observação |
|---|---|---|---|
| PIDs da câmera | 02AE e 02BF | só 02AE (`kCameraProductId`, `usb_camera_libusb.cc:50`) | aceitar 02BF permitiria usar o Kinect for Windows |
| PIDs do áudio | 02AD/02BE (bootloader) e 02BB/02C3 (firmware Windows) | só 02AD (`usb_audio_libusb.cc:38`) | com o firmware do Xbox o 1473 volta como 02AD |
| Motor do 1414 | WinUSB no 02B0: `0x40/0x31 wValue=2·ângulo`, estado `0xC0/0x32 len 10` | não dirige o 02B0 no host: "Here the audio device drives the motor of both" (`kinect_device.h`) | dá para reaproveitar direto (seção 3.4) |
| Motor e acelerômetro do 1473 | CEMD 0x803B e 0x8032 (104 bytes) | igual (`kCommandSetTilt`, `kCommandReadStatus`, `kStatusBytes = 104`) | confere |
| LED | serviço, CEMD 0x10 | `kCommandLed = 0x10` | confere |
| Firmware de áudio | serviço, `UAC.BIN` (0xCA77F00D, cmd 3/4, pedaços de 512) | `LoadAudioFirmware` com `audios.bin` do Xbox (mesmo magic, cmd 3/4, `kPacketBytes = 512`, `kPageBytes = 0x4000`) | mesmo protocolo, imagens diferentes. O `UAC.BIN` faz o 1473 virar 02BB com interface de segurança |
| ISO da câmera | 32 URBs × 32 pacotes por stream, `START_ISO_TRANSFER_ASAP` | 8 transfers × 32 pacotes (`kTransfersPerStream = 8`) | mais URBs no Windows dão mais folga contra perda de pacotes |
| Pacotes especiais | trata 0xDEAD, 0xF31F e 0xFADE | só 0x7x e 0x8x | [DEDUÇÃO] podem ser descartados ou contados |
| Modos de imagem | Bayer, YUV, IR 640×488, Bayer e IR 1280×1024/960, near mode | só profundidade de 11 bits 640×480 + Bayer 640×480 a 30 fps | registradores na tabela 2.3 |
| Projetor IR | IOCTL `TurnLd_On`/`Off` | sem controle (só o 0x105 = 0) | |
| Tabela de profundidade | no kernel, 2047 entradas; `x = (i − 4·shift)·0,25·pix`; Z truncado para inteiro; **zera fora de 800–4000 mm (normal) ou 400–3000 mm (near)** | `WriteDepthTable` (`xboxkrnl_pscam.cc`) com a fórmula do libfreenect, **−0,375**, limite < 10.000 mm, raw 1–2046 | **o console (kernel 17559) usa a fórmula do Windows, sem −0,375, mais duas correções lineares, e corta em 800–4000 mm** (seção 7). O Kixenia difere do console nos três pontos |
| Desempacotar 11→16 | modo usuário (`InPlaceStreamUnpack11to16`), big-endian a partir do bit alto | `UnpackDepth`, big-endian a partir do bit alto, e 2047 vira 0 | o mesmo algoritmo |
| Calibração | via driver (0x220058, 0x22005C, 0x220060, 0x22000C, 0x220064) | direto: cmd 0x04 (zero plane no offset 94) e cmd 0x16 ParamID 0x40 e 0x00 | o mesmo conteúdo; o driver usa os offsets +0x5C a +0x68 do bloco fixo |
| Segurança e genuinidade | handshake TLS no MI_01 | nenhum | não interessa ao emulador: o Xbox não tem essa interface no firmware dele |
| Esqueleto e segmentação | CPU, floresta embutida | o jogo faz na GPU emulada | nada a portar |
| Coordenadas | `CoordinateMapper` e CDRP (tabelas no PC) | o jogo usa os 29 words de registro (`X_PSCAM_REGISTRATION_REQUEST`) | |

### 6.2 O que dá para reaproveitar
1. **Motor do 1414 no host**: os comandos da seção 3.4 permitiriam ao `KinectDevice` mover o 1414 real. Hoje só o 1473 é suportado.
2. **K4W (02BF/02BE/02C3)**: o protocolo da câmera é o mesmo, com o mesmo driver e IOCTLs. Bastaria aceitar os PIDs. No áudio, o K4W precisa do firmware; com `audios.bin` do Xbox o comportamento é desconhecido [DEDUÇÃO: não testar sem cuidado].
3. **Robustez do ISO**: subir de 8 para 16–32 transfers por stream, como o driver (32), se aparecerem quadros perdidos (`dropped to lost packets` em `usb_camera_libusb.cc:220`).
4. **Tabela de profundidade igual à do console**: tirar o −0,375, cortar em 800–4000 mm e aplicar `((z − B_s)/A_s − B)/A`, com A_s e B_s do sensor e A e B da calibração do painel (código 40 ou `Dash.FieldCalibration`). A fórmula exata está na seção 7.
5. **Near mode e outros modos** (IR, YUV, alta resolução): a tabela de registradores 2.3 e os tamanhos 2.5 servem de guia se algum jogo pedir modos além de Bayer 640×480 pelo `PsCam`.
6. **Formatos que os jogos do Windows esperam** (para ferramentas como o Kinect Tuner): profundidade em mm com o jogador nos 3 bits baixos, 640×480/320×240/80×60, e cor BGRA 640×480 a 30 fps ou 1280×960 a 12 fps.

### 6.3 Pendências e limites desta análise
- Fechados em 2026-11-27: os IOCTLs 0x220000, 0x220008, 0x220034, 0x220074, 0x220094 e 0x220098; a direção de 0x22009C a 0x2200A8; o registrador 0x2EF (uso provado, nome não); a troca 02AD→02BB e 02BE→02C3; e a ordem 0x81/0x82.
- Em aberto:
  - o significado físico de 0x15 e 0x2EF (só se sabe que formam o near mode);
  - o que 0x220094 negociaria (o driver 1.6.0.476 ignora o conteúdo);
  - qual comando GM o kernel do Xbox usa para ler o par A_s/B_s do sensor (passo 5 do sequenciador, seção 7);
  - qual função do xam envia o código 40 com a calibração do painel.
- A estrutura interna do MSODF (nós, features) não foi decodificada, de propósito: não é útil ao emulador.

## 7. Tabela de disparidade para mm no Xbox 360 (kernel 17559)

**Onde fica** [PROVADO]: no **kernel** (`PsCamDeviceRequest`, ordinal 781, em 0x8014CA08), não no xam.
- Busca de constantes em `xboxkrnl_17559.exe` (base 0x80040000):
  - doubles 0,25 / 10,0 / 0,0 / 800,0 / 4000,0 em 0x8004F2A8, 0x8004F2B0, 0x8004F2B8, 0x8004F2C0 e 0x8004F2C8;
  - 0,375 em 0x8004F298, lido só em 0x8014C4C4, fora da tabela;
  - nada de 3000, 400 nem 10000 em double.
- No `xam.xex` (base 0x815F0000): nenhum double 800, 4000 ou 0,375. Os floats 800, 4000 e 0,375 que aparecem lá não são referenciados pelos construtores abaixo.
- `PsCamDeviceRequest` despacha o código por uma tabela em 0x8014CA78, com o código < 106:
  - **código 24** (0x8014D020) → 0x8014E330: preenche a tabela do jogo. Exige o ponteiro e **0x2000 entradas** (0x8014E3C4), zera 16 KB e grava `+0x04` do pedido em `dev+800`;
  - **código 40** (0x8014CDF4): copia **48 bytes** do pedido (+4) para `dev+752` e reconstrói a tabela interna (0x8014DDD8);
  - **código 44** (0x8014CE18): devolve esses 48 bytes. É o que o Kixenia chama de `XamNuiGetLoadedDepthCalibration`: A em +0 e B em +4;
  - **código 41** (0x8014CE34): devolve o par do sensor, `dev+632` e `dev+628`.
- **Origem dos parâmetros** [PROVADO], no parser de respostas do sensor 0x80151B70 (passo em `+1548`, tabela de saltos em 0x80151BC8):
  - passo 3 (0x80151D04): bloco fixo de até 81 dwords em `dev+5008`. Dele saem `dcmos_emitter_dist` (+0x5C → `dev+5100`), `reference_distance` (+0x64 → `dev+5108`) e `reference_pixel_size` (+0x68 → `dev+5112`). São os mesmos offsets do Windows (seção 2.4);
  - passo 4 (0x80151D44): `const_shift` → `dev+626`;
  - passo 5 (0x80151D5C): resposta de 12 bytes → `A_s = dev+632` (1º float) e `B_s = dev+628` (2º float). Se A_s não estiver em [0,5; 1,5], vira A_s = 1,0 e B_s = 0,0 (0x80151D80–0x80151DB8);
  - passo 6 (0x80151DC4): as 29 palavras de registro → `dev+636`.
- **Fórmula** [PROVADO] (0x8014DE64–0x8014E00C e 0x8014E3DC–0x8014E8A0):
  - `A = dev+752` e `B = dev+756`. Se A > 1,5 ou A < 0,5, vira A = 1,0 e B = 0,0 (constantes 1,5 / 0,5 / 1,0 / 0,0 em 0x80043F00, 0x800439A4, 0x800439AC e 0x80043F18);
  - para i = 1…2047 (`subfic r5, 4·shift, 3`, laço até o byte 4096):
    - `x = (i − 4·shift) · 0,25 · pix`
    - `z = 10 · (x · Z / (B_emissor − x) + Z)`, com Z = `reference_distance` **em float, sem truncar**
    - se z > 0: `mm = ((z − B_s) / A_s − B) / A`
    - grava `(int) mm` só se **800 < mm < 4000**; senão fica 0.
  - As entradas 0 e 2048–8191 ficam 0, e a tabela é big-endian. Existe uma cópia interna de 2048 entradas em `dev+804`, com a mesma fórmula (0x8014DDD8), usada depois do código 40.
  - Não há variante de near mode: o Kinect do Xbox não tem near mode.

**Comparação**

| | Windows (`kinectcamera.sys`) | Xbox (kernel 17559) | Kixenia (`WriteDepthTable`) |
|---|---|---|---|
| Desconto de −0,375 | não | **não** | sim |
| `reference_distance` | truncada para inteiro | float | float |
| Correção do sensor `(z − B_s)/A_s` | não | **sim** | não |
| Calibração do painel `(… − B)/A` | não | **sim** (código 40) | não (só devolve A/B no código 44) |
| Faixa válida | 800–4000 (400–3000 no near) | **800–4000** | 1–9999 |
| Entradas preenchidas | 1–2047 de 2048 | 1–2047 de 8192 | 1–2046 de 8192 |

[DEDUÇÃO] A_s e B_s são a calibração de profundidade gravada no sensor. A e B são a calibração de campo do painel (`Dash.FieldCalibration`, que o Kixenia já lê para o código 44). Com A_s = A = 1 e B_s = B = 0, o console coincide com o Windows, exceto pela truncagem de Z. Para imitar o console, o Kixenia precisaria:
1. tirar o −0,375;
2. cortar em 800–4000;
3. aplicar `((z − B_s)/A_s − B)/A`. A_s e B_s viriam do sensor real, ou 1 e 0 sem sensor.

## 8. Calibração do painel (código 40), sequenciador do sensor e registradores do near mode (kernel e xam 17559)

Endereços do kernel com base 0x80040000 e do xam com base 0x815F0000. Os offsets `ctx+N` são os mesmos que a seção 7 chama de `dev+N` (o `r31` do parser 0x80151B70). O buffer de comando fica em `*(ctx+528)`: cabeçalho GM em +1024 e resposta a partir de +1032. **Todas as respostas são lidas a partir de +1034**, ou seja, depois da palavra de status de 2 bytes. É o mesmo "prefixo de 2 bytes" que o Kixenia pula.

### 8.1 Código 40: quem envia e de onde vêm os 48 bytes

**Quem chama `PsCamDeviceRequest` com o código 40** [PROVADO]. O xam tem 20 chamadas ao thunk 0x81A73134 (ordinal 781). Só duas gravam 40 no código do pedido:
- **0x817FCA90** ("carrega e aplica"): chama `XamNuiGetDepthCalibration(sp+84)` (0x817FCAA0) e envia o código 40 (`li 11,40` em 0x817FCAC4, chamada em 0x817FCAD0). Os 48 bytes do pedido (+4…+51) são o buffer inteiro devolvido por `XamNuiGetDepthCalibration`. Se a leitura falhar (HRESULT negativo), usa **A = 1,0** (float em 0x815F86F8) e **B = 0,0** (0x815F46E8), gravados em +4 e +8. Nesse caso o resto do pedido fica com lixo da pilha. Quem chama:
  - a inicialização do sensor no xam, em **0x817FB24C**, logo antes de 0x817FCC80, que envia o **código 21** (seção 8.2);
  - o fim de `XamNuiStoreDepthCalibration` (0x816F9B0C).
- **0x817FCAE8** ("aplica sem gravar"): recebe um ponteiro para dois floats e envia `{40, p[0], p[1]}` (0x817FCB0C–0x817FCB24). Com ponteiro nulo, devolve 0x80070057. Só +4 e +8 são inicializados. É o corpo da exportação **ordinal 2156 (0x86C)**, que é só `b 0x817FCAE8` em 0x816F9B30. O Kixenia chama essa exportação de `XamNuiIdentityGetQualityFlagsMessage` [o comportamento está PROVADO; se o nome está errado é DEDUÇÃO: ela não tem nada de identidade].

**De onde vêm os 48 bytes** [PROVADO]: de um **arquivo na flash do próprio sensor**, lido e escrito pelo protocolo de arquivos PrimeSense através do **PsCam 19** (comando GM cru). Não vêm de setting do console, de arquivo do HDD nem do `Dash.FieldCalibration`, que só chama o Store.
- O envio de GM cru pelo xam fica em 0x81984EB8 (`cmd, payload, bytes, timeout, resposta, tamanho, &lido`). Ele monta um pedido com **código 19** (0x81984F08) e espera o evento quando o retorno é 259 (pendente).
- Os comandos usados [PROVADO pelas constantes; os nomes vêm do protocolo PrimeSense/OpenNI, DEDUÇÃO]:

| Cmd | Onde | Nome PrimeSense |
|---|---|---|
| 0x13 | 0x819840B8 | lista de arquivos, entradas de 22 bytes |
| 0x10 | 0x8198413C | download, em pedaços de até 502 bytes |
| 0x0D / 0x0E / 0x0F | 0x819842E0 / 0x81984394 / 0x81984408 | início / escrita / fim de upload |
| 0x11 | 0x81984454 | apagar |

- `XamNuiGetDepthCalibration` (0x816F9990):
  1. zera os 48 bytes de saída (0x816F99B0);
  2. lista até 50 arquivos (0x81983FA0, cmd 0x13). As entradas são convertidas de LE para BE (0x81984050–0x81984084);
  3. procura a entrada cujo **campo +8 (u32) = 0x3E00** (0x81983F60, `lwz 9,0(10)` com r10 = entrada+8). No layout `XnFlashFile` do OpenNI, +8 é o offset na flash [DEDUÇÃO];
  4. sem essa entrada, devolve 0xC000000F (`STATUS_NO_SUCH_FILE`, 0x816F99E8);
  5. baixa **56 bytes** pelo id da entrada (0x819840D8, cmd 0x10) e copia os 48 bytes a partir de **+8** para a saída (0x816F9A18–0x816F9A24).
- `XamNuiStoreDepthCalibration` (0x816F9A50):
  1. apaga a entrada 0x3E00 se ela existir (0x81984420, cmd 0x11);
  2. monta um registro de 56 bytes: `u16 0x001A` em +0, `u32 0` em +2, os bytes +6 e +7 não são inicializados, e os 48 bytes do chamador em +8 (0x816F9AB4–0x816F9AD8);
  3. **zera os bytes 8…47 dos dados** (`memset(sp+112, 0, 40)` em 0x816F9AE0). Só A e B sobrevivem;
  4. grava (0x81984190, offset 0x3E00, 56 bytes, cmds 0x0D/0x0E/0x0F) e reaplica com 0x817FCA90.

**Significado dos campos** [PROVADO]:
- +0 = A (escala) e +4 = B (deslocamento), floats BE. O kernel só lê `ctx+752` e `ctx+756`: varri 0x80148000–0x80154000 por deslocamentos de 752 a 799, e só existem os `lfs`/`stfs` de 752 e 756 (0x8014DE00–0x8014E860).
- **+8…+47 não têm significado**: o Store do xam grava zeros ali, e o kernel nunca lê. O código 44 (0x8014CE18) devolve os 48 bytes, mas `XamNuiGetLoadedDepthCalibration` (0x817FCB40) repassa só +4 e +8.
- Se A estiver fora de [0,5; 1,5], o kernel **regrava** `ctx+752` = 1,0 e `ctx+756` = 0,0 (0x8014DE58/0x8014DE60) ao montar a tabela. O código 44 passa então a devolver 1/0.
- [DEDUÇÃO] O 0x001A do cabeçalho é uma marca de formato. Ninguém o confere na leitura.

**Comparação com o Kixenia** (`nui.cc`, `xam_nui.cc`, `xam_nui_identity.cc`, `xboxkrnl_pscam.cc`):

| Ponto | Console | Kixenia |
|---|---|---|
| Onde fica | arquivo 0x3E00 na flash do Kinect (vai junto com o sensor) | `kinect_depth_calibration.bin` na raiz de armazenamento (`DepthCalibrationPath`). O comentário de `xam_nui.cc` ("system setting") e a doc antiga ("registro de configuração 0x3E00") estão errados |
| Store | só guarda A e B; zera +8…+47; reaplica com o código 40 | guarda os 48 bytes como vieram |
| Loaded (código 44) | o último código 40 aplicado, com A já saneado | lê A e B do arquivo a cada chamada (`GetLoadedDepthCalibration`), sem sanear |
| Ordinal 2156 | aplica A e B sem gravar (código 40) | devolve sucesso sem efeito |
| PsCam 19, 21 e 40 | usados pelo xam | não tratados em `xboxkrnl_pscam.cc` (caem em `NOT_SUPPORTED`). Isso só importa se o xam rodar em LLE |
| Com Kinect real | a calibração feita no console está na flash do sensor | é ignorada. O Kixenia poderia lê-la com os cmds 0x13 e 0x10 em `usb_camera_libusb.cc` |

### 8.2 Os 12 passos do sequenciador

Mecanismo [PROVADO]:
- 0x80151FC0(ctx, passo) grava o parser 0x80151B70 em `+1544` e o passo em `+1548` do buffer. Passos > 11 não enviam nada.
- A tabela de saltos fica **em 0x8015200C** (o `bctr` está em 0x80152008). O 0x80151FF0 citado antes é o `bt` do teste `passo > 11`.
- O parser usa a tabela 0x80151BC8, só para os passos 0–9. Sem erro, ele vai para o passo + 1 (`addi 27,4,1` em 0x80151B8C) e zera o contador de tentativas `ctx+524`.
- Com erro ou resposta curta, repete o **mesmo passo até 3 vezes** e depois falha com 0xC000009C (0x80151F88–0x80151FB4).
- Os passos com envio armam o timeout de 1000 ms (0x80150CC8). O passo 9 arma um temporizador de 800 ms (0x80150D18).

| Passo | Alvo | Envia | Da resposta (a partir de +2) guarda |
|---|---|---|---|
| 0 | 0x8015203C | GM **0x00** sem payload (versão) | ≥ 18 bytes: byte1 → `ctx+592`, byte0 → `+593`, u16 +2 → `+594`, u32 +4 → `+596`, u16 +8 → `+600`, bytes 12/13 → `+604/+605`, u16 +14 → `+606`, u16 +16 → `+608` (0x80151BF0) |
| 1 | 0x8015206C | GM **0x80** sem payload | ≥ 16 bytes: u32 +0 → `+610`, u16 +4 → `+614`, u16 +6…+14 → `+616…+624`, e `+5004 = 1` (0x80151C5C). **O u16 +4 escolhe a implementação**: 2 → tabela de funções 0x8017CCC4 (0x801548B0); 4 → 0x8017CBEC (0x801531F0). A tabela fica em `ctx+7648` |
| 2 | 0x80152074 | nada: `ctx+24 = 1` e **estado `ctx+16 = 8`** (estacionado) | — |
| 3 | 0x80152088 | GM **0x04** com payload de 1 palavra {0} (0x8014E938) | bloco fixo, até 81 dwords → `ctx+5008` (0x80151D04) |
| 4 | 0x8015209C | GM 0x16 com ParamID **0x00** | `const_shift` → `ctx+626` (0x80151D44) |
| 5 | 0x801520AC | GM 0x16 com ParamID **0xC0** | A_s → `ctx+632` e B_s → `ctx+628`, saneados (seção 7) |
| 6 | 0x801520BC | GM 0x16 com ParamID **0x40** | registro, 29 dwords → `ctx+636…` (≥ 116 bytes, 0x80151DC4) |
| 7 | 0x801520CC | grava o valor global `*(0x801B0EE0+16)` em `ctx+512`, força o passo para **8** e envia GM **0x8D** sem payload | (o parser do 7 não é usado) |
| 8 | 0x801520E4 | GM **0x8D** sem payload | ≥ 18 bytes. Se o **bit 0x00080000** do u32 +0 estiver ligado, vai para o **passo 10**; senão vai para o 9 (0x80151F30–0x80151F68) |
| 9 | 0x801520EC | nada: espera 800 ms | volta ao **passo 8** (`li 27,8` em 0x80151F6C) |
| 10, 11 | 0x801520FC | nada: monta a tabela interna (0x8014DDD8), `ctx+7784 = 1`, `UsbdSetTimer(5000)` e, sem erro, **estado 4 (pronto)** e `ctx+28 = 1` | — |

- **Início e retomada** [PROVADO]:
  - 0x80152160 (chamado na chegada do dispositivo, 0x80150018) começa no passo 0;
  - o passo 2 deixa o sensor no estado 8. Só o **PsCam código 21** sai daí: a fila de trabalho despacha `código − 1` pela tabela em 0x8014D24C; o índice 20 vai para 0x8014D474 → 0x801521B8, que exige o estado 8, envia GM 0x04 {0} e segue do passo 3. Fora do estado 8, o código 21 falha com 0xC00000A3;
  - no xam, o código 21 é enviado por 0x817FCC80 (`li 9,21` em 0x817FCCAC). A inicialização chama esse envio em 0x817FB250, logo depois de aplicar a calibração do painel (código 40, em 0x817FB24C).
  - Ordem no console: GM 0x00 → GM 0x80 → (xam: lista e baixa o arquivo 0x3E00 por PsCam 19, envia o código 40 e depois o 21) → GM 0x04 → 0x16/0x00 → 0x16/0xC0 → 0x16/0x40 → GM 0x8D em laço → pronto.
- **O código 13 usa o passo 0** [PROVADO] (0x8014CC78, exige `ctx+5004`). Ele devolve a versão do firmware:
  - +4/+5 = os bytes 1/0 da resposta;
  - +6 = u16; +8 = u32; +12 = u16;
  - +16 e +17 = os bytes 12 e 13 convertidos de BCD;
  - +18 e +20 = as palavras +14 e +16 convertidas de BCD em `hi·100 + lo`. [DEDUÇÃO] São a data e a hora da build.
  - O Kixenia devolve 5.1 fixo no `kVersion`.
- **Outros comandos GM do kernel** [PROVADO], pelos construtores 0x8014E8D8, 0x8014E938, 0x8014E990 e 0x8014E9F8:
  - 0x22 (0x8014C820, 0x8014C888, 0x80151174; [DEDUÇÃO] o mesmo ajuste de tempo do `NudgeStreamTiming` do Windows);
  - 0x83 com 3 argumentos (0x8015616C);
  - 0x8D (0x8015619C);
  - 0x02, leitura de registrador (0x801561E8);
  - **0x95**: lote de registradores (0x80152A70–0x80152AF0, `li 9,-27392` = 0x9500). O payload é uma contagem seguida de pares `{reg | 0x8000 para escrita, valor}`, até 12 por lote. A fila fica em `ctx+6492` e cabe 46 entradas (0x80152960 enfileira leituras, 0x80152988 enfileira escritas);
  - **o kernel não tem envio de GM 0x03** (escrita simples de registrador).

**Comparação com `usb_camera_libusb.cc`** (`Initialize` e `ReadCalibration`):

| Console | Kixenia | Observação |
|---|---|---|
| GM 0x00 (versão) | não envia | o Kixenia não tem como devolver a versão real no código 13 |
| GM 0x80 (u16 +4 escolhe a implementação 2 ou 4) | não envia | [DEDUÇÃO] identifica o modelo ou o modo do sensor |
| GM 0x04 com 1 palavra {0} | GM 0x04 com 5 palavras zeradas | o conteúdo da resposta é o mesmo (`kZeroPlaneOffset = 94` = 2 + 0x5C) |
| 0x16 na ordem 0x00, 0xC0, 0x40 | na ordem 0x40, 0x00, 0xC0 | mesmos dados. A ordem não deve importar [DEDUÇÃO] |
| GM 0x8D em laço até o bit 0x80000 (800 ms entre as tentativas) | **não espera** | [DEDUÇÃO] é um bit de "pronto" do sensor (projetor ou pipeline de profundidade). O Kixenia escreve os registradores e liga os streams sem essa espera |
| 3 tentativas por passo | uma tentativa | |
| registradores por lote GM 0x95, num mapa próprio (abaixo) | GM 0x03 um a um, no mapa do Windows e do libfreenect (0x105, 0x06, 0x12, 0x13, 0x14, 0x17, 0x0C, 0x0D, 0x0E, 0x05, 0x47) | o Kixenia funciona num Kinect real com o mapa do Windows (seção 7). Não está provado se o firmware trata os dois mapas como o mesmo espaço |
| arquivo 0x3E00 na flash (via xam) | não lê | ver 8.1 |

### 8.3 Registradores 0x15 e 0x2EF no Xbox

[PROVADO] **O kernel 17559 não grava nenhum dos dois**:
- **Implementação 2** (tabela de funções 0x8017CCC4): as 46 chamadas aos enfileiradores 0x80152988 (escrita) e 0x80152960 (leitura) têm o registrador constante (`li r4`). São 0x01, 0x02, 0x03, 0x04, 0x07, 0x08, 0x09, 0x0B, 0x0D, 0x21, 0x2B–0x2E, 0x105, 0x106, 0x125, 0x147, 0x153–0x158, 0x19D, 0x226, 0x227, 0x22E, 0x22F, 0x237–0x239, 0x23B, 0x257, 0x258, 0x25B–0x25D. Nenhum é 0x15 nem 0x2EF.
- **Implementação 4** (0x8017CBEC): usa uma lista de entradas de 6 bytes (0x80155678 = escrita de 16 bits; 0x80155600 = escrita indireta de 8 bits por 0xFF80/0xFF81; 0x80155570 e 0x801555B8 = leituras por 0xFF83 e 0xFF82, a mesma janela do GM 0x96 do Windows). Só aparecem registradores do ISP (≥ 0x3000 e 0xFFxx). As tabelas 0x8017C7F8, 0x8017C830, 0x8017CA18, 0x8017CAA8 e 0x8017CAD0 não têm nenhum registrador < 0x1000.
- Não há `li rX, 0x2EF` em 0x80148000–0x80160000, nem construtor de GM 0x03 no kernel.
- No xam, a única escrita GM 0x03 (por 0x81984F88, chamada em 0x817FCC18) grava o **registrador 0x102**.

**O Kixenia também não grava** 0x15 nem 0x2EF (as listas de `WriteRegisters` estão em `usb_camera_libusb.cc:310–325`). Nesse ponto ele **coincide com o console**: os dois deixam o sensor nos valores padrão do firmware.

[DEDUÇÃO] Significado físico, sem prova:
- O Xbox não tem near mode (seção 7), então nunca mexe no par.
- O padrão do firmware deve ser o do modo normal (0x15 = 0x1E e 0x2EF = 400), porque o Windows só regrava esses valores ao **desligar** o near mode.
- 400 coincide com o limite inferior de 400 mm da tabela de near mode do Windows (seção 2.4). Daí: o **0x2EF seria um corte de distância mínima (ou a disparidade equivalente)** que o sensor aplica no próprio hardware. O near mode o zera para aceitar objetos próximos.
- O **0x15** (30 → 7) seria um limiar do filtro de profundidade (confiança ou janela de correlação) afrouxado para curta distância. Não se pode descartar que o 30 seja coincidência com o 0x14 = 30 fps.

### 8.4 Os 4 bytes não usados da resposta 0xC0 no Windows

[PROVADO] **O Windows não pede o parâmetro 0xC0**:
- No `kinectcamera.sys`, o montador do GM 0x16 (RVA 0x670) tem **uma única chamada**, em RVA 0x2811, com ParamID **0x40** (`mov $0x40, %r8d` em 0x127FE na VA). Não há outro caminho que monte o comando 0x16.
- O passthrough de GM cru (IOCTL 0x22003C) **não é usado** pelo runtime: a constante 0x0022003C não aparece no `Kinect10.dll` x64, no x86, no `kinectcamera.sys` nem no `KinectManagementService.exe`. A lista de IOCTLs imediatos do `Kinect10.dll` x64 vai de 0x22000C a 0x2200A8 sem o 0x22003C.
  - O "`ReadParametersFromDevice`" da tabela 2.6 é a leitura por 0x220058, 0x22005C e 0x220060, não o passthrough. A marca [DED] daquela linha fica refutada.
- A sequência de bytes do payload `{0xC0, 0, 1, 30, 0}` também não aparece em nenhum dos quatro binários.
- Logo, nem o Windows nem o Xbox leem os 4 bytes que vêm antes da escala (+2…+5 da resposta). A tabela do Windows (seção 2.4) também não aplica A_s/B_s.
- [DEDUÇÃO] Como o Windows usa um cabeçalho de ParamID igual ao do 0x40 (resolução e fps nas palavras 2–3), os 4 bytes podem ser um eco do modo ou um identificador de versão do bloco. Não há como confirmar sem capturar a resposta.

### 8.5 O que isto fecha da seção 6.3
- Fechados:
  - a função do xam que envia o código 40 (0x817FCA90 e 0x817FCAE8 / ordinal 2156);
  - a origem dos 48 bytes (arquivo 0x3E00 na flash do sensor);
  - o comando do passo 5 (GM 0x16/0xC0, já sabido);
  - os 12 passos;
  - 0x15 e 0x2EF no Xbox (não são gravados).
- Continuam abertos:
  - o nome real e o efeito físico de 0x15 e 0x2EF;
  - o que significam a resposta do GM 0x80 e o bit 0x80000 do GM 0x8D;
  - por que o kernel usa um mapa de registradores (GM 0x95) diferente do mapa do Windows;
  - os 4 bytes da resposta 0xC0.
