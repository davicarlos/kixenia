#!/usr/bin/env python3
"""Gera info.toml para o painel da biblioteca a partir de docs/kixenia.

Para cada nota em docs/kixenia/kinect/jogos/*.md acha a pasta do jogo no HD
(pela linha "**No HD:** `Pasta`" ou por um caminho ".../Xbox 360/Pasta/...")
e escreve ali um info.toml com o que a nota diz:

  kinect = "sim" / "não"   (a nota marca os jogos "sem Kinect")
  descricao               (primeira frase da nota, quando ela descreve o jogo)
  editora, ano            (quando a primeira frase os traz: "X, da Editora (2011)")
  nota                    (contagem do quadro "Estado no Xenia Edge")

Nunca sobrescreve um info.toml existente. Sem --escrever só mostra o que faria.

Uso:
  tools/kixenia/gerar_info_toml.py [--hd "/mnt/hd8tb/Xbox 360"] [--escrever]
"""

import argparse
import pathlib
import re
import sys

REPO = pathlib.Path(__file__).resolve().parents[2]
DOCS = REPO / "docs" / "kixenia" / "kinect" / "jogos"
IGNORAR = {"README.md", "nike-entradas.md"}


def limpar_markdown(texto):
    texto = re.sub(r"\[([^\]]+)\]\([^)]*\)", r"\1", texto)  # links
    texto = re.sub(r"[*_`]", "", texto)
    return " ".join(texto.split())


def primeira_frase(linhas):
    """Primeira frase do parágrafo logo abaixo do título, quando descreve o jogo.

    As notas que começam por um aviso, uma lista ou o "No HD" não abrem com uma
    descrição; nesses casos não há descrição.
    """
    for linha in linhas[1:]:
        linha = linha.strip()
        if not linha:
            continue
        if linha.startswith((">", "#", "|", "-", "*", "Relacionado")):
            return ""
        if "0x" in linha:
            return ""
        texto = limpar_markdown(linha)
        m = re.search(r"^(.{30,}?[.!])(\s|$)", texto)
        frase = m.group(1) if m else texto
        frase = re.split(r"\s(Contêiner|Executável|Pacote)\b", frase)[0].strip()
        return frase if len(frase) >= 30 else ""
    return ""


def editora_ano(frase):
    editora = ano = ""
    m = re.search(r",\s+da\s+([^(,:]+?)\s*\(", frase)
    if m:
        editora = m.group(1).strip()
    m = re.search(r"\b(19[89]\d|20[0-2]\d)\b", frase)
    if m:
        ano = m.group(1)
    return editora, ano


def estado(texto):
    m = re.search(r"## Estado no Xenia Edge(.*?)(\n## |\Z)", texto, re.S)
    if not m:
        return ""
    linhas = [l for l in m.group(1).splitlines() if l.startswith("|")]
    if len(linhas) <= 2:
        return ""
    celulas = [l.split("|")[2] for l in linhas[2:] if l.count("|") >= 3]
    ok = sum("✅" in c for c in celulas)
    meio = sum("🟡" in c for c in celulas)
    ruim = sum("❌" in c for c in celulas)
    if not (ok or meio or ruim):
        return ""
    return f"Estado no Kixenia: {ok} etapas ok, {meio} parciais, {ruim} falhando."


def pasta_no_hd(texto, hd):
    candidatos = re.findall(r"\*\*No HD:\*\*\s*`([^`]+)`", texto)
    candidatos += re.findall(r"Xbox 360/([^/`]+)/", texto)
    for nome in candidatos:
        pasta = hd / nome
        if pasta.is_dir():
            return pasta
    return None


def toml_str(valor):
    return '"' + valor.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--hd", default="/mnt/hd8tb/Xbox 360", type=pathlib.Path)
    ap.add_argument("--escrever", action="store_true")
    args = ap.parse_args()

    escritos = pulados = sem_pasta = 0
    for doc in sorted(DOCS.glob("*.md")):
        if doc.name in IGNORAR:
            continue
        texto = doc.read_text(encoding="utf-8")
        linhas = texto.splitlines()
        if not linhas or not re.search(r"título [0-9A-F]{8}", linhas[0]):
            continue
        pasta = pasta_no_hd(texto, args.hd)
        if not pasta:
            sem_pasta += 1
            print(f"sem pasta no HD: {doc.name}")
            continue
        destino = pasta / "info.toml"
        if destino.exists():
            pulados += 1
            print(f"já existe: {destino}")
            continue

        kinect = ("não" if re.search(
            r"sem\s+\**Kinect|Não usa o sensor|nenhuma importação do sensor",
            texto) else "sim")
        frase = primeira_frase(linhas)
        editora, ano = editora_ano(frase) if frase else ("", "")
        nota = estado(texto)

        saida = [
            "# Informações do jogo para o painel do Kixenia.",
            f"# Gerado de docs/kixenia/kinect/jogos/{doc.name}; pode editar.",
            "# Campos aceitos: descricao, genero, jogadores, desenvolvedora,",
            "# editora, ano, kinect, nota.",
        ]
        if frase:
            saida.append(f"descricao = {toml_str(frase)}")
        if editora:
            saida.append(f"editora = {toml_str(editora)}")
        if ano:
            saida.append(f"ano = {toml_str(ano)}")
        saida.append(f"kinect = {toml_str(kinect)}")
        if nota:
            saida.append(f"nota = {toml_str(nota)}")
        conteudo = "\n".join(saida) + "\n"

        if args.escrever:
            destino.write_text(conteudo, encoding="utf-8")
            escritos += 1
            print(f"escrito: {destino}")
        else:
            print(f"--- {destino}\n{conteudo}")

    acao = "escritos" if args.escrever else "a escrever"
    print(f"\n{escritos if args.escrever else '-'} {acao}, {pulados} já existiam, "
          f"{sem_pasta} sem pasta no HD", file=sys.stderr)


if __name__ == "__main__":
    main()
