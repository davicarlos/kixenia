# Buffer de comando do sistema do driver de vídeo (kernel 1888)

Notas de leitura do `xboxkrnl.exe` 1888 (extraído da NAND; as funções são `VdSetSystemCommandBuffer`, `VdQuerySystemCommandBuffer`, `VdGetSystemCommandBuffer` e `VdSetSystemCommandBufferGpuIdentifierAddress`). Nada disto está implementado no Xenia Edge: o que existe lá são só stubs (`VdGetSystemCommandBuffer`, `VdSetSystemCommandBufferGpuIdentifierAddress`), e `VdSetSystemCommandBuffer` e `VdQuerySystemCommandBuffer` nem estão declaradas (10 chamadas de cada, em 10 jogos da coleção).

## O estado do driver

Todas as funções trabalham num objeto do driver de vídeo, que no kernel 1888 está em **0x800F09A0** (`B` abaixo; o mesmo objeto tem ainda os campos do VBlank e da troca de quadros, usados por mais de 20 funções entre 0x80093000 e 0x8009E000).

| Deslocamento | Conteúdo |
|---|---|
| `B+0` | identificador (contagem) do último comando enviado à GPU |
| `B+4`, `B+8` | duas palavras, uma por entrada: a marca da entrada |
| `B+12` a `B+307` | **duas entradas de 148 bytes** (0x94), uma por paridade do contador |
| `B+308` | endereço do **identificador da GPU** (o ponteiro dado a `VdSetSystemCommandBufferGpuIdentifierAddress`); 0 se não foi dado |
| `B+312` | contador de `VdSetSystemCommandBuffer` |
| `B+320` | trava (pega e solta em volta de cada função) |

## O que cada função faz

- **`VdSetSystemCommandBufferGpuIdentifierAddress`** (0x800950D8): com a trava, grava o argumento em `B+308`. (0x80095864 e 0x8009590C zeram esse campo, no desligamento do driver.)
- **`VdSetSystemCommandBuffer`** (0x80095228, um ponteiro): com a trava, soma 1 ao contador, copia **148 bytes** do argumento para a entrada `contador & 1` e zera a marca dessa entrada.
- **`VdQuerySystemCommandBuffer`** (0x80095188, um ponteiro de saída): com a trava, devolve **0** se `B+308` é 0. Senão espera a marca da entrada anterior (`(contador-1) & 1`) ficar diferente de zero e compara, sem estouro, `B+0 - marca` com `B+0 - [B+308]` (o identificador que a GPU escreveu): devolve 1 quando a GPU já passou do identificador da entrada. Com saída não nula copia a entrada para ela. Quem escreve as marcas e a cópia exata não foram lidos.

## Por que não foi implementado

O resultado depende do protocolo entre o driver e a GPU: o identificador que a GPU grava no endereço de `B+308`, as marcas das entradas e `VdGetSystemCommandBuffer` / `VdSwap`. O Xenia não executa esse comando do sistema: `VdGetSystemCommandBuffer` só devolve ponteiros fictícios (`0xBEEF0001`) e o `VdSwap` os ignora. Sem esse modelo, qualquer devolução de `VdQuerySystemCommandBuffer` seria inventada. O único caso provado é o inicial: sem endereço de identificador (`B+308 = 0`), a consulta devolve 0 sem tocar na saída.
