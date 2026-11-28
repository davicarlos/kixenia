# Brindes de avatar (Avatar Awards) no 17559 e na dashboard do Kixenia

Fontes: xam.xex 17559 (base 0x815F0000), dash.xex 17559 (base 0x92000000), AvatarEditor.xex 17559
(base 0x92000000, só compactado), pacotes `AvatarAwards`/`AvatarAssetPack` em `/mnt/hd8tb/Xbox 360/<jogo>/`
e o código do Kixenia (branch `fix/logs-e-erros-alta-gravidade`).

Marcas: **[PROVADO]** = endereço ou trecho conferido na verificação; **[DEDUÇÃO]** = inferência com base no
que foi lido. Só entram achados com uma dessas duas marcas. **3 achados REFUTADOS foram descartados**
(ver a seção 8, item "Descartados").

---

## 1. Resumo

- O xam só tem **uma** exportação para *listar* brindes: `XamUserCreateAvatarAssetEnumerator` (0x802,
  0x81670040). Ela lê a **seção 6 do GPD do título** e devolve registros de 52 bytes (ou 516 com
  strings). O Kixenia **não** implementa essa exportação. [PROVADO]
- A *concessão* não é exportação do xam: `XUserAwardAvatarAssets` é código da biblioteca do título e
  manda a mensagem **0xB0071** ao app 0xFB (XgiApp). O Kixenia já trata essa mensagem, mas com chave,
  campos e contagem diferentes dos do xam. [PROVADO]
- O **dash.xex não lista brindes**: não importa 0x802, 0x3C6, 0x3C7 nem 0x5F6. A entrada que
  `dash_tools imports` mostra em 0x93019650 é falso positivo. A tela de brindes do console é do
  xam/gamerprofile.xex (modo 7 do pacote de 544 bytes) e do AvatarEditor.xex (tela 16, comando
  `award`). [PROVADO / DEDUÇÃO]
- Os brindes de cada jogo ficam no arquivo **`AvatarAwards`** (PIRS, content type 0x2) na raiz do jogo.
  A pasta **`AvatarAssetPack` não tem brindes**: é o mesmo pacote de assets do sistema
  (title id 0xFFFE07DF) em todos os jogos. [PROVADO]
- A dashboard wx já mostra "ganhos / possíveis" e os nomes dos ganhos no verso da capa. O plano (seção
  7) é: corrigir o modelo de dados (XGAA/GPD), expor uma lista completa por título no `UserProfile`,
  ler ícones do `AvatarAwards`, desenhar uma faixa de ícones e, depois, a prévia "vestir" no avatar 3D.

---

## 2. API do xam

### 2.1 Ordinais e endereços [PROVADO]

| Ordinal | Nome | Endereço |
|---|---|---|
| 0x802 | XamUserCreateAvatarAssetEnumerator | 0x81670040 |
| 0x3C6 | XamShowAvatarAwardsUI | 0x816C4A98 |
| 0x3C7 | XamShowAvatarAwardGamesUI | 0x816C49F0 |
| 0x5E1 | XamAvatarGetAssets | 0x81674AD8 |
| 0x5E3 | XamAvatarSetCustomAsset | 0x81675038 |
| 0x5F3 | XamAvatarGetAssetIcon | 0x81674C18 |
| 0x5F4 | XamAvatarWearNow | 0x81674E60 |
| 0x5F6 | XamAvatarReinstallAwardedAsset | 0x8169D2F0 |
| 0x5F7 | XamAvatarGetInstalledAssetPackageDescription | 0x816756D0 |
| 0x7DB | XamLaunchAvatarEditor | 0x816E2ED0 |
| 0x6A4 | XamShowAvatarMiniCreatorUI | 0x816C45F8 |

Prova: `xam_table.inc:762-763, 1211-1234, 1360` cruzado com `xam_17559_exports.json`. Um grep de "award"
em `xam_table.inc` só acha 0x3C6, 0x3C7 e 0x5F6. Não existe `XamUserAwardAvatarAssets` no xam: o
despachante do app 0xFB, 0x8190AAC0, leva 0xB0071 (tabela de bytes em 0x8162F1C0, base 0x8190B194,
índice 0x11 = 0) a 0x8190B194, que chama 0x8190A3E8 em 0x8190B1BC. [PROVADO]

### 2.2 XamUserCreateAvatarAssetEnumerator (0x802)

**Assinatura** [PROVADO]: `(dwUserIndex r3, dwTitleId r4, qwXuid r5, dwDetailFlags r6, dwStartingIndex r7,
cItem r8, pcbBuffer r9, phEnum r10)`. A ordem de user/title é **inversa** à de
`XamUserCreateAchievementEnumerator` (title r3, user r4). Prova: 0x8167004C-0x81670080 (`mr 31,3 / 27,4 /
26,5 / 29,6 / 25,7 / 24,8 / 23,9 / 30,10`), 0x81670088 `cmplwi r31,4`; o enumerador de conquistas faz
`mr 27,3 / mr 31,4` em 0x816701A0/A4.

**Validação e handle** [PROVADO]:
- user >= 4, ou cItem, pcbBuffer ou phEnum iguais a 0 → 87 (0x81670088-0x816700A4, `li 28,87` em
  0x8167016C).
- `XamCreateEnumeratorHandle(user, 0xFB, 0xB0070 (enumerar), 0xB000B (fechar), 40 bytes de privado,
  cItem, 0, phEnum)` em 0x816700A8-0x816700D0. Se ele falha, o código dele volta direto (`mr. 28,3` em
  0x816700D4).
- `XMsgInProcessCall(0xFB, 0xB0009, bloco)` síncrono (0x81670120-0x81670134). Bloco: +0 title, +4 user,
  +8 xuid u64 (`std`), +16 flags, +20 start, +24 ponteiro priv+24. Se a mensagem falha: `NtClose`,
  `*phEnum = -1`, retorno 1627 (0x81670140-0x8167015C).

**Tamanho do buffer** [PROVADO]: `*pcbBuffer = cItem * ((flags & 7) ? 516 : 52)`. Prova: 0x816700E8
`clrlwi. 10,29,29`, `li 11,52` / `li 11,516`, `mullw 11,11,24` (r24 = cItem, de `mr 24,8` em
0x81670078). A vtable do rastreador 0x8162F590 confirma: entrada 21 = 0x8190F130 `li 3,516`, entrada 22 =
0x8190F138 `li 3,52`. O serializador exige 464 bytes livres de strings quando `flags & 7`
(0x8192D720-0x8192D72C). A nota do vault que diz "24 * ..." está errada: o r24 é cItem.

**Estado privado (tratador 0xB0009 = 0x81908FF8)** [PROVADO]: em priv+24: +0 title id resolvido, +8 xuid,
+16 user, +20 flags, +24 índice inicial (avança a cada XamEnumerate), +28 = 1 se foi dado xuid.
Resolução do title (0x81907D00): 0 → título atual (`lwz 4,216(3)`); 0xFFFE07D2 → `0x8169CE98(0,0)`.
Sem xuid, o usuário precisa existir (0x8190E310), senão 0x80070490.

**XamEnumerate (0xB0070 → 0x819082C8)** [PROVADO]:
- Registros no início do buffer; a área de strings vai de `buf + cItem*52` até o fim (0x81908328-0x81908350:
  `mulli 10,11,52`, `add 29,30,10`, `sub 28,9,10`).
- Buffer menor que `cItem*52` → 0x8007007A. Zero itens → 0x80070012 (ERROR_NO_MORE_FILES).
- Depois de cada leitura: `start += devolvidos + falhados` (0x819083DC-0x81908404). "Falhados" são
  entradas cuja serialização falhou (r19 em 0x81929FF8).
- Sem xuid: caminho local 0x8190F3A8. Com xuid: 0x8190EC20 (não lido; também exige o usuário).

**Fonte dos dados** [PROVADO]: 0x8190F3A8 abre o GPD do título (`0x81911D48(user, title, &obj, 1)`,
0x8190F404-0x8190F410) e chama 0x81929FF8 sobre o rastreador em `user+0x14CC` (0x8190F478
`addi 3,30,5324`). A vtable 0x8162F590 (gravada em 0x819111B0) tem na entrada 23 0x8192C8D0 `li 3,6`:
**seção 6**. A lista é percorrida **do último para o primeiro** (índice `n-1-i`, 0x8192A0F8-0x8192A108),
pulando os `dwStartingIndex` primeiros (0x8192A0DC-0x8192A0E8). 0x8007007A interrompe; outras falhas
contam em r19.

### 2.3 Registro de 52 bytes (XUSER_AVATARASSET) [PROVADO]

Montado por 0x8192D3B0 a partir da entrada E da seção 6 (0x8192D3D0 zera 52 bytes; 0x8192D404-0x8192D450):

| Off | Tipo | Conteúdo | Origem |
|---|---|---|---|
| +0 | u32 | id do prêmio = u16 dos bytes 4..5 do asset id | `lhz` E+8 |
| +4 | u8[16] | asset id | E+4..E+19 |
| +20 | ptr | nome UTF-16 (só com flag 0x1) | 0x819295F0 |
| +24 | ptr | 2ª string (flag 0x2) | 0x819295F0 |
| +28 | ptr | 3ª string (flag 0x4) | 0x819295F0 |
| +32 | u32 | id da imagem | E+20 |
| +36 | u64 | FILETIME | E+28 |
| +44 | u32 | flags | E+24 |
| +48 | u32 | desconhecido | E+36 |

Se o bit 0x10000 das flags estiver apagado, o FILETIME sai zerado (0x8192D774-0x8192D788). As strings são
UTF-16 com terminador, uma atrás da outra na área de strings (0x819295F0, wcslen+1). Os ponteiros
apontam para dentro do mesmo buffer do convidado.

Sugestão para o Kixenia:

```cpp
struct X_USER_AVATAR_ASSET {
  xe::be<uint32_t> award_id;      // +0
  uint8_t asset_id[16];           // +4
  xe::be<uint32_t> name_ptr;      // +20
  xe::be<uint32_t> desc_ptr;      // +24
  xe::be<uint32_t> unach_ptr;     // +28
  xe::be<uint32_t> image_id;      // +32
  X_FILETIME time;                // +36
  xe::be<uint32_t> flags;         // +44
  xe::be<uint32_t> unk48;         // +48
};
static_assert_size(X_USER_AVATAR_ASSET, 0x34);
```

### 2.4 Entrada da seção 6 do GPD do título [PROVADO]

Escrita por 0x8192D558 (a partir da XGAA) e 0x8192D4B8 (a partir do registro):

| Off | Conteúdo |
|---|---|
| +0 | u32 struct_size = 0x2C (`li 10,44; stw 10,4(3)` em 0x8192D4CC) |
| +4..+19 | asset id |
| +20 | u32 id da imagem (XGAA raw+24, vfunc+28) |
| +24 | u32 flags = flags da XGAA (raw+28) OR flags de ganho |
| +28 | u64 FILETIME |
| +36 | u32 = XGAA raw+32 (semântica desconhecida) |
| depois | 3 strings UTF-16: nome, descrição de ganho, descrição de não ganho (via 0x81929760) |

O `X_XDBF_GPD_AVATAR_AWARD` do Kixenia (`src/xenia/kernel/xam/xdbf/gpd_info.h:86-103`) bate nos offsets,
mas o significado de +20 e +36 está trocado em relação ao xam (o `AddAvatarAward` grava `award->image_id`,
que é raw+32, em +20).

**Chave XDBF** de cada prêmio na seção 6 [PROVADO]:
`(title_id << 32) | (u16 id[4..5] << 16) | ((id[7] & 0xF) << 8)`. Fonte: vfunc+8 da vtable da XGAA
0x816302EC = 0x81927A80; usada em 0x8192A3D8-0x8192A3F4. **Cada corpo é uma entrada separada.** O
Kixenia usa `award->id` (raw+24) como chave (`gpd_info_title.cc:145, 161`).

### 2.5 Entrada XGAA do SPA (36 bytes) [PROVADO]

Getters da vtable 0x816302EC (gravada em 0x81927D38; objeto = vtable + 36 bytes crus):

| Off | Tipo | Conteúdo | Getter |
|---|---|---|---|
| raw+0..15 | u8[16] | asset id | ld 4/12 |
| raw+4..5 | u16 | **id do prêmio** (o que o jogo manda) | +12 0x81927BB0 `lhz 3,8(3)` |
| raw+16 | u16 | string do nome | +16 0x81928190 `lhz 20` |
| raw+18 | u16 | string 2 | +20 0x81927BB8 `lhz 22` |
| raw+20 | u16 | string 3 | +24 0x81927BC0 `lhz 24` |
| raw+24 | u32 | **id da imagem** (chave na seção 2) | +28 0x816DFA08 `lwz 28` |
| raw+28 | u32 | flags | +32 0x81927BC8 `lwz 32` |
| raw+32 | u32 | desconhecido (vai para E+36) | `lwz 36(def)` |

Provas do significado: 0x8192B430 compara o id pedido (`lwz 9,4(11)` em 0x819122E4) com vfunc+12; a
imagem copiada para o GPD usa a seção 2 com chave vfunc+28 (0x8192A64C-0x8192A6AC, `bl 0x8190D838`).
O `spa_info.h:250-266` do Kixenia chama raw+24 de `id` e raw+32 de `image_id`, e `spa_info.cc:136-145`
compara `award->id`: **diverge do xam**.

Indício externo [DEDUÇÃO]: no Kinect Adventures os .acp só têm os índices 0002..0006 em id[4..5], dois
corpos cada (10 entradas, 5 prêmios). O teste do repositório deu "1/10, masculino 1/5"
(`docs/kixenia/avatares/resolucao-de-assets.md:184`) agrupando por raw+24, o que só acontece se raw+24
for distinto por entrada, como um id de imagem. Os valores crus de raw+24 não foram lidos.

### 2.6 Concessão (0xB0071) [PROVADO]

Cadeia: `0x8190B194 → 0x8190A3E8 → 0x819121D0 (por usuário) → 0x8192B398 → 0x8192A338 (por definição)`.

- índice de usuário >= 4 → 0x80070490 (0x8190A430 → 0x8190A508).
- Para cada par `{user_index, award_id}`, percorre todas as XGAA com `id[4..5] == award_id` e chama
  0x8192A338 em cada uma, ou seja, **uma vez por corpo** (0x8192B3D4-0x8192B45C).
- 0x8192A338 lê a entrada pela chave. Com 0x20000 (ganho) ou 0x40000 já acesos, sai sem gravar
  (0x8192A454-0x8192A490).
- Senão: FILETIME = GetSystemTime; flags |= **0x20000 | 0x100000**, e mais 0x10000 se o xuid é online
  (0x81907728; 0x8192A494-0x8192A4BC). Grava, chama o método 13 (contadores, vfunc+52 em 0x8192A630) e
  copia a imagem (seção 2, chave raw+24) do SPA para o GPD do título (0x8190D838).
- Depois, instalação do item: `0x8190A4D4 bl 0x81909D30`.
- Se houve prêmio novo: `XNotifyQueueUI(0x3C, user, 2, 0x815F4A30, title_id)` (0x81912360-0x81912398).

**Contadores** [PROVADO]: método 13 = 0x8192D9C0 → 0x81921130. Para cada definição gravada soma 1 em
registro de título +0x16 (todos); se `id[7] & 0xF` tem o bit 1, soma em +0x18 (masculino); se tem o bit 2,
em +0x1A (feminino) (0x81921164-0x819211D0). Depois liga a flag 0x10 do título
(`0x81920360(r28, title, 16, 0, -1)` em 0x8192120C). Um prêmio de dois corpos soma 2 em "todos". Que
r28 seja o GPD do dashboard é [DEDUÇÃO] coerente com a seção 4 / chave de título.

**Entradas não ganhas** [DEDUÇÃO]: o método 7 do rastreador (0x8192D670) cria a entrada a partir da XGAA
(wrapper vtable 0x8162F6A4, `bl 0x8192D558` com r6=0) e grava (0x8192D684-0x8192D6BC, `bl 0x81925248`). As
flags ficam iguais às da XGAA. O chamador não foi lido.

### 2.7 Instalação do item ganho [DEDUÇÃO]

0x81909D30 monta o pacote do jogo com `'%s\AvatarAwards'` (0x8162F380, `_snprintf` em 0x81909DBC) e
`'\System??\AvatarAwards%p'` (0x8162F364, 0x81909DCC), abrindo com XamContentOpenFile (0x81909E00). Primeiro
tenta `\??\GAME:` (0x815F57F4); com sucesso ou erro 2 segue para uma segunda tentativa em `\??\UPDATE:`
(0x815FA940, 0x81909E28-0x81909E40). O item fica no conteúdo 0x9000, localizável por
`XamAvatarGetInstalledAssetPackageDescription` (0x816756D0: tipo 0x9000, xuid 0, title = id[12..15], nome
`'%016I64X%016I64X'` em 0x815F32AC) [PROVADO para 0x816756D0]. Que o .acp seja copiado para o 0x9000 vem
da documentação e do código do Kixenia, não foi mostrado no binário.

### 2.8 UIs do xam [PROVADO]

`XamShowAchievementsUI` (0x816C4710 → Ex 0x816C4678), `XamShowAvatarAwardGamesUI` e `XamShowAvatarAwardsUI`
montam o mesmo pacote de 544 bytes e chamam `XamAppRequestLoadEx(2)` e
`XMsgSystemProcessCall(254, 0x21008, buf, 544)`. Só o modo em +100 muda:

| Função | +100 | +104 | +112 |
|---|---|---|---|
| ShowAchievementsUI | 2 | xuid | title |
| ShowAvatarAwardGamesUI (user, qwXuid) | 6 | xuid (r4, 64 bits) | 0 |
| ShowAvatarAwardsUI (user, titleId) | 7 | 0 | title (r4) |

O app de destino é o **gamerprofile.xex** [DEDUÇÃO forte]: o despachante em 0x816C77D4 calcula
`r3-0x21001`, lê a tabela de bytes 0x815F9B68 e, para 0x21008, cai em 0x816C78C4 (`li 6,544`,
`r3 = 0x815F9CDC 'gamerprofile.xex'`, XamAppLoad). O pacote de idioma `L.GamerProfile.xex.gp.xzp` tem as
cenas `837_AvatarAwards.xus`, `837_AvatarAwardGamesMe.xus` e `837_LoadAvatarAwards.xus`. Falta provar que
0x816C77C8 é o tratador do app 254.

Rotina do xam que enumera títulos e brindes [DEDUÇÃO]: 0x81980B7C-0x81980BA0 chama 0x802 com
`(user, 0, 0, -1, 0, n, ...)`; depois enumera títulos com `XamUserCreateTitlesPlayedEnumerator`
(0x81980D1C, registros de 168 bytes, XamEnumerate em 0x81980D40) e, para cada título, 0x802 com
`(user, title, 0, -1, start, n)` (0x81980D8C-0x81980DAC). Copia para itens de 708 bytes
(`mulli 11,11,708` em 0x81980E20). Não está provado que é a lista da UI.

Recursos de UI do xam [PROVADO nas strings]: `'%u of %u unlocked'` (0x81BB7A50), `'This is a secret
award. Unlock it to find out more about it.'` (0x81BB7A62), `'Secret'`, `'%u of %u awarded'`
(0x81BB7AA6), `'unearnedAvatarAward.png'` (0x81BAE5C7), `'AvatarAward.png'` (0x81BE4781), UTF-16
`'xam://AvatarAward.png'` (~0x815F7EFA), `'awardavatarasset'` (~0x815F7EE6), e
`'Invalid image id: 0x%08X for avatar award id: 0x%08X in title id: 0x%08X'` (0x816309D0). Quem formata
`%u of %u awarded` não foi visto [DEDUÇÃO].

---

## 3. Como o dash usa

- **Não importa 0x802** [PROVADO]: todo thunk real é `0x01LLOOOO` seguido de `0x02LLOOOO` e
  `mtctr/bctr` (ex.: 0x9293BA0C para 0x5E1). Em 0x93019650 a palavra seguinte é 0x4504D202. A palavra
  0x01000802 aparece só em 0x9293A5BD, 0x92FA2845 e 0x93019650 (desalinhados/dados), 0x02000802 não
  existe, `xref 0x93019650` é vazio. Dos 825 pares de thunk, nenhum tem 0x802.
- **Não importa 0x3C6, 0x3C7 nem 0x5F6** [PROVADO]: zero ocorrências de 0x010003C6, 0x010003C7,
  0x010005F6 e 0x020005F6; os acertos soltos de 0x020003C6/7 estão desalinhados.
- **Porta para conquistas: Lua `ShowAchievementsUI`** [DEDUÇÃO]: registros em 0x9295C364
  (→ 0x927DCDE8) e 0x92964F5C (→ 0x928C14C0). Lê `(userIndex, titleId[, nui])` e chama
  `XamShowNuiAchievementsUI` (0x927DCE4C) ou `XamShowAchievementsUI` (0x927DCE5C). Não é a única porta:
  o dash também chama o editor (seção 4).
- **Strings** [DEDUÇÃO]: "award" só aparece em 0x92F1F62B (Microsoft Points); "prize", "closet" e
  "avatarawards" não aparecem. `AvatarAsset` existe como tipo de conteúdo 0x9000 (0x92138CE8, função
  0x92311284 `cmplwi 36864`) e como tipo de notificação **0x3C** (0x92967698, ao lado de GamerPic 0x3B e
  Achievement 0x1B). Também aparece em URLs xstats e em `ico_64x_AvatarAssets.png`.
- **"Avatar Items" no armazenamento** [DEDUÇÃO]: `ico_64x_AvatarAssets.png` (0x92CE40EE) na cena
  CategoriesScene/listCategories e a string "Avatar Items" (0x92CE9AD8).
- **Registro de título no Lua** [DEDUÇÃO]: `Xbox.ProfileImpl` (enumerador em 0x928FB184, parser em
  0x928FAAE0, stride 168 em 0x928FAD00) só expõe TitleId, AchievementsPossible/Earned, CredPossible/Earned,
  LastLoaded e TitleName. Outros dois chamadores de TitlesPlayed (0x9225B20C, 0x9274CC0C) não foram
  examinados, então "o dash não conta brindes" não está provado.
- **URLs Live** [PROVADO]: `/xstats/xavatarassetenum.ashx` (0x9294AC87) e `/xstats/syncavatarassets.ashx`
  (0x9294ACF5) só numa tabela de endpoints sem xref. Inúteis offline.
- **Desenho do avatar** [PROVADO]: `XamAvatarGetManifestLocalUser` (0x928CB624-0x928CB638, com trava
  global em 0x92685374) e `XamAvatarGetAssets` (0x92758BD8-0x92758BF0) só leem e desenham.
  `XamAvatarSetCustomAsset` só via wrapper 0x928CB858 (Lua `LoadCustomAsset` 0x9290E880 e 0x928B6CA0),
  nada de brindes.
- **Lua `Xbox.Avatar.Wear`** [PROVADO]: tabela 0x9296861C → 0x9290EE28. Aplica um asset numa **cópia**
  local do manifesto de 1000 bytes (0x9275F5F0/0x9275F508), recusa outro corpo
  (`XamAvatarManifestGetBodyType` & id[7], erro 0x9213DDB4) e não roupa (máscara, erro 0x9213DD90). Não
  grava nada. São as mesmas regras de `avatar::WearPart` no Kixenia.

Conclusão: não há código do dash para copiar na listagem de brindes. O modelo é o tratador do xam
(seção 2) e as telas do gamerprofile/AvatarEditor.

---

## 4. Editor e vestir

### 4.1 Lançamento [PROVADO]

`XamLaunchAvatarEditor(user, arg2, wchar* cmd)` (0x816E2ED0) monta 268 bytes
`{u32 'EPIX'=0x45504958, u32 user, u32 arg2, WCHAR cmd[128]}` (memset em sp+80, cópia de 128 por
0x8172DDA8 para sp+92, terminador `sth 0` em sp+346) e chama
`XdfLaunchNewImageFromCache('AvatarEditor.xex' @0x815FB3F8, buf, 268, 0)` em 0x816E2F40.

No dash, a Lua `LaunchAvatarEditor` (0x9295C160 → 0x927DABC0) chama `XamLaunchAvatarEditor(user, 0, 0)`
(0x927DABCC-0x927DABE0) [DEDUÇÃO: existe também o thunk 0x92183080 na vtable 0x9200316C que repassa os
três argumentos; não dá para garantir que o dash nunca passa comando].

### 4.2 AvatarEditor.xex [PROVADO]

- Não é cifrado: cabeçalho 0x3FF em 0x5100 = cifra 0, compressão 1 (basic); base 0x92000000; imports de
  `xam.xex` e `xboxkrnl.exe` em 0x64E0. Dá para descompactar e desmontar.
- Ao iniciar (0x920C4748-0x920C47A8) lê os dados de lançamento (268) e aceita `EPIX` (user de +4 → this+272)
  ou `CDX1` (0x43445831, user padrão).
- O comando WCHAR vira ASCII (`%S`, 0x920C2E10-0x920C2E48) e vai ao despachante 0x920ED998:
  `creator`→4, `closet`→22, **`award`→16**, `photo`→50, `marketplace`/`storelist:storefront`→67; prefixos
  `storelist`, `store`, `title`, `items` → 68 e depois 67.
- O menu principal cria o botão `awardables` com marca `award` e tela 16 (0x920EA2CC-0x920EA304).
- Recursos: `AvatarAwardSceneOverride`, `NoAwards.xur`, `scnAwardsGameIcon`, `awardeditem.png`,
  `awardeditemnotinstalled.png`, `award_locked_selected.png`, `'Unlock avatar awards by playing games.'`.

Então: **`XamLaunchAvatarEditor(user, 0, L"award")` abre o editor direto na lista de brindes**. Nenhum
comando aponta para um item específico.

### 4.3 O editor consulta os brindes [PROVADO]

0x920C3D60-0x920C3DB0: `XamUserCreateAvatarAssetEnumerator(this+272, title = id[12..15], 0, 0, 0, 100,
&cb, &h)`. O laço (0x920C3E04-0x920C3E44, passo 52) compara o asset id com `item+4/+12` e testa
`lwz 44; rlwinm. 0,14,14` (bit **0x00020000** em +44, que é o bit "ganho" escrito pela concessão).

Revalidação do manifesto [DEDUÇÃO]: 0x920C3EE0-0x920C3F10 percorre as peças de this+1956; para peças com
`id[6] & 0xF == 1` chama essa consulta e, quando ela devolve 1, remove a peça (0x9213BEA8) e marca o
manifesto como alterado. A leitura do sentido do bit pelo editor (remover se aceso) parece contraditória
com "0x20000 = ganho"; ver a seção 8.

Salvar: `XamAvatarSetManifest(this+272, this+1956, NULL)` (0x920C2794-0x920C27A4). O dash não importa
`XamAvatarSetManifest` [DEDUÇÃO: que só o editor grave não está provado].

`XamShowAvatarMiniCreatorUI` (0x816C45F8) manda só `{user, arg2}` em 0x21018 ao app 254: nada de brindes
[PROVADO].

### 4.4 O que o Kixenia tem para vestir [PROVADO]

- `XamAvatarWearNow` (`xam_avatar.cc:638-708`): lê o setting 0x63E80044, chama `avatar::WearPart`,
  grava xuid em +0x380 e regrava. Fora do editor devolve 0x80070057 por padrão.
- `avatar::WearPart` (`xam_avatar_assets.cc:1188`, 1174 no HEAD): corpo `ManifestBodyType & id[7]`,
  máscara `first_word & 0xFFFFE003`, `ApplyPartRecord` numa cópia. `AddPartToManifest` (:1243) via
  `avatar_debug_wear_item` (`xam_avatar.cc:250-266`). `XamAvatarSetManifest` (`:308-352`).
- O painel: `OpenAvatarEditor` (`game_list_panel_wx.cc:975-998`, chamado por `emulator_window.cc:3386`)
  abre o `AvatarEditorDialog` wx, que edita um `AvatarStyle` 2D próprio, **não** o manifesto.
- `UserProfile` só tem `GetAvatarManifest` (`user_profile.h:225`), sem setter.

---

## 5. Conteúdo nos jogos

### 5.1 AvatarAssetPack não tem brindes [PROVADO]

Os 23 `AvatarAssetPack` têm 13799424 bytes; md5 `c9465b61a52e65b1965702d16d6f3aca` igual nos 5
conferidos. PIRS, content type 0x8000 (0x344), title id 0xFFFE07DF (0x360), display "AvatarAsset", uma só
entrada `AvatarAssetPack.toc`. O xam monta com `'%s\AvatarAssetPack'` (0x8163318C, 0x8196B938). O Kixenia
já o usa como fallback do avatar do painel (`game_list_panel_wx.cc:940-948`).

### 5.2 AvatarAwards [PROVADO]

- Presente em 8 jogos: Kinect Adventures, Kinect Joy Ride, UFC Personal Trainer, Gears of Wars 3, Dance
  Paradise, Sonic Generations, Kinect Rush, Kinect Sports Ultimate Collection. Ausente em 007 Blood Stone,
  Just Dance 2019 e Just Dance Disney Party.
- PIRS, content type 0x2, title id do jogo. Dentro, um `<GUID>.acp` por variante; os 4 últimos bytes do
  GUID são o title id. Contagens: Gears 4, KA 10, Sonic 6, Rush 1, UFC 10, Joy Ride 10, KSUC 8, DP 10.
- O Kixenia já abre o pacote em `xgi_app.cc:80-151` (`FindAvatarAwardsPackage` para `game` e depois
  `update`, `XContentContainerDevice::CreateContentDevice` + `Initialize`).

### 5.3 O .acp (o que sobrou de provado)

- O asset id em 0x3E1 do cabeçalho é igual ao nome do arquivo nos 59 .acp (verificação). O id serve de
  ligação entre .acp, XGAA e GPD [DEDUÇÃO para a ligação com o GPD quando o id tem duas definições].
- `sub_category` em 0x3D9 só faz sentido como **little-endian** (Gears, Sonic, DP, Joy Ride, Rush, KSUC,
  UFC batem no enum de `xam_avatar.h`); no Kinect Adventures (0x06, 0x2B, 0x32, 0x25) não bate de jeito
  nenhum. `stfs_xbox.h:289-295` declara `be<uint32_t>` [PROVADO]. Não usar para agrupar.
- O award id não está no nome do .acp; só vem da XGAA/GPD [DEDUÇÃO].
- `vfs::ReadAvatarItemStrb` acha o STRB pelo conteúdo, sem depender do nome
  (`avatar_item_package.h:60-98`).

### 5.4 SPA [DEDUÇÃO]

XGAA versão 1 em `SpaSection::kMetadata`, lida por `SpaInfo::LoadAvatarAwards` (`spa_info.cc:111-134`,
`kXdbfSignatureXgaa` em `xdbf_io.h:31`). O esquema online do xam (0x8162DEF0, ref. 0x819099F4) lista
titleId, id, imageId, flags, assetId, name, description, lockedDescription, subCategory. Nenhum SPA real
foi aberto (os default.xex estão cifrados). O SPA só é carregado com o título rodando
(`emulator.cc:2492-2496`); na biblioteca parada a fonte é o GPD do título.

---

## 6. O que o Kixenia tem e o que falta

### Tem [PROVADO]
- Concessão 0xB0071: `xgi_app.cc:561` → `apps::AwardAvatarAssets` → `user_tracker.cc:133-193`.
- Instalação do .acp no conteúdo 0x9000 sem xuid: `xgi_app.cc:109-170` (`InstallAvatarAward`, nome em 32 hex).
- GPD: `GpdSection::kAvatarAward = 0x6`, `X_XDBF_GPD_AVATAR_AWARD` (0x2C), contadores
  all/male/female em `X_XDBF_GPD_TITLE_PLAYED` (`gpd_info.h:105-124`); getters
  `GetAvatarAwardEntry/Ids/Name/Description` (`gpd_info_title.h:53-56`), **sem getter do texto de não
  ganho**; `UserProfile::GetTitleAvatarAwards` (contagem + nomes dos ganhos).
- Painel: `game_list_panel_wx.cc:399-417` preenche `avatar_awards_possible/earned/avatar_award_names`;
  `862-870` monta `"%u / %u"` e nomes separados por `" · "`; `game_dashboard_wx.h:57-62` (campos do
  `Item`); `GameDashboard::DrawCardBack` (`game_dashboard_wx.cc:827-829` fato, `852-864` bloco de nomes).
- Prévia 3D: `RefreshConsoleAvatar` (`game_list_panel_wx.cc:906-965`: manifesto do perfil 0,
  `BuildHostAvatar`, `SetConsoleAvatar(PrepareConsoleAvatar(host))`, sai cedo com título aberto ou
  manifesto igual). `FindAsset` → `FindInstalledAsset` para fonte 1 (`xam_avatar_assets.cc:441-517`).

### Diverge do xam [PROVADO]
1. `spa_info.h:250-266`: raw+24 chamado de `id` (é `image_id`), raw+32 chamado de `image_id` (é desconhecido).
   `GetAvatarAwards(id)` compara raw+24; o xam compara `u16 asset_id[4..5]`.
2. `gpd_info_title.cc:141-173`: chave da seção 6 = `award->id`; o xam usa
   `title<<32 | idx<<16 | body<<8`. Grava raw+32 em E+20; o xam grava raw+24 em E+20 e raw+32 em E+36.
3. `user_tracker.cc:133-193`: grava só `definitions.front()` e `flags |= 0x20000`; o xam grava **cada**
   definição com `0x120000` (|0x10000 se online).
4. Contadores (`user_tracker.cc:179-187, 510-525`): 1 por award_id; o xam soma 1 por definição.
5. `XamAvatarGetInstalledAssetPackageDescription` (`xam_avatar.cc:490-507`) lê `X_ASSET_ID`
   (`xam_avatar.h:20-24`) sem troca de bytes: nome e title id saem invertidos em relação ao xam.

### Falta [PROVADO]
- `XamUserCreateAvatarAssetEnumerator` (0x802), `XamShowAvatarAwardsUI`, `XamShowAvatarAwardGamesUI`,
  `XamLaunchAvatarEditor`, `XamShowAvatarMiniCreatorUI`: só linhas em `xam_table.inc`.
- `XamAvatarReinstallAwardedAsset` é stub que devolve 0 (`xam_avatar.cc:716-721`);
  `XamAvatarGetAssetIcon` é `kStub` (`xam_avatar.cc:461`).
- `UserProfile::SetAvatarManifest` (vestir persistente).
- Lista completa por título para a UI (ganhos e não ganhos, com textos, flags, data e imagem).

---

## 7. Plano para a dashboard do Kixenia

Ordem pensada para cada passo ser testável sozinho. Passos 1-2 corrigem dados; 3-6 são a UI; 7-9 são
opcionais.

### Passo 1 — Corrigir a XGAA (`src/xenia/kernel/xam/xdbf/spa_info.*`)
- `spa_info.h:250-266`: renomear raw+24 → `image_id`, raw+32 → `unk32`; adicionar
  `uint16_t award_index() const { return load_be<uint16_t>(asset_id + 4); }`.
- `spa_info.cc:136-145` `GetAvatarAwards(award_id)`: comparar `award_index()`.
- Todo uso de `award->image_id` para ícone passa a usar o raw+24 (`GetIcon`/`AddImage`).
- **Testar**: Kinect Adventures e Sonic rodando; logar, por entrada XGAA, `award_index`, `image_id`,
  `id[7]&0xF`, e conferir que `GetIcon(image_id)` acha imagem para todas e que 5 índices × 2 corpos dão as
  10 entradas no KA.

### Passo 2 — Corrigir gravação e contagem no GPD
- `gpd_info.h:86-103`: renomear o campo +36 para `unk36`.
- `src/xenia/kernel/xam/xdbf/gpd_info_title.cc:141-173` (`AddAvatarAward`): chave
  `(title<<32)|(award_index<<16)|((id[7]&0xF)<<8)`; E+20 = raw+24; E+36 = raw+32; uma entrada por
  definição XGAA.
- `src/xenia/kernel/xam/user_tracker.cc:133-193` (`AwardAvatarAsset`): percorrer **todas** as definições do award_id; pular as
  que já têm 0x20000 ou 0x40000; flags `|= 0x120000` (|0x10000 se o perfil é online); FILETIME; copiar
  imagem `image_id` do SPA. Contadores: +1 em all por definição, +1 em male/female conforme `id[7]&0xF`.
- `user_tracker.cc:461-471` (criação na 1ª execução) e `510-525` (possíveis): mesma chave e contagem
  por definição.
- GPDs já gravados com a chave antiga: migração simples ao carregar (se a chave não tem o title id nos 32
  bits altos, regravar com a chave nova).
- **Testar**: ganhar o brinde dos óculos no KA → duas entradas na seção 6 (corpos 1 e 2), all = 2,
  male = 1, female = 1, flags com 0x120000, imagem presente na seção 2 do GPD do título.

### Passo 3 — API de leitura para a UI (`user_profile.h`, `gpd_info_title.*`)
- `GpdInfoTitle::GetAvatarAwardUnachieved(id)` (índice 2 em `GetEntryString`).
- `struct AvatarAwardView { uint8_t asset_id[16]; uint16_t award_index; uint8_t body; uint32_t flags;
  bool earned; bool secret; uint64_t unlock_time; uint32_t image_id; std::u16string name, desc,
  locked_desc; std::vector<uint8_t> image; };`
- `UserProfile::GetTitleAvatarAwardList(title_id)`: percorre `GetAvatarAwardIds()` na ordem do xam
  (inversa), preenche a struct, `earned = flags & 0x20000`, `secret = !(flags & 0x8)` [DEDUÇÃO para a
  flag 0x8], imagem por `GpdInfo::GetImage(image_id)` (só existe para ganhos).
- **Testar**: perfil com o KA jogado → 10 itens, 2 ganhos com imagem e data, 8 não ganhos com textos.

### Passo 4 — Ícones e lista offline a partir do `AvatarAwards`
- Novo helper (ex.: `src/xenia/ui/avatar_awards_wx.{h,cc}` ou função em `game_list_panel_wx.cc`):
  `LoadGameAvatarAwards(path)` → abre `<pasta>/AvatarAwards` com
  `vfs::XContentContainerDevice::CreateContentDevice("", path)` + `Initialize()` (como em
  `xgi_app.cc:146-151`), lista `root->children()` com extensão `.acp`, lê de cada um o asset id
  (cabeçalho 0x3E1 via `ReadContainerHeader`) e o PNG interno `icon.png` (procurar sem diferenciar
  caixa). Não confiar na miniatura do cabeçalho nem na descrição (ver a seção 8).
- Juntar com o passo 3 pelo asset id de 16 bytes. Para jogos sem `AvatarAwards` (ou em ISO/contêiner),
  mostrar só a lista/contagem do GPD.
- Carregar sob demanda em `GameDashboard::EnsureDetails` (`game_dashboard_wx.h:118`), nunca na varredura
  da biblioteca.
- **Testar**: Gears 3 (4 .acp), UFC (sem miniatura no cabeçalho), KA (asset_v2 minúsculo), um jogo sem
  pacote (007 Blood Stone).

### Passo 5 — Modelo do item do painel
- `game_dashboard_wx.h:57-62`: trocar `avatar_award_names` por `std::vector<AwardView>` (texto, estado,
  corpo, data, `wxBitmap icon`), mantendo `avatar_awards` ("x / y").
- `game_list_panel_wx.cc:399-417` e `862-870`: preencher o vetor a partir do passo 3 (por perfil
  0..3, como já faz) e anexar os ícones do passo 4.
- O "x de y" pode continuar vindo de `all_avatar_awards` (ou male/female conforme o corpo do avatar do
  perfil), coerente com a contagem por definição do passo 2.

### Passo 6 — Desenho em `GameDashboard::DrawCardBack` (`game_dashboard_wx.cc:733`, bloco 852-864)
- Faixa de ícones (128px reduzidos); ganhos em cor, não ganhos esmaecidos com cadeado; secretos não
  ganhos com ícone genérico e o texto "Brinde secreto: desbloqueie para saber mais" (equivalente ao
  xam). Rótulo "x de y obtidos".
- Tooltip/detalhe: nome, descrição de ganho ou de não ganho, data, corpo (masculino/feminino/ambos).
- Filtro opcional por corpo do avatar do perfil (`avatar::ManifestBodyType(manifest) & body`).
- **Testar**: tema claro/escuro, cartão com 0, 1, 4 e 10 brindes, textos longos, jogo sem brindes.

### Passo 7 (opcional) — Prévia "vestir" no avatar 3D
- `GameListPanel::PreviewAvatarAward(asset_id)`: igual a `RefreshConsoleAvatar`, mas copia o manifesto,
  aplica `avatar::WearPart(copia, asset_id, &changed)` e só então `BuildHostAvatar`; não passar pela
  comparação `manifest == console_manifest_`; restaurar ao sair. Aviso quando `changed == false` (outro
  corpo). Só com título fechado [DEDUÇÃO: a sequência nunca foi executada no painel].
- Para itens não instalados, `FindInstalledAsset` não acha nada: seria preciso um cache de STRB alimentado
  pelo `asset_V2.bin` do `AvatarAwards`. Não existe hoje.
- **Testar**: óculos do KA vestidos num avatar masculino e recusados num feminino da variante errada.

### Passo 8 (opcional) — Vestir de verdade
- `UserProfile::SetAvatarManifest` gravando 0x63E80044 no `GpdInfoProfile` + `FlushUserData`, reusando a
  lógica de `XamAvatarWearNow` (`xam_avatar.cc:638-708`). Depois `RefreshConsoleAvatar`.

**Feito (28/11).** Um clique direito num brinde ganho, no verso da capa, oferece "Vestir no avatar". Isso chama `UserTracker::WearAvatarAsset`, que o `XamAvatarWearNow` agora também usa.

Prova do xam 17559 [PROVADO, com refutação adversarial]:
- **No AvatarEditor (título 0x584D07D1).** O `XamAvatarWearNow` (0x81674E60) não veste nada. Ele grava `{user, asset id}` num anel de 8 entradas, chama `XamSendMessageToLoadedApps(0x8000000E, 0x80050018, &entrada)` e `XNotifyBroadcast(0x80050018, &entrada)`, completa o overlapped com 0 e devolve 0.
- **Fora do editor.** Manda `{user, asset id}` ao app 0xF3 com a mensagem 0x600018. O tratador 0x81982890:
  - chama `XamUserGetXUID(user, 7)`, que devolve 0x80070057 com índice ≥ 4 e 0x80070525 sem usuário;
  - lê o setting 0x63E80044 do 0xFFFE07D1 e devolve 0x80990001 se ele não tiver exatamente 1000 bytes, o que vale também para perfil sem avatar;
  - com corpo diferente, devolve S_OK sem gravar;
  - com máscara 0xFFFFE003, devolve 0x80070057;
  - aplica o registro da peça (0x8196D1B0);
  - grava o xuid offline em +0x380 e zera 5 bytes em +0x388;
  - grava pelo `XamUserWriteProfileSettings`.
- O xam não exige o item instalado nem o brinde ganho. O painel só oferece vestir os ganhos.
- Não está modelado: a atualização do ProfileAssetCache depois da gravação (0x81981FE0).

Testado: compila, testes e smoke de 6 jogos. Não testado na tela, porque falta um perfil com brinde ganho e avatar próprio.

### Passo 9 (opcional) — Fidelidade do xam
- `XamUserCreateAvatarAssetEnumerator_entry(dword user, dword title, qword xuid, dword flags, dword start,
  dword count, lpdword cb, lpdword handle)` com as regras da seção 2.2 (registros de 52/516, strings no fim
  do buffer, ordem inversa, 0x80070012 no fim). Sem isso o AvatarEditor real não mostra brindes.
- `XamLaunchAvatarEditor` com os 268 bytes EPIX; botão "Brindes" no painel chamando com `L"award"`.
- Corrigir `X_ASSET_ID` com `be<>` (`xam_avatar.h:20-24`).
- Notificação 0x3C na concessão (opcional).

**Feito (28/11).** O enumerador, o editor e o `X_ASSET_ID` estão implementados.

Arquivos:
- `src/xenia/kernel/util/avatar_asset_enum.h`: formato e regras, com testes.
- `src/xenia/kernel/xam/xam_avatar_award_enum.cc`: o export 0x802 e o `XamLaunchAvatarEditor`.
- `xam_info.cc`: o `XdfLaunchNewImageFromCache`.

O que a nova prova corrigiu nas seções 2.2 a 4.3 [PROVADO, com refutação adversarial]:
- **De onde vem a lista.** O xam não percorre as entradas da seção 6. Ele lê uma lista de itens de 16 bytes `{id da entrada, id de sync}` na entrada {6, id 1}. A chave literal vem de 0x81933E60 `li 3,1` e é buscada por 0x81924540. É o formato da sync list do XDBF. A lista é percorrida do último item para o primeiro, e entradas ausentes dela não aparecem.
  - O Kixenia não grava sync list. Por isso usa a lista quando o GPD tem uma (id 0x100000000 ou 1) e põe primeiro as entradas que faltam nela.
- **Strings.** Começam em `E + u32(E+0)`, uma atrás da outra: nome, descrição de ganho e de não ganho. Uma flag apagada ainda avança o cursor. Uma string que não cabe é truncada com terminador (0x8191B3B0). Elas também saem para brindes não ganhos.
- **Falta de espaço aborta a chamada inteira.** Menos de 52 bytes de registro, menos de 464 de strings ou entrada acima de 508 bytes dão 0x8007007A com 0 itens e índice parado, embora registros já estejam no buffer (0x8192A170 → 0x8192A1C4).
- **Avanço do índice.** Só avança num sucesso com itens (0x81908394). Zero itens dão 0x80070012. Entrada ausente conta como falha e consome a posição.
- **Erros do 0x802 e do XamEnumerate.**
  - Na criação, o chamador recebe 1627 com `*phEnum = -1`, nunca o 0x80070490 interno. O `*pcbBuffer` já foi gravado (0x8167011C).
  - O usuário é exigido de novo no XamEnumerate (0x81908314, erro 87).
- **Com xuid.** É um pedido à Xbox Live (0x8190EC20, serviço 0x714 pelo app 0xFC). Toda falha, inclusive offline, vira 0x80070012 (0x819083D8). O Kixenia devolve sempre isso. A pergunta 8.4 fica respondida.
- **XamLaunchAvatarEditor.**
  - O comando é copiado como `wcsncpy`, com o caractere 127 zerado.
  - `XdfLaunchNewImageFromCache(nome, dados, tamanho, flags)` devolve 0x80070057 sem nome ou com dados de tamanho 0, e 0x80070490 sem o arquivo. Senão grava os dados de lançamento e chama `XamLoaderLaunchTitleEx(caminho, 0, 0, flags)`.
  - O Kixenia procura a imagem em `\SystemRoot` e depois ao lado do `avatar_asset_package`.
- **Seção 4.3, revalidação do manifesto.** O sentido estava invertido. O editor repõe a peça padrão (0x9213BEA8) quando o brinde **não** está ganho ou não aparece (0x920C3F00, 0x920C3F70). Não há contradição com 0x20000 = ganho.
- **Seção 4.2.** Com CDX1, falha de leitura ou magic desconhecido, o usuário é 0. O comando só é lido quando `this+1 == 0`, e a comparação é inteira e sem diferenciar caixa (0x92106D50).

Medido: o AvatarEditor.xex 17559 lê os 268 bytes EPIX com `award` pelo `XamLoaderGetLaunchData`.

Não medido:
- o editor listando brindes de um perfil de verdade, porque não há perfil de teste sem a interface;
- o `XamLaunchAvatarEditor` chamado por um título.

---

## 8. Perguntas em aberto

1. Semântica do u32 XGAA raw+32 (vai para E+36 do GPD e +48 do registro). Sem getter com nome no xam.
2. Quem chama o método 7 (0x8192D670) para criar as entradas não ganhas, e se respeita a flag 0x8.
3. Significado do byte `user+20` testado em 0x8190F3E0 e 0x8190A460 (convidado? perfil não carregado?).
4. O caminho com xuid (0x8190EC20): cache do GPD remoto ou leitura online? Não lido.
5. Bit 0x40000, que bloqueia a concessão em 0x8192A48C: "não ganhável"?
6. Conferir num SPA real (Kinect Adventures) que `u16 id[4..5] == award_id` enviado pelo jogo e que raw+24
   é um id presente na seção de imagens. Também a flag 0x8 como "visível antes de ganhar".
7. Ordem real das tentativas GAME:/UPDATE: em 0x81909D30 e se a 2ª string é mesmo do title update.
8. O AvatarEditor remove peças de brinde quando o bit 0x20000 está aceso (0x920C3EE0)? Isso parece
   contraditório com 0x20000 = ganho. Pode ser que a função 0x920C3D50 seja usada com sentido invertido no
   chamador; falta reler.
9. Significado do nibble alto do byte 7 e dos bytes 8..11 do asset id.
10. Por que o `sub_category` do Kinect Adventures não bate com o enum.
11. Origem das telas de gamerprofile.xex (não está no SystemUpdate extraído) e prova de que 0x816C77C8 é o
    tratador do app 254. Quem formata `'%u of %u awarded'`.
12. O terceiro dword do EPIX (arg2) e quem produz `CDX1`. O que a tela 16 do editor faz ao escolher um item
    (WearNow ou só `SetManifest` na saída).
13. Se `FindInstalledAsset` funciona com o título fechado, no estado do content manager do painel.
14. Jogos em ISO/contêiner: montar o disco para ler `AvatarAwards` (não existe hoje no painel).

### Descartados (3 REFUTADOS)
- ".acp tem exatamente dois arquivos (asset_V2.bin e icon.png)": em Dance Paradise, Joy Ride e KSUC há
  também `asset.bin`.
- "O cabeçalho do .acp traz nome, descrição de ganho e miniatura 64x64 sempre": UFC não tem miniatura no
  cabeçalho e várias descrições são texto de marketing.
- "Layout do asset id com skeleton_version_mask = 2": vale 3 em DP, Joy Ride e KSUC.

Consequência para o plano: procurar o STRB pelo conteúdo, o ícone pelo `icon.png` interno e os textos pelo
GPD/SPA.
