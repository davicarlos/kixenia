# Como o xam resolve um asset de avatar pelo ID (xam 17559)

Engenharia reversa em `xam_17559.exe` (Ghidra, base 0x815F0000). Muitos destes
endereços não têm função criada: foram lidos por bytes. Marcado **provado** só o
que os bytes mostram; o resto é **inferência** ou **não provado**.

## Provado

- **O nibble do ID.** `0x81981BE0` lê `id[6] & 0xF` (`lbz r11,6(r4)`; `rlwinm
  r11,r11,0,28,31`). Só o valor **2** é distinguido ali: com nibble 2 e XUID nulo
  (`*(u64*)r5 == 0`) devolve `0x80004005`. Os demais valores seguem o mesmo
  caminho, sem exigir XUID.
- **Nome do arquivo de um asset.** `0x81981988` monta `"%s:\%016I64X%016I64X"`
  (formato em `0x81634B88`) com `id[0..7]` e `id[8..15]` como u64 big-endian, e
  confere que é um **arquivo** (atributo diferente de -1 e sem o bit 0x10). Falha:
  `0x80070002`.
- **Enumeração do mount.** `0x81981AB0` lista `"%s:\*"` e converte o nome em ID
  com `0x81980180` (32 dígitos hex).
- **Cache por perfil.** Os assets baixados ficam num mount chamado
  `ProfileAssetCache%pLatest` (string em `0x81634BA8`, montado em `0x819817E8`),
  um arquivo `%016I64X%016I64X` por asset. Se o arquivo não está no cache, o xam o
  copia do pacote instalado (`0x819821A8`, depois `0x816E2210`) e, em falha,
  remove a cópia parcial.
- **Pacote instalado.** `0x819821A8` (também a mensagem `0x600022` do despachante
  `0x81981560`) monta o `XCONTENT_DATA` com `0x816756D0`: `content_type = 0x9000`
  em +4, `file_name` em +0x108 com `"%016I64X%016I64X"` (formato em `0x815F32AC`),
  `xuid = 0` em +0x138 e `title_id` em +0x140, igual aos bytes 0xC..0xF do ID
  (big-endian). Percorre 4 dispositivos (lista em `0x81B4B2B0`) e filtra por tipo
  de dispositivo (`0x816EF3C8`, byte em +0xFD).
- **Enumeração de conteúdo 0x9000.** `0x819803C0` chama, em `0x8198050C`,
  `0x816EEDB8(0, 0, 0x9000, 0, ...)`, que cria o enumerador por `0x816F0F78`.
- **Handler de GetAssets.** O thunk `0x81674AD8` manda a mensagem `0x600006` ao
  app `0xF2`; o despachante `0x81981560` não a trata, e o handler está em outro
  método do vtable `0x81634590` (candidatos `0x8197C840`, `0x81980548`,
  `0x819807C8`, `0x81980AE0`).

## Do lado do Xenia

- `XContentType::kAvatarItem = 0x9000` (`src/xenia/xbox.h`).
- `ContentManager::ResolvePackageRoot` monta `root/<xuid>/<title_id>/00009000/
  <nome>`; `ListContent`, `ContentExists` e `OpenContent` servem para localizar o
  pacote. O `ResolvePackagePath` zera o xuid só para conteúdo de marketplace, e
  não para 0x9000. O Xenia não aplica o filtro de tipo de dispositivo do xam.
- `FindAsset` (`xam_avatar_assets.cc`) só resolve nibble 0 (pack stock) e 0xF
  (memória do título). Qualquer outro devolve `nullopt`, o que o xam também faz
  quando o asset não existe: nenhum boneco incompleto é montado.

## Não provado

1. Qual função do xam decide os nibbles 0 e 0xF.
2. Se o pacote 0x9000 é STFS, e o que `0x816E2210` e o mount do objeto
   `0x81A81114` fazem com ele.
3. **Onde está o STRB dentro do arquivo do asset** (direto, ou com cabeçalho).
4. Se o nibble 2 é mesmo conteúdo de marketplace.
5. A ordem de tentativa entre o cache `ProfileAssetCache` e o pacote instalado.

## Por que não foi implementado

Não há nenhum item de avatar instalado no disco (procurados `00009000`,
`AvatarAssets` e `ProfileAssetCache*`), e sem um pacote real não dá para validar
o item 3. Implementar a abertura de conteúdo 0x9000 agora seria chute sobre chute.
Para retomar: obter ou criar um pacote 0x9000 de teste (um avatar item de
marketplace), decodificar `0x816E2210` e o mount, e só então ligar o `FindAsset`
a `ContentExists`/`OpenContent` com `title_id = id[0xC..0xF]`, `xuid = 0` e
`file_name = %016X%016X`.

## Achado: itens de avatar reais para testar (Gunstringer)

Os jogos trazem itens de avatar de prêmio. No The Gunstringer (título
`0x4D5309DF`), a pasta do jogo tem dois conjuntos do mesmo conteúdo:

- `avataritem1m/2m/2f/3m/3f.bin`: cada um é um **STRB cru**, que começa no byte 0
  (`STRB`, versão 1, GUID `59BDE08B-4909-4EE4-B991-ADA87B7C0B6B`). Lidos de ponta
  a ponta com `kinect-sdk-re/avatar/strb.py`: blocos 8 (descritor), 3 (modelo), 7
  (paleta) e, em quatro deles, 4 (forma).
- `AvatarAwards`: pacote STFS (`PIRS`, content type `0x2`) com 5 arquivos `.acp`
  nomeados como GUID: `00000030-0002-c142-cf8c-edd94d5309df.acp` e outros. O
  sufixo `4d5309df` é o title ID e o início é a máscara da parte (`0x30`, `0x40`,
  `0xa88`) e o índice.

Cada `.acp` **é, por sua vez, um pacote STFS** (`PIRS`) de **content type
`0x9000`** (avatar item), `title_id = 0x4D5309DF`, com um único arquivo
`asset_V2.bin`. Esse arquivo é o STRB **direto, sem cabeçalho extra** (começa em
`0xD000` do `.acp`, o primeiro byte do arquivo). Os tamanhos batem com os
`avataritem*.bin`: 59776 = 2f, 65248 = 2m, 18752 = 1m, 77072 = 3m, 84860 = 3f.

Isso responde duas das lacunas acima: o pacote 0x9000 é STFS, e o STRB do asset é
o arquivo `asset_V2.bin` dentro dele, sem cabeçalho. Ainda não provado: como o
nome `%016X%016X` do arquivo do cache do xam se relaciona ao nome em GUID dos
`.acp` do jogo (o jogo instala o prêmio no armazenamento de conteúdo, e esse
passo não foi lido).

Os 5 `.acp` extraídos (leitor STFS mínimo, só leitura) estão em
`~/Documentos/Projeto/ab-teste/avatar-itens/`, fora do repositório.

## Como achar um STRB em um arquivo qualquer

Bytes `53 54 52 42 01` (`STRB` + versão 1) e, 1 byte de flag depois, o GUID de 16
bytes acima. Em um pacote STFS, extraia primeiro o arquivo (o STRB começa no byte 0
dele). O conteúdo dos blocos de modelo (3) e de textura (2) é LZX, em quadros com
cabeçalho de 12 bytes; o STRB em si não é comprimido.

## Teste de ponta a ponta (21/11)

Com os 5 `.acp` instalados num diretório de conteúdo temporário
(`<root>/0000000000000000/4D5309DF/00009000/`) e a opção de desenvolvedor
`--avatar_debug_wear_item=000000300002c142cf8cedd94d5309df` (que acrescenta o
item ao manifesto que o `GetAssets` recebe), o Kinect Sports Ultimate Collection
(`--content_root=<root>`) pediu o asset e o log mostrou:

    Avatar: installed asset found for title 4D5309DF (59776 bytes)

59776 bytes é o `avataritem2f`. O item também chegou ao tratamento de formas
(`shape from 000000300002C142 not applied`: a forma do bloco 4 foi lida mas não
aplicada neste teste). Não foi conferido na tela se o boneco ganha o item; só que
a busca, a leitura do pacote 0x9000 e a validação do STRB funcionam dentro do
jogo. Sem a opção (padrão vazio), nada muda.

### Por que a forma do item 2f "não foi aplicada"

Não é defeito. O bloco 4 (forma) de um item mira um componente **já construído**
pelo ID (`ApplyShape` compara o alvo com os registros construídos e confere os
tamanhos de índice e de vértice). Alvo lido dos blocos 4 dos itens do Gunstringer
(bytes 8..24, nos três campos little-endian e 8 bytes crus):

| item | alvo | corpo stock |
|---|---|---|
| `avataritem2f`, `3f` | `00000002 0001 0002 C1C8F109A19CB2E0` | feminino |
| `avataritem2m`, `3m` | `00000002 0000 0001 C1C8F109A19CB2E0` | masculino |

O manifesto do teste (Kinect Sports, avatar aleatório) tinha o corpo masculino
(`00000002 0000 0001`), então a forma do 2f não tinha onde aplicar. Com o item
**2m** (`000000300002f151c7cb36ee4d5309df`, 65248 bytes) o log mostrou
`installed asset found ... (65248 bytes)` e `shape from 000000300002F151 applied`.
Isso confirma o caminho completo no jogo: busca no conteúdo 0x9000, leitura do
pacote, STRB válido e forma aplicada ao corpo certo. A imagem na tela não foi
conferida.

## Prêmios de avatar: do jogo ao perfil (27/11)

Lido no xam 17559 e conferido nos SPAs do Kinect Adventures (4D5308ED), Kinect
Rush e Sonic Generations.

- **O pedido:** `XUserAwardAvatarAssets` é código do título. Ele manda ao app
  0xFB a mensagem `0xB0071` com `{contagem, ptr}` de pares
  `{índice do usuário, id do prêmio}`. O tratador é 0x8190A3E8: confere os
  índices (< 4, senão 0x80070490), grava cada perfil (0x819121D0) e instala os
  itens uma vez (0x81909D30).
- **A definição** vem da seção **XGAA** do SPA (versão 1), com entradas de
  0x24 bytes:
  - o ID do asset (16 bytes);
  - os ids de texto do nome, da descrição de ganho e da de não ganho;
  - 2 bytes reservados;
  - o id do prêmio (u32);
  - flags (0x8 = visível antes de ganhar);
  - o id da imagem.

  O tipo de corpo é o nibble baixo do byte 7 do ID: 1 masculino, 2 feminino,
  3 os dois. O Sonic define o mesmo id duas vezes, uma por corpo.
- **O perfil:**
  - O prêmio fica na **seção 6 do GPD do título** (o `AvatarAssetTracker` do
    xam, método 23), com a chave no id do prêmio.
  - O registro de título do GPD do dashboard soma 1 nos ganhos de todos (+0x16)
    e, conforme o corpo, nos masculinos (+0x18) ou femininos (+0x1A). Também
    liga o bit 0x10 das flags.
- **O item:** o pacote `AvatarAwards` do jogo (STFS) tem um `<GUID>.acp` por
  prêmio, com o nome formado pelo próprio ID. O `.acp` já é o pacote 0x9000 e é
  copiado inteiro para `content/0000000000000000/<título>/00009000/<ID em 32
  hex>`, que é onde o `FindInstalledAsset` procura.

**No Kixenia:**
- `SpaInfo` lê a XGAA, e o `UserTracker::AwardAvatarAsset` grava o prêmio e os
  contadores.
- `apps::AwardAvatarAssets` instala o item.
- Os prêmios "possíveis" (todos, masculinos e femininos, contados por id) são
  preenchidos a partir da XGAA.
- O painel mostra "ganhos / possíveis" e os nomes dos prêmios ganhos no verso
  da capa.

**Testes:**
- Foi testado no Kinect Adventures, com um perfil de teste fora do perfil do
  usuário e o prêmio 2 dado à força:
  - o GPD ficou com o prêmio ganho e os outros 9 por ganhar;
  - os contadores ficaram em 1/10, masculino 1/5 e feminino 0/5;
  - o `.acp` de 81920 bytes foi instalado.
- Não foi testado um jogo concedendo o prêmio por conta própria.

**Ainda não lido:**
- o layout da entrada da seção 6 escrita pelo xam (0x8192A338); o Kixenia usa o
  layout que as ferramentas de perfil leem;
- de onde o xam tira os "possíveis";
- os itens de 52 bytes da enumeração `0xB0070`
  (`XamUserCreateAvatarAssetEnumerator` continua ausente).
