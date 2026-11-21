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

## Estado do CE decifrado

352.336 bytes (corpo de 0x18100+0x20 até o tamanho alinhado a 16). Começa com 12
bytes de cabeçalho (`00000000 00120000 00000000`) e o fluxo LZX. Com início em
+0x14 e janela de 128 KB (`wbits = 17`) o **primeiro quadro descomprime** (32 KB,
começando com `4E4E0760 …`); o segundo falha ("match offset beyond LZX
stream"): os quadros têm um enquadramento próprio, ainda não decifrado (provável
cabeçalho por chunk, como na compressão normal do XEX).

## Pendente

1. Formato dos quadros do CE e descompressão completa (kernel + hypervisor 1888).
2. CF e CG (build 16203 na NAND; 17559 no `xboxupd.bin`): o verificador de
   assinatura está em 0xF18 do CD (magia `0xDB4B`, tamanhos 288 e 512, RC4 de 224
   bytes); a chave do CF ainda não foi derivada (o carregador do CF está em 0x690).
3. Formato do patch CG e aplicação sobre o kernel 1888.

Ferramentas (fora do repositório): `~/Documentos/Projeto/ab-teste/nand/`
(`verifica_ce2.py`, `rotsum.py`, `tenta_lzx.c`, `cd_code2.asm` com endereços
corretos; o `cd_code.asm` antigo está **errado**: o llvm-mc pula palavras que não
decodifica e os endereços derivam).
