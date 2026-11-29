# Avatares do Xbox 360

Como o sistema entrega os avatares aos jogos, o que o Xenia Edge faz hoje e o que muda nos jogos Kinect. Análise do `xam.xex` da atualização 17559 (projeto Ghidra `~/Kixenia/kinect-sdk-re/ghidra-projects/xamvmx`, linguagem VMX128, sem análise automática; decompilação em `~/Kixenia/kinect-sdk-re/xam-nui/avatar/`).

Relacionado: [Kinect-Sports-Season-Two](../kinect/jogos/kinect-sports-season-two.md), [Kinect-Sports](../kinect/jogos/kinect-sports.md), [Kinect-Adventures](../kinect/jogos/kinect-adventures.md), [Kinect-Joy-Ride](../kinect/jogos/kinect-joy-ride.md), [Kinect-Xenia-Edge](../kinect/kinect-xenia-edge.md), [Funcoes-XAM-Indice](../xam/funcoes/README.md), AvatarEditor.xex, Guide.AvatarMiniCreator.xex.

> [!TIP]
> **Funções**
> Cada função de avatar do xam 17559 (exports, avatarcore e avatarsyscore, 497 ao todo) tem uma nota, com o que faz, quem chama, o que chama e o decompilado: Avatar-Funcoes-Indice.

## Arquitetura

As exports `XamAvatar*` quase não fazem nada sozinhas: cada uma manda uma **mensagem a um app do sistema**, e são dois, ambos **embutidos no próprio xam** (tabela de apps do sistema em 0x815F91F0, 16 bytes por app: nome, ID, tratador, flags):

| App | Nome | Tratador | Papel |
|---|---|---|---|
| 0xF2 | `avatarcore.xex` | 0x81965AC0 | partes do corpo, roupas, texturas, animações, avatares aleatórios |
| 0xF3 | `avatarsyscore.xex` | 0x81981740 | o avatar (manifesto) de cada perfil |

`XamAvatarInitialize` (0x816755E8) carrega o avatarcore com `XamLoadSysApp(0xF2, …)` (0x816BD7A0) **na memória que o próprio jogo cede**: a área começa em `unk5 + 1 MB` e tem `unk6 − 1 MB` (os jogos passam 3 MB em `unk6`, 0x00300000). Depois manda 0x600001 com os 5 ponteiros de função que o jogo passou e 0x28 bytes de parâmetros. Se algo falhar, descarrega o app.

O avatarcore trata três grupos de mensagem (0x81965AC0):
- **0x600001 (iniciar)**: 0x819652F8.
- **0x600005 e 0x60000A (síncronas)**: tratadores 0x81964D00 e 0x81964CE0, chamados por 0x819653C0.
- **Demais (assíncronas)**: 0x819659D0 cria um item de trabalho de 0x48 bytes e o põe na fila (0x819658E8) de uma thread de trabalho; o tratador de cada mensagem vem de uma tabela (0x81964F70 → descritores em 0x81632D78).

## Exports e mensagens

`XMsgStartIORequest` = 0x816A2CF0 (assíncrono, com XOVERLAPPED), `XMsgProcessRequest` = 0x816A2F88 (síncrono).

| Export | Ordinal | App | Mensagem | Tratador no app | Xenia |
|---|---|---|---|---|---|
| `XamAvatarInitialize` | 1500 | 0xF2 | carrega o app + 0x600001 | 0x819652F8 | stub: falha (`~0`) a menos que `allow_avatar_initialization` |
| `XamAvatarShutdown` | 1501 | 0xF2 | 0x600002 / descarrega | — | stub |
| `XamAvatarGetManifestLocalUser` | 1502 | 0xF3 | 0x600003 | avatarsyscore | stub |
| `XamAvatarGetManifestsByXuid` | 1503 | 0xF3 | 0x600003 | avatarsyscore | stub |
| `XamAvatarGetAssetsResultSize` | 1504 | 0xF2 | 0x600005 (síncrona) | 0x81964D00 → 0x81965EC0 | stub |
| `XamAvatarGetAssets` | 1505 | 0xF2 | 0x600006 | 0x81964D30 → 0x81969848 | stub |
| `XamAvatarGenerateMipMaps` | 1506 | 0xF2 | 0x600007 | 0x81964E20 | stub |
| `XamAvatarGetAssetBinary` | 1525 | 0xF2 | 0x600008 | 0x81964D80 | — |
| `XamAvatarSetManifest` | 1508 | 0xF3 | 0x600009 | avatarsyscore | — |
| `XamAvatarSetCustomAsset` | 1507 | 0xF2 | 0x60000A (síncrona) | 0x81964CE0 | stub |
| `XamAvatarGetAssetIcon` | 1523 | 0xF2 | 0x60000B | 0x81964DD0 → 0x8196AE88 | stub (só rede) |
| `XamAvatarBeginEnumAssets` | 1512 | 0xF2 | 0x60000C | 0x81964EA8 | — |
| `XamAvatarEnumAssets` | 1514 | 0xF2 | 0x60000D | 0x81964EF0 | — |
| `XamAvatarEndEnumAssets` | 1513 | 0xF2 | 0x60000E | 0x81964F28 | — |
| `XamAvatarLoadAnimation` | 1511 | 0xF2 | 0x60000F | 0x81964E70 → 0x81968390 | stub |
| `XamAvatarGetMetadataRandom` | 1515 | 0xF2 | 0x600010 | 0x81964F30 → 0x8196B5C8 | stub |
| `XamAvatarGetMetadataSignedOutProfileCount` | 1518 | 0xF3 | 0x600013 | avatarsyscore | stub |
| `XamAvatarGetMetadataSignedOutProfile` | 1519 | 0xF3 | 0x600014 | 0x81982660 | aproximada: 0x80070012 (nenhum perfil guardado) |
| `XamAvatarWearNow` | 1524 | 0xF3 | 0x600018 | avatarsyscore | — |
| `XamAvatarManifestGetBodyType` | 1521 | — | lê o manifesto direto (0x8173EE60, 0x8196CA80) | — | stub |

No Xenia Edge são 24 funções de avatar, todas stubs (`src/xenia/kernel/xam/xam_avatar.cc`).

## Partes do avatar (13 categorias)

`XamAvatarGetAssetsResultSize` calcula o tamanho do resultado (0x81965EC0): 0x1F80 bytes fixos (mais 0x3147C com a flag 0x1000) e, para cada categoria pedida, o cabeçalho e os dados alinhados. A tabela fica em 0x816332B8 (16 bytes por categoria: índice, máscara, cabeçalho, dados):

| Categoria | Máscara | Cabeçalho | Dados |
|---|---|---|---|
| 0 | 0x00010000 | 0x800 | 0x53800 |
| 1 | 0x00020000 | 0x400 | 0x12C00 |
| 2 | 0x00040000 | 0x800 | 0xE000 |
| 3 | 0x00080000 | 0x800 | 0x14400 |
| 4 | 0x00100000 | 0x800 | 0xF000 |
| 5 | 0x00200000 | 0x800 | 0xD400 |
| 6 | 0x00400000 | 0x800 | 0xA400 |
| 7 | 0x00800000 | 0x800 | 0x6800 |
| 8 | 0x01000000 | 0x800 | 0x8400 |
| 9 | 0x02000000 | 0x800 | 0x5C00 |
| 10 | 0x04000000 | 0x800 | 0x5800 |
| 11 | 0x08000000 | 0x800 | 0x5C00 |
| 12 | 0x10000000 | 0x800 | 0x19000 |

Qual categoria é qual parte (corpo, cabeça, camisa…) ainda não foi mapeado; a 0, a maior, deve ser o corpo.

`XamAvatarGetAssets` manda 1000 bytes do manifesto do avatar e, a partir de +1000: uma máscara de 16 bits com as partes pedidas e três ponteiros (os buffers do resultado); o avatarcore resolve em 0x81969848.

## O manifesto (1000 bytes)

O avatar de um perfil é um **manifesto** de 1000 bytes (0x3E8): o que o avatarsyscore devolve em `GetManifestLocalUser` e o que o jogo manda em `GetAssets`. Campos vistos até agora (funções de acesso em 0x8196C588–0x8196C600):

| Deslocamento | Tamanho | Conteúdo | Onde |
|---|---|---|---|
| +0x120 | 16 | ID do **corpo** | `ManifestGetBodyType` (0x8196CA80) compara com os IDs em 0x81632E68 e 0x81632E78; 0x8196C5C0 |
| +0x140 | 16 | outro ID de parte; tem de ser não nulo | 0x8196C5D0 |
| +0x380 | 8 | identificador que o xam usa para buscar o avatar num serviço (`*piRam81a81114 + 0xC`) | 0x8196C588, 0x8196C5E0 |
| +0x387/+0x388 | 5 | marca: zerada, o `GetAssets` busca pelo identificador de +0x380 (flag 0x1000000); senão usa o manifesto (flag 0x800000) | 0x8196C598, 0x8196C5F0 |

IDs de corpo (16 bytes): masculino `00000002 00000001 C1C8F109 A19CB2E0` (`ManifestGetBodyType` devolve 1), feminino `00000002 00010002 C1C8F109 A19CB2E0` (devolve 2); outro valor, 0. O sufixo `C1C8F109 A19CB2E0` é comum a todos os assets do pacote do sistema.

## Como o `GetAssets` monta o resultado

0x81969848: lê a marca do manifesto (0x8196C598), reserva um contexto de 0x2E210 bytes (0x81967C10 → 0x819686B8), escolhe a origem (flag 0x1000000 pelo identificador de +0x380, ou 0x800000 pelo manifesto) e começa o carregamento (0x81969350: guarda as partes pedidas em +0x11A2 do contexto, as flags em +0x11A8 e o tipo de corpo em +0x11A0; exige os IDs de +0x120 e +0x140 diferentes do ID nulo em 0x81618000; prepara o resultado com 0x81966030 e começa com 0x81968D88). Depois repete 0x81969490 enquanto ele devolver "pendente" (0x8000000A), consultando o cancelamento do jogo a cada volta, e libera o contexto (0x819692C0, 0x81967D30).

## De onde vêm as partes: o pacote `AvatarAssetPack`

O avatarcore abre, ao iniciar (0x8196B728):
1. monta o pacote **`\System??\AvatarAssetPack`** (0x816EFD80, nome em 0x81632E38);
2. abre `AvatarAssetPack:\AvatarAssetPack.toc` (formato `%s:\%s` em 0x815FCAE8) com o leitor 0x8197E238 → objeto global 0x81B4B1FC, que deve ter versão 2 ou 1 (método +0x24; +0x30 inicia);
3. se a versão não bater, abre também `AvatarAssetPackLegacyV1.toc` com o leitor 0x8197D400 → objeto 0x81B4B200.

O desligamento (0x8196B5F0) libera os dois objetos e desmonta o pacote. `GetMetadataRandom` é o método +0x34 do objeto 0x81B4B1FC (0x8196B5C8).

**Os jogos trazem esse pacote.** O arquivo `AvatarAssetPack` na pasta do jogo é um pacote **PIRS assinado pela Microsoft**, idêntico no Adventures, no Joy Ride e no Nike (MD5 `c9465b61a52e65b1965702d16d6f3aca`, 13,8 MB): é o pacote de avatares do sistema, que os jogos levam para instalar no console. Dentro dele há um único arquivo, **`AvatarAssetPack.toc`** (13 661 900 bytes; extraído em `~/Kixenia/kinect-sdk-re/avatar/pack-adventures/`). Não há `AvatarAssetPackLegacyV1.toc`.

### Formato do `.toc`

Leitor no xam: objeto composto de 0x9C bytes (0x8197E190 → construtor 0x8197E020, cinco vtables a partir de 0x81634384) que junta três componentes (0x8197DB78): o leitor do arquivo (0x8197D2F0 → objeto de 0x1B0 bytes, vtables 0x81634198/0x81634170/0x81634164/0x81634188), um de 0x81981290 e um de 0x81980960. O leitor abre o arquivo (0x8197D060 → 0x8197E718) e lê o cabeçalho (0x8197CA98); a leitura em si é um `ReadAt(arquivo, deslocamento, buffer, tamanho)` (0x8197E4F8).

**Três versões**, pelo GUID dos primeiros 16 bytes (0x8197CA98, 0x8197CC18):

| GUID | Cabeçalho | Entrada *i* | Tamanho da entrada |
|---|---|---|---|
| `9AD6EBCE-6262-4EEB-8A82-A3F70B817369` (v1) | 0x20 bytes | `0x20 + i × 0xF8` | 0xF8 |
| **`8A762DF4-C067-4B66-B4EE-56466B1B8280` (v2, o pacote dos jogos)** | 0x28 bytes | `0x28 + i × 0xF8` | 0xF8 |
| `580A07D6-4BCD-40BE-BF37-254BE826FB0B` (v3) | 0x30 bytes | `0x30 + i × 0x10C` | 0x10C |

**Cabeçalho v2** (lido para +0x168 do leitor; métodos 0x8197C0F8, 0x8197C150, 0x8197C1A8 devolvem +0x180/+0x184/+0x188):

| Deslocamento | Valor no pacote | Conteúdo |
|---|---|---|
| 0x00 | GUID | versão |
| 0x10 | `01C8F109 A19CB2E0` | base dos IDs |
| 0x18 | 2 | ? |
| 0x1C | **0x502 = 1 282** | **número de entradas** (a enumeração 0x8197CE48 vai até ele) |
| 0x20 | 2 | ? |
| 0x24 | 0 | ? |

**Entrada v2 (0xF8 bytes)**; o leitor a converte para um registro de 0x10C bytes (0x8197E428) e a enumeração entrega ao chamador registros de 0x2C4 bytes:

| Deslocamento | Tamanho | Conteúdo |
|---|---|---|
| +0x00 | 4 | **máscara da parte do avatar** (ver abaixo) |
| +0x04 | 4 | `01010100`, `02010100`, `01000000`… |
| +0x08 | 0x90 | dados (zeros na maioria) |
| +0x98 | 4 | número do asset (0x193, 0x2711…) |
| +0x9C | 16 | **ID do asset**: `01000000 03C00001 C1C8F109 A19CB2E0` (roupas, 266 com tipo 0x01), `00000004 01AF0003 C1C8F109…`; 881 entradas têm o ID zerado e são identificadas pelo número de +0x98 |
| +0xAC | 16 | zeros em todas |
| +0xBC | 13 × 4 | deslocamentos dos **nomes do asset em 13 idiomas** (UTF-16 big-endian, na área 0x4DA18–0x83BCC); a conversão troca os zeros pelo segundo valor |
| +0xF0 | 4 | **início do bloco de dados** do asset |
| +0xF4 | 4 | **tamanho do bloco** |

Os blocos são contíguos de 0x83BCC até o fim do arquivo (0xD076CC). **Todos começam com `STRB`** (`53545242`), o mesmo formato que os jogos mandam em `XamAvatarSetCustomAsset` (o [Kinect-Sports](../kinect/jogos/kinect-sports.md) manda três: tamanhos 0x254, 0x2A0, 0x238). Exemplo: a entrada 44 (máscara 0x20, número 0x193, ID `01000000 03C00001…`) é "Moccasins" / "モカシン" / "Mokkasins", bloco em 0x1B9528 com 0x5B70 bytes.

**Máscara da parte** (+0x00) e quantas entradas há de cada uma no pacote (nomes deduzidos dos assets, a confirmar):

| Máscara | Entradas | Parte provável |
|---|---|---|
| 0x01000000 | 230 | sem ID; animações ou traços do corpo |
| 0x00000000 | 203 | sem ID nem dados (bloco vazio) |
| 0x00000004 | 178 | cabelo |
| 0x00000008 | 90 | camisa (parte de cima) |
| 0x00000010 | 54 | calça (parte de baixo) |
| 0x00000208 | 47 | parte de cima + 0x200 (vestido/conjunto) |
| 0x00002000 | 45 | ? (IDs `00040000…`) |
| 0x00040000, 0x00400000 | 45, 41 | traços do rosto (sem ID) |
| 0x00000020 | 36 | **sapatos** (confirmado: "Moccasins") |
| 0x00000040, 0x00000100, 0x00000400, 0x00000800 | 34, 34, 34, 16 | acessórios (chapéu, óculos, brincos, anel?) |
| 0x00800018 | 15 | roupa inteira (parte de cima + de baixo + 0x800000) |

Interpretador: `~/Kixenia/kinect-sdk-re/avatar/toc.py` (gera `toc.json` com as 1 282 entradas).

Falta: como os IDs do manifesto (`00000002 00000001 …` dos corpos) chegam às entradas sem ID (pelo número de +0x98?), e a área de +0x08 que algumas entradas usam.

## Formato STRB ("Structured Binary")

Cada asset do pacote é um STRB; o nome vem da mensagem de erro em 0x816331EC ("Location not recognized as a Structured Binary", e "Structured Binary version too high" em 0x8163321C). O xam o grava em 0x8196DA48 e o lê em 0x8196DBE8; os blocos são percorridos por 0x8196DF68 e 0x8196E0E8, e os campos lidos com a largura que o cabeçalho manda (0x8196DD88: 1, 2, 4 ou 8 bytes, trocando a ordem dos bytes com os descritores `s`, `i`, `ll` de 0x81633240–0x81633248).

**Cabeçalho** (versão 1, a do pacote):

| Deslocamento | Conteúdo |
|---|---|
| 0x00 | `STRB` |
| 0x04 | versão (0 ou 1; o leitor recusa acima de 1) |
| 0x05 | flag de ordem de bytes (0 no pacote) |
| 0x06 | 16 bytes: GUID do formato, `59BDE08B-4909-4EE4-B991-ADA87B7C0B6B` em todos os assets |
| 0x16 | largura do **tipo** de cada bloco: 1 |
| 0x17 | largura do **tamanho** (e do terceiro campo) de cada bloco: 4 |
| 0x1A | **alinhamento**: 4 |
| 0x1C | número do asset (por exemplo 0x025A, 0x02AF) |
| alinhar(0x1D) = 0x20 | primeiro bloco |

**Blocos**: tipo (1 byte), tamanho (4 bytes, big-endian), um terceiro campo (4 bytes, sempre 1 no pacote); o corpo começa no próximo múltiplo do alinhamento (0x0C) e o bloco seguinte em `corpo + alinhar(tamanho)`. Os 1 079 assets com dados do pacote são lidos assim do começo ao fim, sem sobra (`~/Kixenia/kinect-sdk-re/avatar/strb.py`).

**Tipos de bloco** e onde aparecem:

| Bloco | Em quais assets | Provável conteúdo |
|---|---|---|
| 8 (15 bytes, sempre o primeiro) | todos | descritor do asset (`02 03 01 00 00 00 04 …`, `02 01 03 …`) |
| 3, seguido de 7 nas roupas | cabelo (0x4), camisa (0x8), calça (0x10), sapatos (0x20), 0x40, 0x100, 0x400, conjuntos (0x208) | **modelo 3D**; o 7 (28 bytes, `01000000 000000FF …`) vem com as roupas, talvez cores |
| 2 | 0x2000, 0x4000, 0x8000, 0x20000, 0x40000 (traços do rosto) | **texturas** |
| 4 | 0x01000000 (230), 0x80000 (18) | provavelmente **animações** (`XamAvatarLoadAnimation`) |
| 1 | 0x400000 (41) | ? (`6C000000 0080A041 47000000 …`) |

Os blocos 2 (texturas do rosto) e 3 (modelo) são **LZX com janela de 32 KB**, em quadros: cada quadro tem um cabeçalho de 12 bytes little-endian `{tamanho comprimido, deslocamento na saída, tamanho descomprimido}` e o contexto do LZX é reiniciado a cada quadro (avatarcore 0x81976888 / 0x819767E8, que chamam `LDIResetDecompression` e `LDIDecompress` do kernel). Confirmado: os 585 blocos de modelo e os 187 de textura do pacote descomprimem sem erro com o `lzxd.c` que o Xenia embute (ferramenta `kinect-sdk-re/avatar/lzx/avlzx`, saída em `avatar/descomprimido/`).

Falta: o significado dos 15 bytes do bloco 8 e do bloco 7, e o formato das animações (bloco 4).

## Do bloco descomprimido aos buffers do jogo (0x81974A90)

O `GetAssets` (0x81966450) soma os tamanhos das partes pedidas, reserva o buffer de resultado (alinhado a 16) e o de GPU (alinhado a 4096) do jogo, abre o bloco descomprimido como um fluxo (0x81976080, 0x819766B0) e chama **0x81974A90**. Não é uma conversão pesada: é um desserializador de campos empacotados em bits, LSB primeiro (0x8197A388 lê `n` bits a partir do bit `k`; 0x81970E40 é a versão de 16 bits), que copia os dados para os dois buffers corrigindo ponteiros. O formato abaixo foi conferido: o decodificador em Python (`kinect-sdk-re/avatar/malha.py`) consome **os 585 blocos de modelo do pacote até o último byte**, e a malha dos mocassins renderizada (`render_obj.py`) sai certa.

### Ordem do fluxo

```
cabeçalho 0x30 → malhas (N) → texturas (M) → costuras
```

**Cabeçalho** (12 × 32 bits): bytes usados no resultado, bytes usados na GPU, tamanho da área de texturas na GPU, tamanho dos vértices, tamanho dos índices, N, M, deslocamento dos vértices na GPU, dos índices na GPU, das malhas no resultado, das texturas no resultado, tamanho mínimo. O contexto de 0x34 bytes do componente guarda os 7 primeiros e os ponteiros: +0x1C resultado, +0x20 GPU, +0x24/+0x28 vértices/índices, +0x2C/+0x30 malhas/texturas no resultado.

### Malha (0x819747D8, registro de 0x200 bytes no resultado)

- Cabeçalho de 0x21 bytes: 32 bits (?), 5 bits = nº de subconjuntos, triângulos, vértices, tipo de vértice, stride, ?, deslocamento dos vértices, dos índices.
- Subconjuntos (0x81971408, 0x18 bytes cada, até 20, em +4 do registro): `{tipo, id, …}`. Tipo 1 = faixa de índices `{a16, b16, c32}`; os outros = `{id, cor RGBA float}`, a cor que 0x819709E0 pinta a partir das cores do manifesto (ids 0x16–0x18 são cores calculadas depois em 0x81966450).
- **Vértices**: tipos 1 a 7, stride `0x1C + 4·tipo`. Cabeçalho de 0x1B2 bits: contagem, escala, origem xyz, 3 larguras de 6 bits, e 4 descritores `{bits, soma}` (em bits 0xD2/0xB2, 0x112/0xF2, 0x152/0x132, 0x192/0x172). Cada vértice: posição quantizada, depois 4 campos `valor + soma` (+0x0C normal empacotada, +0x10, +0x14, +0x18), depois `2·tipo` valores de 16 bits (UVs em half float).
- **Posição** numa rede hexagonal compacta (0x81970FA0): `y = qy·s·1,633 + oy`, `z = qz·s·√3 + oz (+ s·√3/3 se qy ímpar)`, `x = qx·s·2 + ox (+ s se qy⊕qz ímpar)`. Os passos {2, 2·√(2/3), √3} são calculados em 0x81A70F50 e guardados em 0x81A975C0.
- Se o modo de coordenadas (0x81A975E0, 2º argumento do `Initialize`) não for 1, inverte o sinal de z e dos 10 bits altos da normal.
- **Índices** (0x81971658/0x81971730): cabeçalho de 8 bytes `{contagem, soma16, bits16}`, cada índice com `bits` bits mais a soma, gravado em 16 bits.
- No pacote: tipos de vértice 3 (509 malhas), 2 (116) e 6 (2).

### Textura (0x81978680, registro de 0x2C bytes)

8 bytes `{deslocamento na GPU, tamanho}` e cabeçalho de 0x21 bytes: formato, largura, altura, tamanho, tamanho da fatia, nº de fatias, 1 bit "vazia", 1 bit "precisa de tiling", bytes por linha e nº de linhas. Depois vêm as linhas de blocos. O tamanho e o tiling vêm de duas funções de uma tabela em 0x81A975CC. Por padrão ela aponta para o XGraphics que o próprio xam traz (0x81977AB8 → 0x817F7BC8/0x817F7718; 0x81977E38 → 0x817F87C8 = tiling), e o jogo pode trocá-la no `Initialize` (0x81977C80). Formatos no pacote: 0x1A200054 (DXT5, 1191), 0x1A200152 (222), 0x1A200052 (DXT1, 144), 0x1A200154 (51). 272 texturas pedem tiling na carga.

### Costuras (0x81971CA8)

Blocos `{contagem, soma, bits}` (até 400 valores cada) de pares (origem, destino) de deslocamentos no vertex buffer. Para cada par, copia a posição e os 8 bytes de +0x10 de um vértice para o outro. Um bloco de contagem ímpar encerra a lista.

### Estrutura de topo do resultado (0x81967628)

No início do buffer de resultado fica um cabeçalho R de 0x14 bytes: ponteiro para um bloco de 0x1B10 bytes, ponteiro para o corpo (0x5C, só com o bit 0x1000), nº de partes, ponteiro para 13 cópias de 0x20 bytes dos registros de parte do manifesto, e ponteiro para 13 contextos de componente de 0x34 bytes. Com o corpo, o xam também reserva 0x1B10 + 0x5990 + 0x28000 bytes, o que dá os 0x3147C fixos (**corrigido** no commit f59d22cb0: o valor é atribuído, não somado aos 0x1F80).

## Do manifesto à lista de peças

**Layout do manifesto (M, 0x3E8 bytes):** `M+0x0C + i·0x10` (i<3) IDs de forma; `M+0x3C + i·0x20` (i<6) registros de textura do rosto; `M+0xFC + i·4` cores D3DCOLOR; `M+0x120` e `M+0x140` as duas partes do corpo; `M+0x160 + i·0x20` até 13 roupas `{ID16, máscara16, 3 cores}` (a contagem é o nº de IDs não nulos seguidos, 0x8196C650); `M+0x300 + k·0x20` os padrões das 4 categorias obrigatórias (máscaras 0x20, 0x10, 0x8, 0x4, tabela 0x816331A0); `M+0x380` identificador de 64 bits.

**Fila do `GetAssets`** (0x81968D88): corpo A se a máscara dele cruza a pedida (cores 0x16 = cor 0 do manifesto e 0x1B = pele); corpo B (cores 0xD–0x15 = cores 0–8); as roupas cuja máscara cruza a pedida (cores 0x16–0x18 = as 3 do registro, mais a pele); com o corpo B, também os 6 slots de textura do rosto (tipo 2) e as 3 formas (tipo 3). Cada peça vira um contexto de 0x1A0 bytes (0x81968790), com até 10 cores `{float4, id}`. A cor sai de `vupkd3d` + `madd(32896,5, v, −32896,5)` = canal/255.

**De onde vem cada ID** (0x8196A3F0, pelo nibble `(id >> 8) & 0xF`): 0 = pacote do sistema; 1–2 = conteúdo do título/marketplace; 0xF = asset do próprio jogo.

**IDs do pacote:** `{máscara32, índice16, tipo de corpo16}` + `C1C8F109A19CB2E0`. **O índice é a posição da entrada no TOC** (sem +1), e a máscara da entrada (+0) tem que bater com a palavra 0 do ID. O campo de 16 bytes em +0x9C da entrada não é o ID dela (só 401 de 1282 têm algo ali). Os corpos fixos são `00000002 0000 0001` (masculino, entrada 0) e `00000002 0001 0002` (feminino, entrada 1), em 0x81632E68/0x81632E78.

**Descritor do asset** (bloco 8 do STRB, 0x8196EE50): `{versão 2, tipo de corpo, tipo do asset (1 componente, 2 textura, 3 forma), categoria/slot, ?, versão de skin}`. A versão de skin esperada é `2 − (v < 3)`, onde `v` é o 1º argumento do `XamAvatarInitialize` (global 0x81B4B238); o 2º argumento é o modo de coordenadas (0x81A975E0; diferente de 1 inverte z).

## `XamAvatarSetCustomAsset` (handler 0x81965B98)

**Recebe 6 argumentos:** tamanho, dados STRB, nº de cores, cores, slot habilitado e **manifesto**. O Xenia declarava 5. **Altera o manifesto do jogo**: monta um ID com a categoria na palavra 0, origem 0xF no byte 6, tipo de corpo no byte 7, tamanho nos bytes 8–11 (byte 8 = 0xC0) e **o endereço do STRB** nos bytes 12–15. O `GetAssets` lê o asset direto da memória do jogo.
- **Tipo 1**: registro `{ID, máscara = categoria, 3 cores (padrão FF0000/00FF00/0000FF ou as do jogo)}`. Vira o padrão da categoria, se ela for obrigatória; remove as roupas que colidem; entra na lista; os padrões que ficaram descobertos voltam (0x8196D1B0).
- **Tipo 2**: o slot 0–5 vira a máscara 0x8000/0x2000/0x4000/0x10000/0x40000/0x20000 e vai para `M+0x3C + slot·0x20`.
- **Tipo 3**: o slot 0–2 vira 0x100000/0x80000/0x200000 e vai para `M+0x0C + slot·0x10`.

## Porte para o Xenia (2026-10-27)

Commit `1768622c0` (worktree `kinect-sistema`, local): `src/xenia/kernel/xam/xam_avatar_assets.{h,cc}`.
- abre `game:\AvatarAssetPack` (pacote PIRS numa pasta do host) e lê o `AvatarAssetPack.toc`;
- `SetCustomAsset` edita o manifesto como o xam;
- `GetAssets` monta a fila, acha cada peça, monta R/partes/contextos e decodifica malhas, texturas (com tiling via `texture_address::Tiled2D` quando pedido) e costuras nos buffers do jogo, e pinta as cores.

**Teste (Kinect Sports, replay de 90 s, avatares ligados):** as 6 peças do tipo 1 do manifesto do jogo são montadas: corpo (0x2) e cabeça (0x1) e cabelo (0x4) do pacote do sistema, e camisa (0x8), calça (0x10) e sapatos (0x20), que são os assets próprios do jogo. O `GetAssets` agora devolve sucesso, sem travar; o jogo segue e rastreia o jogador. **Ainda não foi conferido na tela.**

**Falta:** texturas do rosto e formas (tipos 2 e 3, 0x819672F8/0x81966138, com os codecs 0x8197A078/0x8197A710); o corpo 0x1000 (esqueleto e animações, 0x81966C98/0x81977310); a validação da paleta (bloco 7, 0x81976598); o remapeamento de skin 0x819713A8 (só para assets de outra versão); pacotes dentro de imagens de disco.

## Manifesto real, avatar aleatório, formas, adereços e animações (2026-10-28)

**Manifesto de verdade** (o que o 4D5308C9 passa ao `GetAssets`): `+0x00` 0; `+0x04` peso e `+0x08` altura em float (−1 a 1); `+0x0C` as 3 formas; `+0x3C` os 6 registros de textura do rosto, **cada um termina com 1.0f em +0x10**; `+0xFC` 9 cores; `+0x120` corpo A com máscara 0x2; `+0x140` cabeça com 0x1; `+0x160` roupas `{ID, máscara, 3 cores}`; `+0x300` os padrões; `+0x380` identificador de 64 bits e `+0x388` 5 bytes.

**Avatar aleatório** (0x8197FF28, via método +0x34 do TOC): até 100 por chamada, tipo de corpo 1/2/3. Peso e altura de {−1, −0,5, 0, 0,5, 1}; cada tipo de peça entra por uma probabilidade por corpo (tabela 0x816343C0: chapéu 20/5 %, luvas 5/5, óculos 10/10, pulso 5/20, brincos 1/75, anel 5/75, barba 10/0, 0x20000 20/40; o resto 100 % ou 0 %). O cabelo usa a variante "(Hat)" quando há chapéu: bit 0 do byte 6 da entrada do TOC limpo. Cores: pele de uma paleta natural de 12, cabelo de uma das 6 paletas escolhida pelo grupo da pele (0x81981448), olhos e lábios naturais, sombra e cor 7; sobrancelhas e barba = cabelo, cor 8 = cor 7. Os números vêm do `XeCryptRandom`. O xam ainda distribui as peças por igual dentro do lote (0x8197F1D0, 0x8197FA98).

**Formas e bloco 4** (0x81966138, 0x81975D80): o bloco 4, sem compressão, muda um componente já montado (o do ID no próprio bloco). Primeira parte (0x8197A078, 0x20 bytes + valores): triângulos a esconder, desfeitos copiando o 1º índice nos outros dois. Segunda (0x8197A710, 0x53 bytes + entradas): vértices substituídos, cada entrada = deslocamento em bytes no VB + um vértice quantizado como os do modelo, com escala e origem próprias. Os tamanhos do IB e do VB do alvo vêm no cabeçalho e precisam bater. Conferido: em todas as formas do pacote, bits restantes = quantidade × bits por entrada (ex.: 16 + 3×14 + 32 + 19 = 109). Roupas também trazem bloco 4 para ajustar o corpo que cobrem.

**Bit 0x1000 não é o corpo humano:** só três peças do pacote do sistema o usam, adereços com esqueleto próprio (Generic Sheep, Snore Sheep, TeddyBear Sleep), com bloco 5 (esqueleto). O corpo humano não tem esqueleto nos assets: quem anima é a biblioteca de avatar do jogo. Com o bit, o resultado ganha em +4 uma estrutura de 0x5C, outro bloco de 0x1B10, a animação de 0x5990 e 0x28000 bytes de dados (0x81967628, 0x81967540).

**Pacote do sistema e TOC v3:** o console usa o `AvatarAsset` da atualização (`$SystemUpdate/FFFE07DF00000002`, PIRS de 16 MB), com `AvatarAssetPack.toc` na **versão 3** (GUID 580A07D6-4BCD-40BE-BF37-254BE826FB0B: cabeçalho 0x30, entradas de 0x10C, dados em +0x104/+0x108; mesmos índices) e um `AvatarAssetPackLegacyV1.toc` (44 entradas). Tem os adereços e 60 animações (o dos jogos, 41).

**Animações** (`XamAvatarLoadAnimation`, 0x81968390 → 0x81977310): bloco 1 = cabeçalho de 0x28 bytes + dados. A estrutura do jogo (0x5990 bytes) diz onde ficam os dados (+0x598C) e quanto cabe (+0x5988); o xam copia os dados e só lê os cabeçalhos: duas listas de trilhas (até 72 ossos × 3 quantizações de 0x34 bytes, em +0 e +0x2BEC), uma de até 3 × 2 quantizações (+0x57D8) e até 5 pares (+0x591C). Quantização = escala, origem e 3 larguras de 6 bits, passos na mesma rede hexagonal (0x81A975B4). As animações do pacote têm 71 ossos.

**No Xenia (commits 28eb51525, 85354347d, 7afcff295, 1e0f7404c):** `GetMetadataRandom` e avatar padrão no `GetManifestLocalUser` (guardado no perfil); formas e bloco 4; opção `avatar_asset_package` (pacote do sistema), leitura do pacote de imagens de disco, TOC v2 e v3, área do bit 0x1000 (adereços não montados); `LoadAnimation`. Testado: 4D5308C9 (formas, pacote v3), 4D4A07E6 (imagem de disco, 4 lotes aleatórios, 0x1FFF, animações), Rapala (animações).

## Esqueleto do corpo no resultado (2026-10-28)

Os jogos leem o bloco de esqueleto do cabeçalho do resultado (`{contagem, ossos}` em [0]) e percorrem os ossos **a partir do primeiro sem olhar a contagem** (Kinect Adventures `0x82A73418`, Kinect Sports `0x82558F30`, ambos na biblioteca XAVATAR embutida). Com o bloco zerado, o osso 0 aponta para si mesmo como filho e a recursão estoura a pilha (foi o crash do Kinect Adventures ao montar o primeiro avatar, e o do Season Two).

O corpo humano não tem esqueleto nos assets: ele vem **embutido no xam**, um por versão de skin (`0x81633B78` v1, `0x81633D98` v2; ponteiros em `0x81A975E8`, 0x21A bytes). Ao fim do GetAssets, 0x819660A0 chama 0x81975C00, que lê o esqueleto com o mesmo leitor do bloco 5 (0x81970830) e o escala pela altura (M+8) e pelo peso (M+4) do manifesto.

**O fluxo:** contagem em 32 bits (71 ossos); cabeçalho de 324 bits a partir do byte 0 (a contagem de novo, a quantização das posições e a dos vetores de rotação, 0x92 bits cada, como nas animações: escala, 3 origens, 3 larguras de 6 bits); registros de 56 bits a partir do byte 0x28 bit 4: pai em 8 bits (0xFF na raiz), posição com larguras 17/17/14 na rede hexagonal dos vértices, vetor de rotação com larguras 0 (pose de descanso sem rotação). Posições de um humanoide: quadril a ~0,76 m, cabeça a ~1,14 m (v2 ~5% mais alto).

**O osso (0x60 bytes):** +0 pai, +4 filho, +8 irmão (0x8196F260: o filho é o último osso que o nomeia como pai, os irmãos em cadeia decrescente); +0x10 posição e +0x20 quaternion no espaço do modelo; +0x30 posição e +0x40 rotação relativas ao pai (0x8196F520); +0x50 escala (1,1,1,1). Com modo de coordenadas ≠ 1, z e x/y do quaternion invertidos.

**Escala:** 0x81974E10 faz `escala ×= 1 + (fator − 1)·|valor|` (valor limitado a 1) e o mesmo na posição local da raiz. Altura: osso 0 (0,9 ou 1,1) e osso 19 (1,05 ou 0,9). Peso: 14 ossos (4, 7, 9, 10, 13, 17, 18, 24, 26, 27, 29, 30, 32, 35) com tabelas por tipo de corpo e sinal (`0x816333B0` a `0x81633570`), as negativas com duas variantes pela versão de skin.

**No Xenia Edge (commit f0f7c2a9c):** os dois fluxos embutidos como arrays; `FillStockSkeleton` no fim do `GetAssets`. Kinect Adventures montou 5 avatares em 3 min sem travar. A ordem de multiplicação do quaternion local é a convenção de Hamilton (mundo = pai ⊗ local); como a pose de descanso não tem rotação, só importará quando um esqueleto de adereço (bloco 5) tiver rotações.

## Enumeração do pacote e mipmaps (2026-10-28)

### `XamAvatarBeginEnumAssets` / `EnumAssets` / `EndEnumAssets`
Mensagens 0x60000C, 0x60000D e 0x60000E do avatarcore, atendidas pelo item de trabalho assíncrono (tabela 0x81632D78) e repassadas ao **leitor do TOC** (objeto 0x81B4B1FC, vtable 0x81634384 no composto e 0x81634198 no componente do arquivo; métodos +0xC começar, +0x10 próximos, +0x14 terminar).
- **Begin(?, ?, máscara, tipo de corpo, flags):** os dois primeiros argumentos o leitor ignora. O filtro (0x8197BDA0): o bit 1 do byte 6 da entrada a esconde; o bit 0 a lista no editor e sem ele só entra com a **flag 2**; a máscara precisa de um bit em comum (**flag 4**: igual); o tipo de corpo idem (**flag 8**: igual; **flag 0x10** compara o byte 5 da entrada no lugar do 4); a **flag 1** pede o nome.
- **Enum(buffer, &contagem):** a contagem entra com quantos itens cabem e sai com quantos foram escritos; 0 encerra, com sucesso. Com a versão passada ao `XamAvatarInitialize` abaixo de 4, sempre 0.
- **Item de 0x2C4 bytes** (0x8197E300): +0 o ID de 16 bytes da peça (o mesmo dos manifestos), +0x10 máscara, +0x14/+0x15 bytes 4 e 5 da entrada, +0x18 byte 6, +0x1C cópia dos bytes 7 a 0x97, +0xC0 a palavra +0x98, +0xC4 0x20 bytes de +0x9C, +0xE4 o nome (UTF-16BE, até 63 caracteres, terminador em +0x162), +0x164/+0x168 deslocamento e tamanho dos dados, +0x2C0 o bit do pacote (1 no principal).
- **No Xenia:** `avatar::BeginAssetEnumeration` / `EnumerateAssets` / `EndAssetEnumeration` em `xam_avatar_assets.cc` fazem o mesmo sobre o TOC já carregado, com o nome no idioma de `user_language`. Nenhum dos jogos testados chama a enumeração (é do editor de avatares e da loja), então foi conferida só pela leitura do xam.

### `XamAvatarGetInstrumentation` e `XamAvatarReinstallAwardedAsset`
Endereços pela tabela de exportação do xam 17559 (`exports.csv`). **`GetInstrumentation`** (1522, 0x816755D0) é a função inteira: ignora o primeiro argumento, grava 0 no segundo se não for nulo e devolve 1; **implementada** como é. **`ReinstallAwardedAsset`** (1526, 0x8169D2F0) chama 0x8169C308 com o objeto guardado em 0x81A9F850: se ele tem um ativo premiado esperando (+4636 ≠ 0), copia o nome (+5748) para o buffer do jogo, com o tamanho dado, grava o valor de +4648 no terceiro argumento (se não nulo) e devolve 1; senão devolve 0 sem tocar em nada. O Xenia não guarda prêmios, então devolve sempre 0 (aproximada). O thunk 0x81674FC8 (mensagem 0x600017 do avatarsyscore) **não** é nenhuma dessas: não é exportação.

### `XamAvatarSetCustomAsset` (export 1507, thunk 0x81675038 → mensagem 0x60000A → 0x81965B98)
Seis argumentos num pedido síncrono ao app 0xF2. Conferido contra o xam: toda falha é `E_FAIL` (0x80004005), na ordem leitura do STRB, tipo de corpo do manifesto (export 1521) com algum bit em comum com o do ativo, versão de skinning igual a 2 quando a versão do `Initialize` é 3 ou mais e 1 senão; o ID leva a categoria, o byte 6 com 0xF, o byte 7 com o tipo de corpo, o tamanho com o byte 8 = 0xC0 e o endereço; o tipo 1 aplica a peça (0x8196D1B0) **ignorando o resultado** (manifesto cheio não é erro) com 3 cores (as dadas sobre `FFFF0000`, `FF00FF00`, `FF0000FF`); os tipos 2 e 3 exigem `slot_enabled`. O leitor de STRB (cabeçalho em 0x8196DBE8, tamanho do cabeçalho de bloco em 0x8196D6D0) confere com o do Xenia para os arquivos reais: `STRB` nos 4 primeiros bytes, versão em `file[4]`, GUID do formato (igual ao `kStrbFormat`) em +6, alinhamento em `file[0x1A]`, primeiro bloco em `align(0x1D)` e cabeçalho de bloco de 9 bytes. **Diferenças só em entradas que arquivo real não tem**: o xam aceita a versão 0 (cabeçalho de 20 bytes, alinhamento 1, primeiro bloco em 0x1A) e tamanhos de ID/intervalo diferentes de 1 e 4 (cabeçalho de bloco = `file[0x16] + 2·file[0x17]`); o Xenia recusa os dois e usa alinhamento 4 se `file[0x1A]` for 0. Por isso continua aproximada.

### `XamAvatarGetAssetIcon` (mensagem 0x60000B → 0x8196AE88)
O tratador (0x81964DD0) é o do `GetAssetBinary` (0x8196AB10) com o argumento de modo em **1** no lugar de 0 (0x8196AE88 e 0x8196AE70 só trocam esse registrador e saltam). Na rotina que nomeia o recurso (0x81969B88) o modo 0 monta o caminho do `asset_v2.bin` (`%s/%08x/avataritems/v2/%s.bin`) e o modo 1 monta a **URL** `%s:%s/global/t.%08x/avataritem/%s/128`, com as configurações `AvatarPictureUriRoot` e `AvatarPictureUriPort`, o ID do título e o GUID do item (formato `%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x`). O pedido vai ao app de sistema 0xFE (0x81969F20): o ícone de 128 pixels vem do serviço de imagens de avatar, **pela rede**. **No Xenia continua stub**: o emulador não acessa a rede, e nenhum dos 97 jogos da coleção importa essa função (é da loja e do editor). O que o sistema devolve quando o download falha não foi lido.

### `XamAvatarGenerateMipMaps` (mensagem 0x600007 → 0x8196B1E8)
Junta as texturas do resultado do GetAssets que ainda não têm mipmaps (até 234), ordena e gera os níveis de cada uma no buffer de mipmaps (0x81978C90): descomprime o nível 0 (DXT1/DXT5 com rotinas próprias, outros formatos pela XG), reduz à metade a cada nível e recomprime, cada nível alinhado a 4 KB, limite 0xA0000 por textura. **No Xenia continua stub** (responde sucesso sem gerar): precisaria de um codificador DXT. 14 jogos da coleção a importam (Adrenalin Misfits, Crashed Ice, Crossboard 7, Home Run Stars, Kinect Adventures, Motion Explosion, Rapala, Sonic Free Riders, Wreckateer e outros), mas só a chamam com `XamAvatarInitialize` aceito, que é desligado por padrão; nenhuma chamada apareceu nas rodadas. Lido em 0x8196B1E8: percorre as categorias do resultado (52 bytes cada, em +16, a contagem em +8) e as texturas de cada uma (44 bytes, a contagem em +24 da categoria), até 234 no total, e chama o gerador de nível (0x81978C90) com um bloco de trabalho de 0xA0000 bytes. O gerador (0x81978C90, argumentos: descritor da textura, máximo de níveis, tamanho e dados do nível 0, limite e buffer de saída) lê do descritor o formato (+0), a largura (+4), a altura (+8) e os deslocamentos/contagem de níveis (+0x10 a +0x24); calcula o tamanho de cada nível e o alinha a 4 KB; despe o tiling do nível 0, reduz à metade a cada nível (formatos 0x1A200152 e 0x1A200154 por rotinas próprias, 0x18280186 pela XG) e recomprime. As funções de tamanho, de nível e de tiling **vêm da tabela do XGraphics em 0x81A975CC–0x81A975DC** (0x81977F28, 0x81977AB8, 0x81977B50, 0x81977BF8), a mesma que o jogo pode trocar no `Initialize`: portanto o resultado depende de código que o jogo pode fornecer. Por isso **não foi implementada**: exigiria desfazer e refazer o tiling do Xbox 360, decodificar e recodificar DXT sem prova de que o resultado fica igual ao do sistema, e não há chamada real para conferir. Falta ainda o layout exato das duas estruturas (52 e 44 bytes) e o teste de "ainda sem mipmaps" (0x8196B26C).

## O que acontece nos jogos Kinect (levantamento de 2026-10-27)

Cada jogo rodou 90 s com a gravação `kinect_rec_aovivo2`, com `allow_avatar_initialization` desligada (o padrão) e ligada:

| Jogo | Avatares desligados (padrão) | Avatares ligados |
|---|---|---|
| [Kinect-Adventures](../kinect/jogos/kinect-adventures.md) | ✅ roda; chama `Initialize`, recebe falha e `Shutdown` | ✅ roda |
| [Kinect-Joy-Ride](../kinect/jogos/kinect-joy-ride.md) | ✅ roda (idem) | ✅ roda |
| [Kinect-Sports](../kinect/jogos/kinect-sports.md) (4D5308C9) | ✅ roda | ❌ **trava**: lê ponteiro nulo em threads de trabalho depois de `GetManifestLocalUser`, `SetCustomAsset` e `ManifestGetBodyType` (✅ corrigido, ver abaixo) |
| [Kinect-Sports-Season-Two](../kinect/jogos/kinect-sports-season-two.md) | ✅ 3 min ao vivo em GoD (2026-10-28) com o esqueleto preenchido e o Kinect ID copiado da imagem; falta `Modules\GestureLibraryDLLR.xex` no pacote | ✅ passa do carregamento |
| [Motion-Explosion](../kinect/jogos/motion-explosion.md) | ✅ roda | ✅ roda |
| [Rapala-for-Kinect](../kinect/jogos/rapala-for-kinect.md) | ✅ roda | ✅ roda |
| [Adrenalin-Misfits](../kinect/jogos/adrenalin-misfits.md) | ✅ roda | ✅ roda |
| [Carnival-Games-Monkey-See-Monkey-Do](../kinect/jogos/carnival-games-monkey-see-monkey-do.md), [Harry-Potter-for-Kinect](../kinect/jogos/harry-potter-for-kinect.md) | não chamaram `XamAvatarInitialize` em 90 s | idem |
| [Kinect-Rabbids-Invasion](../kinect/jogos/kinect-rabbids-invasion.md) | trava no vídeo de abertura (outro motivo) | idem |

**Conclusão:** nenhum valor global serve. O Season Two precisa dos avatares "aceitos" e o Kinect Sports precisa deles recusados. Enquanto não houver avatares de verdade, a saída é a configuração por jogo: `config/4D5309D6.config.toml` com `[Kernel] allow_avatar_initialization = true` (criada em `~/Kixenia/kinect-tools/storage` e `storage-replay`). O que aparece na tela no lugar do avatar ainda não foi conferido.

**Correção (commit c6e54b054):** o `XamAvatarGetAssetsResultSize` do Xenia devolvia 0 para os dois buffers, então o Kinect Sports reservava buffers nulos e lia o endereço 0. Agora ele devolve os tamanhos do xam (0x81965EC0: 0x1F80 fixos, mais 0x3147C com o bit 12, mais por parte o cabeçalho alinhado a 16 no resultado e os dados alinhados a 4096 no buffer de GPU, pela tabela 0x816332B8). Novo teste de 90 s com avatares ligados: o **Kinect Sports** chega ao quadro 2912 sem travar e rastreia o jogador. Ele monta um manifesto próprio (o do perfil falha), registra 3 assets STRB com `SetCustomAsset`, pede `GetAssets` com a máscara 0x93F e segue sem avatar quando recebe a falha. O **Season Two** também roda (não chega a pedir assets). Com isso, `allow_avatar_initialization = true` passa a servir aos dois.

## Para implementar

- O mínimo que destrava os jogos: um **manifesto padrão** por perfil (avatarsyscore, 0x600003) e respostas coerentes do avatarcore, sobretudo `GetAssets` (0x81969848) e `LoadAnimation` (0x81968390), em vez de stubs que não preenchem nada.
- **Os dados existem:** o `AvatarAssetPack` que os jogos trazem é o pacote do sistema. O Xenia pode montá-lo como `\System??\AvatarAssetPack` (de um jogo, ou copiado uma vez para a pasta de dados) e ler o `AvatarAssetPack.toc`.
- Próximos passos da engenharia reversa: o resto do formato do `.toc` (os leitores 0x8197E238 e 0x8197D400 e os métodos do objeto 0x81B4B1FC), o carregamento em 0x81968D88/0x81969490, o gerador de avatar aleatório (método +0x34 do leitor), que mostra como montar um manifesto válido, e o avatarsyscore (0x81981740).

## AvatarEditor.xex no emulador (27/11)

O editor de avatar da atualização 17559 roda no Kixenia. Use
`--avatar_asset_package=<$SystemUpdate>/FFFE07DF00000002` e abra o
`AvatarEditor.xex`. Ele monta o avatar pelo `GetAssets` (6 componentes, os
formatos e as texturas do rosto) e mostra a tela do editor.

**O que ele desenha:**
- Shader de pixel das roupas e do corpo: `C45069093C5A1275`.
- Shader de pixel da cabeça: `FB79EB740C314B1F`.
- Fórmulas, deduzidas do microcódigo:
  - corpo e roupas: `cor = mistura(difusa, R·c210 + G·c211 + B·c212, máscara.a)`,
    depois a estampa por cima pelo alfa dela, vezes a oclusão do vértice;
  - rosto: seis camadas `mistura(anterior, R·cor + G + B·pele, a)`, na ordem
    base, `0xB`, boca, olho, barba e sobrancelha. As cores do manifesto estão
    em c215–c223, na ordem pele, cabelo, lábios, olhos, sobrancelhas, sombra,
    barba e as cores 7 e 8.
- Luz que ele passa:
  - ambiente c4 = 0,55;
  - c0/c1 = 0,4 de (0,5, 0,612, −0,612), com sombra (tf14/tf15);
  - c2/c3 = (0,2, 0,1, 0,05) de (0,342, 0, 0,94);
  - c100/c101 = (0,1, 0,1, 0,2) de (1, 0, 0);
  - borda c5 = (0,902, 0,737, 0,557), com expoente 1.
- Shader de vértice: os pesos ficam em +0x10 (8_8_8_8 normalizado) e os ossos
  em +0x14 (8_8_8_8 inteiro). As matrizes 3×4 de cada osso vêm de um buffer
  de vértices montado pelo editor (fetch 94, com 144 matrizes).
- O alvo de cor é 8_8_8_8 com MSAA 4×. A sombra é uma profundidade 24_8
  resolvida (tf15).

**Defeito (corrigido no commit seguinte a 995ddcf0e):** o avatar saía quase
branco, com manchas cor de pele em triângulos (rosto, mangas, barra da calça).

**Causa:** o `XamAvatarInitialize` do emulador retornava cedo para o título do
editor (0x584D07D1) sem guardar os parâmetros. O xam 17559 (0x816755E8) não
tem esse caso especial. O editor passa versão 4 e modo de coordenadas 0, e
sem isso o `GetAssets` montava o avatar com o z invertido.

**Efeito na tela:** com o z invertido, o descarte de faces traseiras tirava
as faces mais próximas da câmera. Sobrava a frente vista por dentro, e as
camadas internas ganhavam no teste de profundidade: o corpo sobre a camisa,
o interior da boca sobre o rosto. Com o brilho de borda no máximo nessas
faces, o avatar ficava branco.

**Como foi achado:**
- Desligar a sombra (b128) não mudava nada.
- Com as texturas pintadas de vermelho, o avatar ficava salmão: as texturas
  eram lidas e um termo claro se somava por cima.
- Sem o brilho de borda, aparecia o corpo por cima das roupas.
- O estado de profundidade chegava intacto (LEQUAL, escrita ligada).
- Uma rasterização na CPU com os buffers reais de cada desenho mostrava a
  camisa por cima do corpo, mas vista de costas.

**Correção:** o `XamAvatarInitialize` sempre guarda os parâmetros. O
`BuildHostAvatar` do painel monta no modo do host e restaura o anterior.

## Brindes com animação (28/11)

Dos 66 brindes nos pacotes `AvatarAwards` dos jogos da biblioteca, só dois trazem animação:
- **Pixar Adventurer**, do Kinect Rush;
- **Kinect Sports Champ Trophy**, do Kinect Sports Ultimate Collection.

Os outros são roupas e acessórios: blocos 8, 3, 7 e 4.

Os dois são **adereços animados**:
- o descritor tem categoria `0x1000` (o bit do corpo/adereço do `GetAssets`) e corpo 3 (os dois tipos);
- os blocos são 8, 3 (modelo do adereço), **5** (esqueleto do adereço), 7 e **1** (animação).

A animação mexe **no avatar inteiro** e no adereço junto: é a cena que o painel do console toca quando o avatar está com o item.

**Cabeçalho do bloco 1** (0x28 bytes, little-endian; são os campos que o `LoadAnimation` copia para +0x5964…):

| Campo | Rush | Trophy | Significado |
|---|---|---|---|
| +0x00 | 355 | 569 | quadros |
| +0x04 | 15,0 | 25,0 | quadros por segundo (≈ 23,7 s e 22,8 s) |
| +0x08 | 71 | 71 | ossos do avatar (o esqueleto padrão) |
| +0x0C | 9 | 1 | ossos do adereço (o bloco 5) |
| +0x10 | 3 | 3 | trilhas da terceira lista |
| +0x14 | 5 | 5 | pares da quarta lista |
| +0x18, +0x20, +0x1C | | | fim das listas A, B e C nos dados |
| +0x24 | | | tamanho dos dados |

**Os dados:**

- Lista A tem 71 trilhas para o avatar. A lista B traz os ossos do adereço. A lista C tem 3 trilhas de 2 quantizações; o mais provável é que sejam as do rosto, mas isso não foi conferido.
- Cada lista começa com um cabeçalho: 0xF6E bytes nas listas A e B, 0x76 na C. Nele vêm as quantizações de cada trilha: posição, rotação e escala, cada uma com escala, origem e 3 larguras de 6 bits.
- Depois do cabeçalho vêm os **quadros-chave densos**: um por quadro, com todos os campos de largura diferente de zero. Os bits são lidos em little-endian, como no `BitReader`.
- Conferido pelo tamanho: 355 × 1 877 bits fecha exatamente com a lista A do Rush, e o mesmo vale para as listas B e C.

**A ordem dentro de cada quadro:**
- os ossos vão de 0 a 70; a trilha k do arquivo é o osso 70 − k, a mesma inversão que o xam faz ao copiar;
- dentro do osso, posição, rotação e escala, e em cada uma x, y, z.

Essa ordem deixa as curvas suaves: o salto médio entre quadros é 0,026 da faixa, contra cerca de 0,33 nas outras ordens.

**Os valores:**
- valor = origem + n × escala × passo da rede hexagonal, com os mesmos deslocamentos de linha e camada ímpar dos vértices;
- a rotação é um vetor de meio-ângulo, convertido como no `RotationVectorToQuaternion`;
- a escala fica em 1.

**Conferido no Rush:**
- no primeiro quadro, os ombros (20 e 22) têm ±0,6 em z, cerca de 1,2 rad, o que baixa os braços da pose em T;
- os dedos (51–70) dobram em z;
- os cotovelos (25 e 28) dobram em y;
- os ossos 31/34 giram só em x (torção do antebraço);
- a raiz (0) é a única com posição.

**O adereço:**
- **Esqueleto (bloco 5):** um cabeçalho de 0x1C bytes (tamanhos e contagens), depois um fluxo de esqueleto igual ao padrão (`ReadSkeletonStream`). O troféu tem 1 osso; a bola da Pixar tem 9.
- **Posição:** não fica preso a um osso do avatar. A raiz anda no espaço do modelo, como a raiz do avatar.
- **Chaves:** seguem a regra do avatar.
  - Posição: deslocamento somado ao repouso local.
  - Rotação: aplicada depois da rotação de repouso local, porque os ossos 5–8 da bola têm rotação de repouso e chave zero.

**No painel (28/11):**
- **Montagem:** `BuildHostAvatar` monta também o componente 0x1000 quando o manifesto o tem. Faz isso só no host, pela flag `host_build_props`; para os jogos, o `GetAssets` continua pulando o adereço.
- **Leitura:** lê o bloco 5 e decodifica o bloco 1 com `DecodeHostAnimation`.
- **Desenho:** `console_avatar_wx` toca a animação em laço, interpolando entre quadros (nlerp), e prende as malhas do adereço ao esqueleto dele. Com animação, a pose inventada e o aceno ficam de fora.
- **Enquadramento:** amostra 24 quadros, para o adereço erguido caber.

**Conferido em imagens:**
- **Champ Trophy:** o avatar ergue o troféu e o segura pelas alças com as duas mãos.
- **Pixar Adventurer:** o avatar brinca com a bola da Pixar e a chuta.

**Falta:**
- o conteúdo da lista C (3 trilhas de 2 quantizações: x/z e uma rotação em y, talvez a câmera) e dos pares;
- começar a animação do quadro 0 quando o brinde é apontado (hoje entra no meio, pelo relógio do painel);
- o avatar se desloca pelo movimento da raiz e pode sair das bordas do quadro.

As 60 animações do pacote do sistema usam o mesmo bloco 1 e devem seguir o mesmo formato, o que daria ao painel a animação de espera de verdade.
