# Medição de exceções e quedas (2026-11-22)

Cada item da coleção rodou 25 a 30 s no Xenia Edge release, contando as exceções que o jogo levanta e que o Xenia não entrega (`RtlRaiseException ... not delivered`) e as quedas (`CRASH DUMP` ou `Host-side crash`).

## Resultado

- **96 itens medidos** (37 com `default.xex` solto e 59 em pacote XBLA ou GoD, estes pelo caminho do catálogo): **0 exceções** em todos. Nenhum jogo da coleção usa hoje `RtlUnwind` ou `__C_specific_handler` em tempo de execução, nos primeiros 30 s. O SEH (`RtlVirtualUnwind` e a ligação do `__C_specific_handler`) segue sem caso real e fora do trabalho.
- **3 quedas** no total (dois dos pacotes e o Dance Central 3):

| Jogo | Queda | Causa |
|---|---|---|
| Motion Explosion (GoD) | quadro ~550, escrita em 0x50 do convidado, dentro de `XamAvatarGetAssets` | **Corrigida** (`a2d596930`): com o corpo na máscara, o fim de `GetAssets` lia a raiz do esqueleto pelo campo errado do componente do corpo (0) e escrevia em `0 + 0x50`. Agora 60 s sem queda e 87 componentes de avatar construídos. |
| Kinect Michael Jackson The Experience (GoD) | quadro ~56, `InitializationThread` encerrada, depois leitura em 0 em 0x82FCFE5C (`lwz r10, 0(r31)` com `r31` vindo da chamada virtual de um alocador do jogo) | **Provável arquivo ausente no pacote**: logo antes aparece `NtCreateFile(d:\Common\Font\base.fnt) = C000003A` (caminho não encontrado), enquanto `\Common\Shaders\...` abre. Não está provado nem que o pacote GoD esteja incompleto nem que o Xenia deixe de listar o arquivo; falta conferir a pasta `Common\Font` dentro do GoD. Conferido com a listagem do próprio Xenia (`xenia-vfs-dump --source=<arquivo do GoD> --list_only=true`, 1096 entradas): o GoD tem as 32 partes `Data0000` a `Data0031` e a pasta `Common` só traz `Shaders` e `PostureRecording`; **não existe `Common\Font` nem arquivo `.fnt` no pacote**. O Xenia lista o que o GoD contém, então o `base.fnt` falta no próprio pacote (conversão incompleta do disco ou arquivo que o jogo gera/baixa), e a leitura nula do jogo vem dessa ausência. Não é defeito do emulador; refazer o GoD a partir do disco é o caminho. |
| Dance Central 3 (`default.xex`) | ~21,8 s, escrita no endereço 0 em 0x82311A94 | Asserção do próprio jogo (ver [dance-central-3-aborto.md](dance-central-3-aborto.md)); qual asserção é, não se sabe. |

## Como isso foi achado

O crash dump do Xenia passou a listar, em quedas de thread comum e de fibra, os endereços de retorno prováveis e as cadeias legíveis da pilha. No caso do Motion Explosion a cadeia `Avatar_SizeRef` e o endereço de retorno apontaram para a importação `XamAvatarGetAssets` (ordinal 1505, `0x5E1`), o que localizou a falha no código do emulador e não no jogo.
