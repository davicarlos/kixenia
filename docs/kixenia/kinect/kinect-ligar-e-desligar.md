# Kinect: quando liga e quando desliga

## No Kixenia

- **Liga** na primeira vez que o título chama o sensor: `XamNui*`, `PsCamDeviceRequest`, a matriz de microfones (`XamVoice*MicArray*`) ou o cliente de cancelamento de eco (`XAudioRegisterRenderDriverMECClient`). É quando `NUIController::device()` cria o `KinectDevice`. Abrir o emulador ou navegar na biblioteca não abre o sensor, e jogos sem Kinect (Gears of War 3, 007 Blood Stone) não importam nenhuma dessas funções. O Kinect Tuner também abre o sensor, porque o usuário pediu.
- **Ao ligar:** câmera e áudio abertos e LED verde fixo (Mca 3, Detroit 1). Depois de uma reconexão o sensor volta piscando, e o LED fica verde de novo.
  - Um firmware de áudio recém-carregado aceita o comando do LED sem efeito enquanto termina de iniciar. O `UsbAudioLibusb::Initialize` espera ele responder a 3 leituras de status seguidas (até 5 s) antes de usá-lo. O vigia do `KinectDevice` manda o verde de novo depois do primeiro quadro da câmera e depois que os microfones ligam.
  - As respostas do firmware são casadas pela tag do comando. Uma resposta atrasada é descartada, e uma mensagem de áudio cortada no meio leva a um reset de porta antes do próximo comando.
- **Desliga** (`KinectDevice::PowerDown`, na ordem de `kinect_power::kPowerDownSteps`): para os streams da câmera (o projetor junto), para os streams dos microfones, para o motor, apaga o LED (Mca 1, Detroit 0) e solta as interfaces USB. Depois disso nenhum comando chega mais ao sensor.
  - Fim do título, volta à biblioteca ou outro título: `Emulator::ResetTitle` e `RelaunchTitle` chamam `NUIController::StopTitleWork` antes de encerrar as threads do título. Ele para o worker do PsCam e a thread de áudio do Kinect, que rodam código do título, com espera limitada a 2 s, e depois desliga o sensor. O `~KernelState` chama de novo antes do reset da tabela de objetos. Esse reset segura a região crítica global, de que a saída de uma thread precisa; antes, o worker do PsCam era parado ali dentro, e o emulador travava ao voltar para a biblioteca.
  - Fechar o emulador (`std::quick_exit`) e `std::exit`: handlers `at_quick_exit` e `atexit`.
  - SIGINT, SIGTERM e SIGHUP (Linux), só se ninguém mais trata o sinal: uma thread desliga o sensor e depois deixa o sinal encerrar o processo como faria. No Windows, `SetConsoleCtrlHandler` para Ctrl+C e para o fechamento do console.
  - SIGKILL, queda de energia ou travamento do host: nada roda. A próxima abertura se recupera: o firmware travado leva um reset de porta (`UsbAudioLibusb::Initialize`), e o LED volta a verde.
- O `xenia-kinect-camera-test` não passa pelo `KinectDevice`, então o LED fica como `--led` deixou.

## No console (kernel e xam 17559)

- **LED:** só o xam manda. O kernel não tem constante de LED: McaDeviceRequest 0x2C (0x800FF544 → 0x800FFA80 → 0x80108080) monta o CEMD 0x10 com o valor de quem chamou. O xam 0x8180CD08 (chave 0xDEADC0DE) traduz estados abstratos: 0 apagado, 1 vermelho, 2 verde, 3 verde piscando. 0x817F96A8 escolhe o estado pelo status do sensor (0x817FC750):
  - 0 (pronto): verde fixo;
  - 0xC00000A3 (não pronto): verde piscando;
  - 0x8000000F (`KinectDisabled`) ou 0xC0050006 (falha no pedido de atualização do sensor): apagado;
  - 0xC000009D (sem sensor): não manda nada;
  - outros erros: vermelho. 0x817FB4BC também põe vermelho depois de 6 tentativas falhas.
- O LED não depende de título: nada de 0x2B003/0x2B004 chega a 0x8180CD08. No painel, com o sensor pronto, ele também fica verde fixo.
- **Streams:** o título liga e desliga a câmera (PsCam códigos 1/27 e 2). O xam só manda 0, 13, 19, 20, 21, 34, 40, 44 a 47.
- **Fim do título** (`ExTerminateTitleProcess`, 0x80066918, que percorre as notificações em 0x800666D8 por prioridade):
  1. o xam fecha a NUI (0x81696328);
  2. Mca (0x9C) código 29: cancela pedidos e transferências, sem CEMD;
  3. Mic (0x9A) código 6 nas portas 0 a 3;
  4. Detroit: nada;
  5. PsCam (0x97) código interno 4: para o stream.
  
  Ninguém mexe no motor nem no LED.
- **Diferença intencional:** no Kixenia o LED apaga quando o título termina e o sensor é solto, porque a biblioteca não usa o sensor. No console o painel continua verde. Fechar o emulador corresponde a desligar o console, quando o sensor fica sem energia e o LED apaga.
