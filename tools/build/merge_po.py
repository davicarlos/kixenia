#!/usr/bin/env python3
"""Bring each assets/locale/<lang>/xenia.po in line with xenia.pot.

Usage: merge_po.py <xenia.pot> <lang.po> [...]

Keeps every translation whose msgid is still in the template, adds the new
msgids with an empty msgstr (shown in English until translated), drops the
ones no longer in the source, and takes the template's order and source
references. The header of each .po is kept as it is.

Pure stdlib, like extract_strings.py: no system gettext needed.
"""
import re
import sys

_LINE = re.compile(r'^(msgctxt|msgid|msgid_plural|msgstr(?:\[\d+\])?) "(.*)"$')
_CONT = re.compile(r'^"(.*)"$')


def parse(path):
    """Returns (header_block, entries); each entry is a dict with 'refs',
    'flags', 'fields' (ordered list of (keyword, escaped value))."""
    with open(path, encoding="utf-8") as f:
        blocks = f.read().split("\n\n")
    header = None
    entries = []
    for block in blocks:
        lines = [l for l in block.split("\n") if l.strip()]
        if not lines:
            continue
        entry = {"refs": [], "flags": [], "comments": [], "fields": []}
        for line in lines:
            if line.startswith("#:"):
                entry["refs"].append(line)
            elif line.startswith("#,"):
                entry["flags"].append(line)
            elif line.startswith("#~"):
                continue
            elif line.startswith("#"):
                entry["comments"].append(line)
            else:
                m = _LINE.match(line)
                if m:
                    entry["fields"].append([m.group(1), m.group(2)])
                    continue
                m = _CONT.match(line)
                if m and entry["fields"]:
                    entry["fields"][-1][1] += m.group(1)
        fields = dict(entry["fields"])
        if "msgid" not in fields:
            continue
        if fields["msgid"] == "" and header is None:
            header = block.strip("\n")
            continue
        entry["msgid"] = fields["msgid"]
        entries.append(entry)
    return header, entries


def format_value(value):
    # Long or multi-line strings as continuation lines, like the template.
    if "\\n" in value[:-2] or len(value) > 70:
        parts = re.split(r"(?<=\\n)", value)
        out = ['""']
        for part in parts:
            if part:
                out.append(f'"{part}"')
        return "\n".join(out)
    return f'"{value}"'


def main():
    if len(sys.argv) < 3:
        print(__doc__, file=sys.stderr)
        sys.exit(2)
    _, template = parse(sys.argv[1])
    for po_path in sys.argv[2:]:
        header, existing = parse(po_path)
        known = {e["msgid"]: e for e in existing}
        kept = added = 0
        out = [header or 'msgid ""\nmsgstr ""']
        for entry in template:
            old = known.get(entry["msgid"])
            lines = list(old["comments"]) if old else []
            lines += entry["refs"]
            if old:
                lines += old["flags"]
                fields = old["fields"]
                kept += 1
            else:
                fields = [["msgid", entry["msgid"]], ["msgstr", ""]]
                added += 1
            for keyword, value in fields:
                lines.append(f"{keyword} {format_value(value)}")
            out.append("\n".join(lines))
        dropped = len(known) - kept
        with open(po_path, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n\n".join(out) + "\n")
        print(f"{po_path}: {kept} kept, {added} new, {dropped} dropped")


if __name__ == "__main__":
    main()
