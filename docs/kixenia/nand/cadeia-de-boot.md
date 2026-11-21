# Cadeia de boot da NAND: o que está provado (xam/kernel 17559, NAND varejo de 16 MiB)

Nenhuma chave aparece aqui. As chaves (1BL, CPU key) ficam em arquivos locais
fora do repositório, e os scripts as leem sozinhos.

## Layout (NAND lógica, sem o spare de 0x10 por página de 0x200)

| Bloco | Offset | Build | Papel |
|---|---|---|---|
| CB_A | 0x8000 | 13182 | 2BL (A) |
| CB_B | 0xA000 | 13182 | 2BL (B) |
| CD | 0x13080 | 13182 | 4BL |
| CE | 0x18100 | 1888 | 5BL: hypervisor + kernel base, comprimidos |
| CF | 0x70000 | 16203 | 6BL (carrega o patch) |
| CG | 0x74560 | 16203 | 7BL (dados do patch do kernel) |

Cabeçalho de cada bloco: magia(2), build(2), qfe(2), flags(2), entrada(4),
tamanho(4); depois 16 bytes de salt (+0x10); o corpo, em RC4, vem de +0x20.

## Derivação das chaves RC4 (cada uma, os 16 primeiros bytes do HMAC-SHA1)

- **CB_A:** `HMAC(chave 1BL, salt do CB_A)`.
- **CB_B:** `HMAC(chave do CB_A, salt do CB_B ‖ CPU key ‖ cabeçalho do CB_A com as
  flags, bytes +6/+7, zeradas)`.
- **CD:** `HMAC(chave do CB_B, salt do CD)`.
- **CE:** `HMAC(chave do CD, salt do CE)`. Provado em 21/11 (ver abaixo).

Em cada estágio o carregador escreve a chave derivada **por cima do salt** na
imagem em memória. Por isso a chave do CD, quando o CE é carregado, está em
`imagem_do_CD + 0x10` (o código do CD usa `r2 = 0x04000000`, o início da própria
imagem, e lê `r2+0x10`).

## Como o CE foi provado

Um critério de entropia **não serve** para o CE: o conteúdo é LZX, e continua com
entropia ~7,99 depois de decifrado. Foi por isso que a derivação correta tinha
sido descartada por engano. O critério certo é o que o próprio carregador do CD
usa (código decifrado do CD em 0xCC8):

`XeCryptRotSumSha( cabeçalho do CE [0:16], corpo decifrado )` tem de ser igual a
20 bytes que o CD guarda em `r2 + 0x24C` (`898bc3f9…`).

O resultado bate exatamente com a chave `HMAC(chave do CD, salt do CE)`, e com
nenhuma das outras (CB_B, CB_A, CPU key).

### XeCryptRotSumSha (lido do código do CD, 0x1CE0 e 0x1D58)

O Xenia só tem essa função como stub. Quatro acumuladores de 64 bits
`s0..s3 = 0`; para cada qword `v` (big endian) da entrada:

    r8 = v + s1;  carry = (r8 < v)
    s3 = s3 - v;  s0 += carry;  flag = (s3 > v)
    s1 = rotl64(r8, 29);  s2 -= flag;  s3 = rotl64(s3, 31)

(a entrada é a do bloco 1, depois a do bloco 2, em qwords inteiros). O resultado
é `SHA1( soma ‖ soma ‖ entrada1 ‖ entrada2 ‖ ~soma ‖ ~soma )`, com `soma` = os 4
acumuladores em big endian (32 bytes).

## CE decifrado e descomprimido: kernel e hypervisor (build 1888)

Corpo decifrado: 352.336 bytes. Enquadramento do LZX (provado: 36 quadros somam
exatamente `0x120000`, o campo do próprio cabeçalho):

- 16 bytes de cabeçalho, com o tamanho descomprimido em +8 (big endian,
  `0x00120000`) e o resto zero.
- Depois, quadros `{tamanho BE16, 0x8000, dados[tamanho]}` até o fim (os últimos 6
  bytes são preenchimento). Cada quadro decodifica 32 KB.
- Concatenando só os **dados** dos quadros, é **um fluxo LZX contínuo** (janela de
  128 KB, `wbits = 17`) com o decodificador `lzxd.c` do Xenia. Tentar decodificar
  quadro a quadro, com o decodificador reiniciado, não funciona.

Imagem descomprimida (`0x120000` bytes):

| Faixa | Conteúdo |
|---|---|
| `0x00000` a `0x3FFFF` | hypervisor (cabeçalho `4E4E0760`) |
| `0x40000` em diante | **`xboxkrnl.exe`**, PE PowerPC big endian (máquina `0x1F2`) |

O kernel está como **imagem em memória**: o deslocamento no arquivo é o próprio
RVA (as seções não estão alinhadas ao arquivo). Base `0x80040000`, entrada em
`0x80050C40`, `SizeOfImage 0xE0000`, 9 seções (`.rdata`, `.pdata`, `.edata`,
`INIT_RO`, `.timing`, `.xedata`, `.text` de 0x907A8 bytes, `.data`, `_KDATA`). Os
campos do cabeçalho PE são **little endian** (o `e_lfanew` é `0xE0`).

Exportações (`.edata`, só por ordinal, 622 posições, 615 com código; todos os
nomes vêm da tabela do Xenia). Endereços de algumas das funções que nos faltavam:

| Função | Ordinal | Endereço |
|---|---|---|
| RtlCaptureContext | 0x119 | 0x80060880 |
| RtlUnwind | 0x147 | 0x8006F9F8 |
| __C_specific_handler | 0x1A5 | 0x8006FE98 |
| RtlRaiseException | 0x136 | 0x8006F538 |
| KeBugCheck / KeBugCheckEx | 0x52 / 0x53 | 0x8005B658 / 0x8005B5C8 |
| VdQuerySystemCommandBuffer | 0x1C8 | 0x80095188 |
| VdSetSystemCommandBuffer | 0x1D8 | 0x80095228 |
| ObTranslateSymbolicLink | 0x113 | 0x80070F78 |
| NtCreateFile | 0xD2 | 0x80057628 |

(`XamInputRawState`, `XGetDisplaySize`, `RmcDeviceRequest`, os `XAudio*` e as
`XeCrypt*` mais novas não são exportações do kernel: ou são do xam, ou não existiam
no build 1888.)

### RtlCaptureContext real (0x80060880)

    li   r0, 23
    stw  r0, 0(r3)      ; ContextFlags = 0x17
    li   r0, -1
    sc                  ; o resto é preenchido pelo atendedor da chamada de sistema
    blr

O kernel só grava `ContextFlags = 0x17` (controle `0x1`, ponto flutuante `0x2`,
inteiro `0x4` e vetor `0x10`) e faz `sc` com `r0 = -1`; quem preenche o CONTEXT é
o hypervisor. A implementação do Xenia gravava `0x5` (só controle e inteiro): era
um palpite, e está errada. O atendedor do `sc` com `r0 = -1` fica no hypervisor
(`hv_1888.bin`), ainda não lido.

### Código real que agora dá para ler

`RtlUnwind` (um embrulho: chama uma rotina interna com `r7 = pilha + 80`) e
`__C_specific_handler` (`(record, frame, contexto, despachante)`, percorre a tabela
de escopos). Isto prova a convenção do SEH, que faltava.

### `__C_specific_handler` (0x8006FE98), lido do kernel 1888

Argumentos `(registro, frame, contexto, despachante)`. O despachante traz o
ControlPc em +0 e a entrada da função em +4. O dado do handler está em
`[Begin - 4]` e é `{count; entradas de 16 bytes {Begin, End, Handler, JumpTarget}}`.

- `ExceptionFlags & 0x66 == 0` (primeira fase): para cada escopo com
  `Begin <= pc < End` e `JumpTarget != 0`, chama o filtro; resultado negativo
  devolve 0 (continuar execução), zero segue para o próximo escopo e positivo
  desenrola até o `JumpTarget`. Sem ninguém, devolve 1 (continuar a busca).
- Com flags de desenrolar: para cada escopo com `Begin <= pc < End`, se o alvo
  (campo em +8 do CONTEXT) estiver em `[Begin, End]` (End inclusivo) para e devolve
  1; se `JumpTarget == 0` roda o finalizador (`ControlPc = End + 4`, argumento 1);
  se o alvo for o `JumpTarget`, para.
- Não provado: o auxiliar que invoca o filtro e o significado exato do campo em
  +8 do CONTEXT.

A lógica pura está em `util/seh_scope_table.h`, com teste `[seh]`.

### `RtlUnwind` (0x8006F9F8) e a rotina interna 0x8006F560, kernel 1888

`RtlUnwind(TargetFrame, TargetIp, ExceptionRecord, ReturnValue)` chama a rotina
interna com o CONTEXT em `pilha + 80`. Provado: `CONTEXT+8 = TargetIp` (é o
campo que o `__C_specific_handler` lê como alvo, o que fecha a dúvida da seção
anterior) e `CONTEXT+0x30 = ReturnValue` (r3). Sem registro cria um com código
`0xC0000027`. Flags: `UNWINDING` (2), mais `EXIT_UNWIND` (4) se não há
TargetFrame; `TARGET_UNWIND` (0x20) só na chamada do handler do frame do alvo.

Por frame: desenrolo virtual, valida (limites da pilha, alinhamento em 8, não
passar do alvo; senão `0xC0000028`), e só chama o handler se os 2 bits altos da
segunda palavra do `.pdata` forem `0xC0000000` e o desenrolo reportar handler.
Disposição 1 segue, 3 soma `COLLIDED` (0x40), qualquer outra levanta
`0xC0000026`. Termina quando o frame é o alvo e restaura o CONTEXT.

Lógica pura em `util/seh_unwind.h`, teste `[seh]`. Ainda não ligada ao
`RtlUnwind` do emulador; falta o desenrolo virtual (`RtlVirtualUnwind`).

### Busca no `.pdata` e `RtlVirtualUnwind`, kernel 1888

A busca da função (0x8006EBE8) é uma busca binária na tabela `.pdata` de 8 bytes
`{Begin, word1}`: `pc < Begin` desce, `pc >= Begin + comprimento` sobe, com
`comprimento = (word1 >> 6) & 0x00FFFFFC` (palavras de 4 bytes nos bits 8..29).
Lógica pura em `util/pdata_lookup.h`, teste `[seh]`.

`RtlVirtualUnwind` (0x8006F078) não usa registros de desenrolar em tabela:
ele **interpreta as instruções do prólogo** lendo o código do guest a partir do
início da função (`lwz r31, 0(ptr)`), classifica cada instrução em uma de 16
classes por um auxiliar (0x8006EC94 em diante, ainda não lido) e despacha por
uma tabela de salto em 0x8006F260 para: restaurar GPR/LR/CR de pilha, restaurar
FPR, ajustar o ponteiro de pilha (`addi`), seguir `__savegprlr_N`/`__restgprlr_N`.
Também trata o caso de função sem prólogo (retorno direto pelo LR). Isto é o
que falta ler para ligar o SEH: o classificador de instruções e as 16 ações.

## Pendente

1. Abrir `xboxkrnl_1888.exe` e `hv_1888.bin` no Ghidra (idioma
   `PowerPC:BE:64:VMX128-32addr`, base `0x80040000` para o kernel) e ler:
   o atendedor do `sc` `-1` (layout completo do CONTEXT: FPSCR, FPRs, vetores), a
   rotina interna do `RtlUnwind` e o `__C_specific_handler`.
2. CF e CG (build 16203 na NAND, 17559 no `xboxupd.bin`): o verificador de
   assinatura está em 0xF18 do CD (magia `0xDB4B`, tamanhos 288 e 512, RC4 de 224
   bytes); o carregador do CF está em 0x690; a chave do CF não foi derivada.
3. Formato do patch CG e aplicação sobre o kernel 1888 (para chegar ao 17559).

Ferramentas (fora do repositório, em `~/Documentos/Projeto/ab-teste/nand/`):
`verifica_ce2.py`, `rotsum.py`, `tenta_lzx.c`, `dis_kernel.py` (desmonta o kernel
por endereço), `cd_code2.asm` (endereços corretos; o `cd_code.asm` antigo está
**errado**: o llvm-mc pula palavras que não decodifica e os endereços derivam) e
os resultados `ce_descomprimido.bin`, `xboxkrnl_1888.exe`, `hv_1888.bin` e
`xboxkrnl_1888_exports.json`. Os binários vêm da sua NAND e não vão ao repositório.
