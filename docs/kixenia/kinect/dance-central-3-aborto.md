# Dance Central 3: o aborto em 0x82311A94

Notas de 2026-11-22 sobre o aborto do Dance Central 3 (`default.xex` solto, imagem em `danccent3`; `.text` 0x822D0000). O jogo roda cerca de 21,8 s (quadro ~440 a ~480, conforme a rodada) e cai.

## O que se prova

- A instrução em **0x82311A94** é `stw r10, 0(0)` (palavra `0x91400000`) e é **do próprio jogo**: com `li r10, 1` logo antes, escreve 1 no endereço 0. O Xenia a reporta como violação de acesso de escrita em `0x100000000` (o endereço 0 do convidado). O console real cairia do mesmo jeito.
- A função que a contém, **0x82311A68**, guarda o argumento num global (0x82D6B804), chama 0x827FBC80 com o ponteiro 0x82B11A40 e então faz essa escrita: é o ponto fatal do jogo.
- Ela só é chamada de **0x82313050**, dentro do tratador de asserções **0x82313028**: monta uma mensagem com os dois argumentos (0x82312 6B0), chama o ponto fatal e seria seguida do destrutor. Ou seja, o jogo **falhou uma asserção** (um `MILO_FAIL`/assert; os stubs que chegam a 0x82313028 trazem um arquivo e um número de linha, por exemplo `li r4, 339` em 0x82313014).
- Nenhuma cadeia de texto da asserção ficou na pilha, e o tratador de queda do Xenia não desenrola os quadros. O `GuestStackCandidates` acrescentado ao crash dump mostra, para esta queda, os endereços de retorno prováveis `82313054 82803C80 827FC5E0`; `0x82803C70` é uma função que chama 0x82803B98 e, se ela devolve 0, chama um tratador virtual com `(2, 0)`.

## O que não se prova

- **Qual asserção** falhou. Não há o texto nem o arquivo/linha de origem.
- A hipótese de que a causa seja o `xlrc.xex` (o log lista `XLRC: 2.0.21173.0` entre as bibliotecas) ou a rede (pouco antes aparece `XMsgStartIORequestEx: app 0xF1 undefined (message 0x800002)`, `XNetStartup` e `WSAStartup`) é só uma suspeita: o aborto vem ~20 s depois e nada ligou uma coisa à outra.

## Contexto do log

Antes do aborto: o `Bink Snd` e a thread de entrada 0x82310C80 (carrega `grammar\en-us\*.cfg`, a gramática de voz) terminam no mesmo quadro; `update:\gen`, `update:\Database.xmplr`, `update:\NuiIdentity.bin.be` e `UPDATE:\nuisp1033` não existem (dispositivo de atualização ausente).

## Como seguir

O mais curto é achar o texto da asserção: parar o jogo em 0x82313028 e ler `r3` (o arquivo) e `r4` (a linha), ou registrar essa chamada. Com o arquivo e a linha, o `xlrc.xex`, o app 0xF1 ou a gramática de voz deixam de ser suspeitos e passam a ser causa ou não.
