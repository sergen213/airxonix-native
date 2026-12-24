#!/usr/bin/env python3
"""Move our names for AirXonix 1.37 between zword and docs/data/airxonix-1.37-symbols.json.

    symbols.py export            zword -> table
    symbols.py import            table -> zword (for an empty store: --store DIR)
    symbols.py check             what is unnamed, what breaks the naming convention
    symbols.py listing --out DIR readable C of the whole program, private use only

The table holds our own words and addresses: names, signatures, structure definitions and
comments.  It holds no code, no bytes and no text of the game; `export` refuses a comment
that quotes a string of the program.  See docs/symbols.md.

zword is started as a program of its own (`zword-mcp`, JSON over its standard input and output)
on the store given with --store, so this script works in and outside an agent session.
`listing` needs Ghidra: zword does not translate x87 instructions, Ghidra does.
"""
import argparse
import bisect
import collections
import itertools
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import textwrap

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TABLE = os.path.join(ROOT, "docs/data/airxonix-1.37-symbols.json")
PROGRAM_SHA256 = "444d8f32885c6f247a0da3624ff1086f342ebe2587c785f916afe4aa5fb6e318"
AUTHOR = "symbols.py"

ENGINE_BEGIN, GAME_BEGIN, LIBRARY_BEGIN = 0x401000, 0x40E6F0, 0x422920
REGISTRATION_CHECK = 0x413170  # recognised and left alone, so it is not listed either
DATA_BEGIN, DATA_END = 0x43C000, 0x5B3000
# Array access with a counter that starts at one: the address lies before the device table and is no variable.
BEFORE_AN_ARRAY = {0x448A40, 0x448A48}

GENERATED = re.compile(r"^(FUN|DAT|LAB|PTR|UNK|sub|loc|data|unk|local|param|arg|var|field|d3dx|crt|g)_?[0-9a-f]*[0-9][0-9a-f]*$|"
                       r"^(FUN|DAT|LAB|PTR|UNK|sub|loc|d3dx|crt|g)_\w*[0-9a-f]{5,}$|"
                       r"^(v|[a-z]{1,4}Var|uStack|iStack|fStack|puStack|pfStack|local_|stack_)[0-9a-f_]+$")
SNAKE = re.compile(r"^[a-z][a-z0-9]*(_[a-z0-9]+)*$")
PASCAL = re.compile(r"^[A-Z][A-Za-z0-9]*$")
LISTING_NOTE = "listing.names."


class Zword:
    """One zword server process; calls are answered in order."""

    def __init__(self, options):
        self.program = options.program
        self.process = subprocess.Popen(
            [options.server, "--store", os.path.expanduser(options.store), "--import-root",
             os.path.expanduser(options.import_root), "--tools", "compact"],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.serial = 0
        self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                    "clientInfo": {"name": AUTHOR, "version": "1"}})
        self.send({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.stdin.close()
        self.process.wait()

    def send(self, message):
        self.process.stdin.write(json.dumps(message).encode() + b"\n")
        self.process.stdin.flush()

    def request(self, method, params):
        self.serial += 1
        self.send({"jsonrpc": "2.0", "id": self.serial, "method": method, "params": params})
        while True:
            line = self.process.stdout.readline()
            if not line:
                sys.exit("symbols.py: the zword server ended")
            answer = json.loads(line)
            if answer.get("id") == self.serial:
                if "error" in answer:
                    sys.exit(f"symbols.py: zword: {answer['error'].get('message')}")
                return answer["result"]

    def call(self, name, /, **arguments):
        """A direct tool; the answer is the tool's JSON document."""
        arguments.setdefault("path", self.program)
        return self.document(self.request("tools/call", {"name": name, "arguments": arguments}))

    def invoke(self, name, /, **arguments):
        """An operation behind invoke_tool."""
        arguments.setdefault("path", self.program)
        return self.document(self.request("tools/call", {
            "name": "invoke_tool", "arguments": {"name": name, "arguments": arguments}}))

    @staticmethod
    def document(result):
        document = result.get("structuredContent")
        if document is None:
            text = "".join(part.get("text", "") for part in result.get("content", []))
            try:
                document = json.loads(text)
            except ValueError:
                document = {"status": "error", "text": text}
        if result.get("isError"):
            document.setdefault("status", "error")
        return document

    def functions(self):
        rows, offset = [], 0
        while offset is not None:
            page = self.call("list_functions", budget_ms=120000, limit=256, offset=offset, max_reply_bytes=1500000, name_sources=True)
            rows += page["functions"]
            offset = page.get("next_offset")
        return rows

    def entries(self):
        rows, page = [], self.invoke("export_annotations")
        while True:
            if page["binary_id"] != PROGRAM_SHA256:
                sys.exit("symbols.py: this is not the reference build (Milka English)")
            rows += page["entries"]
            if not page.get("next_offset"):
                return rows
            page = self.invoke("export_annotations", offset=page["next_offset"], revision=page["revision"])


def hexadecimal(address):
    return f"0x{address:x}"


def table_from_entries(entries):
    """zword's flat annotations as one record per function, variable and type."""
    functions = collections.defaultdict(dict)
    variables = collections.defaultdict(dict)
    types = {}
    for entry in entries:
        kind, key, value = entry["kind"], entry["key"], entry["value"]
        if kind == "function_name":
            functions[key]["name"] = value
        elif kind == "function_comment":
            functions[key]["comment"] = value
        elif kind == "type.function_signature":
            functions[key]["signature"] = value["decl"]
        elif kind == "variable_name":
            address, variable = key.split("/", 1)
            functions[address].setdefault("variables", {})[variable] = value["name"] if isinstance(value, dict) else value
        elif kind == "type.variable":
            address, variable = key.split("/", 1)
            functions[address].setdefault("variable_types", {})[variable] = [value.get("name") or "", value["c"]]
        elif kind == "global_name":
            variables[key]["name"] = value
        elif kind == "type.global":
            variables[key]["type"] = value["c"]
            variables[key]["size"] = value["size"]
            if value.get("name"):
                variables[key].setdefault("name", value["name"])
        elif kind == "address_comment":
            functions.setdefault("comments", {})[key] = value
        elif kind == "note" and key.startswith("global."):
            variables[key[len("global."):]]["comment"] = value
        elif kind == "note" and key.startswith(LISTING_NOTE):
            functions[key[len(LISTING_NOTE):]]["listing_names"] = json.loads(value)
        elif kind in ("type.struct", "type.union", "type.enum"):
            text = re.sub(r"\s*// (0x[0-9a-f]+|size .*)$", "", value["decl"], flags=re.M)
            types[key] = {"name": key, "kind": kind[5:], "size": value.get("size"), "c": text}
        elif kind == "type.typedef" and value["c"] != "struct " + key:
            types[key] = {"name": key, "kind": "typedef", "c": value["decl"]}
    comments = functions.pop("comments", {})

    def rows(records):
        for key in sorted(records, key=lambda text: int(text, 16)):
            record = {"address": key, **records[key]}
            for field in ("variables", "variable_types", "listing_names"):
                if field in record:
                    record[field] = dict(sorted(record[field].items(), key=lambda item: natural(item[0])))
            yield record

    return {
        "format": "airxonix-symbols", "version": 1,
        "program": {"build": "milka-en", "sha256": PROGRAM_SHA256, "image_base": "0x400000"},
        "types": [types[name] for name in sorted(types)],
        "functions": list(rows(functions)),
        "globals": list(rows(variables)),
        "comments": dict(sorted(comments.items())),
    }


def natural(text):
    return [int(part) if part.isdigit() else part for part in re.split(r"(\d+)", text)]


def export(options):
    with Zword(options) as zword:
        table = table_from_entries(zword.entries())
        quoted = quoted_strings(table, program_strings(zword))
    if quoted:
        for address, text in quoted:
            print(f"{address}: comment quotes a text of the program: {text}", file=sys.stderr)
        sys.exit(1)
    os.makedirs(os.path.dirname(options.table), exist_ok=True)
    with open(options.table, "w", encoding="utf-8") as file:
        json.dump(table, file, indent=1, ensure_ascii=False)
        file.write("\n")
    print(f"{options.table}: {summary(table)}")


def string_rows(zword, **filters):
    offset = 0
    while offset is not None:
        page = zword.invoke("search_strings", limit=256, offset=offset, section=".data", **filters)
        yield from page["strings"]
        offset = page.get("next_offset")


def program_strings(zword):
    """Texts with a blank in them: a sentence or a message, not an identifier we may name."""
    texts = {row["text"].strip() for row in string_rows(zword, query=" ", min_length=12)}
    return {text for text in texts if len(text) >= 12 and " " in text}


def quoted_strings(table, texts):
    comments = [(record["address"], record.get("comment", "")) for record in table["functions"] + table["globals"]]
    return [(address, text) for address, comment in comments + list(table["comments"].items()) for text in texts if text in comment]


def summary(table):
    functions = table["functions"]
    parameters = sum(len(parameter_names(f["signature"])) for f in functions if "signature" in f)
    local_names = sum(len(f.get("variables", {})) + len(f.get("variable_types", {})) for f in functions)
    listing = sum(len(f.get("listing_names", {})) for f in functions)
    fields = sum(len(re.findall(r"^\s+.*;$", t["c"], flags=re.M)) for t in table["types"] if t["kind"] != "enum")
    return (f"{len(functions)} functions, {sum('signature' in f for f in functions)} signatures, {parameters} parameters, "
            f"{local_names} zword locals, {listing} listing locals, {len(table['globals'])} globals, "
            f"{len(table['types'])} types with {fields} fields")


def parameter_names(signature):
    inside = signature[signature.index("(") + 1:signature.rindex(")")]
    if inside.strip() in ("", "void"):
        return []
    names = []
    for part in inside.split(","):
        found = re.search(r"\(\s*\*\s*(\w+)\s*\)|(\w+)\s*(\[\w*\])*\s*$", part)
        names.append((found.group(1) or found.group(2)) if found else "")
    return names


def import_table(options):
    with open(options.table, encoding="utf-8") as file:
        table = json.load(file)
    failures = []

    def expect(document, what):
        if document.get("status") not in ("applied", "unchanged", "ok", "partial"):
            failures.append(f"{what}: {json.dumps(document)[:300]}")

    with Zword(options) as zword:
        zword.call("import_artifact")
        zword.entries()  # stops here if the program is not the reference build
        known = {row["address"] for row in zword.functions()}
        missing = [f["address"] for f in table["functions"] if f["address"] not in known]
        if missing:
            expect(zword.invoke("define_function", functions=[{"address": a} for a in missing]), "function starts")
        structures = [t for t in table["types"] if t["kind"] == "struct"]
        text = "\n".join([f"typedef struct {t['name']} {t['name']};" for t in structures] +
                         [t["c"] for t in ordered_types(table["types"])])
        expect(zword.invoke("define_types", c=text, replace=True, author=AUTHOR), "types")
        for f in table["functions"]:
            if "signature" in f:
                expect(zword.invoke("apply_type", address=f["address"], signature=f["signature"], author=AUTHOR), f["address"])
        for g in table["globals"]:
            if "type" in g:
                expect(zword.invoke("apply_type", **{"global": True}, address=g["address"], type=g["type"], author=AUTHOR),
                       g["address"])
        edits = []
        for f in table["functions"]:
            if "name" in f:
                edits.append({"kind": "function_name", "address": f["address"], "value": f["name"]})
            if "comment" in f:
                edits.append({"kind": "function_comment", "address": f["address"], "value": f["comment"]})
            if "listing_names" in f:
                edits.append({"kind": "note", "key": LISTING_NOTE + f["address"], "value": json.dumps(f["listing_names"])})
        for g in table["globals"]:
            if "name" in g:
                edits.append({"kind": "global_name", "address": g["address"], "value": g["name"]})
            if "comment" in g:
                edits.append({"kind": "note", "key": "global." + g["address"], "value": g["comment"]})
        edits += [{"kind": "address_comment", "address": a, "value": text} for a, text in table["comments"].items()]
        for start in range(0, len(edits), 2000):
            expect(zword.invoke("annotate", edits=edits[start:start + 2000], author=AUTHOR), "names")
        # Names of locals are checked against the pseudocode, so it must exist first.
        for f in table["functions"]:
            if "variables" in f:
                zword.call("decompile", budget_ms=120000, address=f["address"], max_bytes=1000000, max_reply_bytes=1500000)
                expect(zword.invoke("annotate", author=AUTHOR, edits=[
                    {"kind": "variable_name", "address": f["address"], "variable": variable, "value": name}
                    for variable, name in f["variables"].items()]), f["address"] + " locals")
            for variable, (name, kind) in f.get("variable_types", {}).items():
                arguments = {"name": name} if name else {}
                expect(zword.invoke("apply_type", address=f["address"], variable=variable, type=kind, author=AUTHOR,
                                    **arguments), f"{f['address']} {variable}")
        after = table_from_entries(zword.entries())
    for failure in failures:
        print(failure, file=sys.stderr)
    for part in ("types", "functions", "globals", "comments"):
        if table[part] != after[part]:
            failures.append(part)
            differing = [a for a, b in zip(table[part], after[part]) if a != b] if isinstance(table[part], list) else []
            print(f"{part}: the store differs from the table, first: {str(differing[:1])[:400]}", file=sys.stderr)
    print(f"imported {summary(after)}; {'identical to the table' if not failures else f'{len(failures)} problems'}")
    return 1 if failures else 0


def ordered_types(types):
    """A structure after the structures it contains."""
    by_name, done, result = {t["name"]: t for t in types}, set(), []

    def visit(t):
        if t["name"] in done:
            return
        done.add(t["name"])
        for word in re.findall(r"^\s*(?:struct |enum |union )?(\w+) \w+(?:\[|;)", t["c"], flags=re.M):
            if word in by_name and word != t["name"]:
                visit(by_name[word])
        result.append(t)

    for t in types:
        visit(t)
    return result


# Where a function belongs, by first address; the linker kept the parts of the program together.
AREAS = [
    (0x401000, "engine/geometry"), (0x405020, "engine/render"), (0x405BB0, "engine/platform"), (0x405C50, "engine/render"),
    (0x405D80, "engine/platform"), (0x406F80, "engine/render"), (0x407020, "engine/platform"), (0x408740, "engine/input"),
    (0x408E10, "engine/platform"), (0x4090B0, "engine/input"), (0x409180, "engine/platform"), (0x409AA0, "engine/audio"),
    (0x40AF50, "engine/platform"), (0x40B670, "engine/render"), (0x40E6F0, "game/menus"), (0x4134C0, "game/simulation"),
    (0x416BF0, "game/models"), (0x4170C0, "game/flow"), (0x417A40, "game/simulation"), (0x417B40, "game/flow"),
    (0x419FC0, "game/simulation"), (0x41A240, "game/flow"), (0x41CEE0, "game/models"), (0x420CF0, "game/resources"),
    (0x421BC0, "game/models"), (0x422360, "game/flow"),
]
# What Ghidra prints for something it has no name for.
UNNAMED = re.compile(r"\b(?:_?(?:FUN|DAT|LAB|PTR|UNK|SUB|switchD)_\w*[0-9a-f]{6}\w*|s_\w*_00[0-9a-f]{6}|param_\d+|_?local_[0-9a-f]+(?:_\d+)?|"
                     r"[A-Za-z_]{1,8}Var\d+|[A-Za-z]{0,4}(?:Stack|Ram)[XY]?_?[0-9a-f]+|(?:in|unaff|extraout)_\w+|field_?0x[0-9a-f]+)\b")


LABEL = re.compile(r"\b(?:LAB|switchD|joined_r0x)_?[0-9a-f]{8}\w*")


def readable_labels(text):
    """Jump targets are numbered from the top of the function."""
    numbers = {}
    return LABEL.sub(lambda found: f"label_{numbers.setdefault(found.group(), len(numbers) + 1)}", text)


def area(address):
    return next(name for start, name in reversed(AREAS) if start <= address)


def decompile_with_ghidra(options, table_path, work):
    """What tools/re/ListProgram.java writes for the part of the program that is not a library."""
    headless = os.path.join(options.ghidra, "support/analyzeHeadless")
    program = os.path.join(os.path.expanduser(options.import_root), options.program)
    output = os.path.join(work, "listing.json")
    log = os.path.join(work, "ghidra.log")
    if os.path.exists(output):
        os.remove(output)
    with open(log, "w", encoding="utf-8") as sink:
        if not os.path.exists(os.path.join(work, "airxonix.gpr")):
            subprocess.run([headless, work, "airxonix", "-import", program], stdout=sink, stderr=sink, check=True)
        # -readOnly: every run starts from the plain analysis, so names removed from the table do not linger.
        subprocess.run([headless, work, "airxonix", "-process", os.path.basename(program), "-noanalysis", "-readOnly",
                        "-scriptPath", os.path.dirname(os.path.abspath(__file__)), "-postScript", "ListProgram.java",
                        os.path.abspath(table_path), output, hexadecimal(ENGINE_BEGIN), hexadecimal(LIBRARY_BEGIN - 1)],
                       stdout=sink, stderr=sink, check=True)
    if not os.path.exists(output):
        sys.exit(f"symbols.py: Ghidra wrote no listing, see {log}")
    with open(output, encoding="utf-8") as file:
        return json.load(file)


def listing(options):
    with open(options.table, encoding="utf-8") as file:
        table = json.load(file)
    work = options.work or tempfile.mkdtemp(prefix="airxonix-listing-")
    os.makedirs(work, exist_ok=True)
    program = decompile_with_ghidra(options, options.table, work)
    if not options.work:
        shutil.rmtree(work)
    for problem in program["problems"]:
        print(problem, file=sys.stderr)
    for part in ("engine", "game"):
        shutil.rmtree(os.path.join(options.out, part), ignore_errors=True)
    records = {f["address"]: f for f in table["functions"]}
    index, left = collections.defaultdict(list), collections.Counter()
    for address, function in program["functions"].items():
        folder, record = area(int(address, 16)), records.get(address, {})
        if int(address, 16) == REGISTRATION_CHECK:
            code = function["c"]
            function["c"] = code[:code.index("{")].strip() + "\n{\n  // Registration of the program: recognised, not listed.\n}\n"
        function["c"] = readable_labels(function["c"])
        os.makedirs(os.path.join(options.out, folder), exist_ok=True)
        unnamed = sorted(set(UNNAMED.findall(function["c"])), key=natural)
        left[folder] += len(unnamed)
        head = f"// {address} {function['name']}\n"
        head += "".join(f"// {line}\n" for line in wrap(record.get("comment", "")))
        if unnamed:
            head += "".join(f"// {line}\n" for line in wrap("Without a name: " + ", ".join(unnamed)))
        with open(os.path.join(options.out, folder, function["name"] + ".c"), "w", encoding="utf-8") as file:
            file.write(head + function["c"].strip("\n") + "\n")
        index[folder].append(f"{address}  {function['name']}" + (f"  ({len(unnamed)} without a name)" if unnamed else "") +
                             (f"\n    {record['comment']}" if record.get("comment") else ""))
    with open(os.path.join(options.out, "types.h"), "w", encoding="utf-8") as file:
        file.write("\n\n".join(t["c"] for t in ordered_types(table["types"])) + "\n")
    with open(os.path.join(options.out, "globals.txt"), "w", encoding="utf-8") as file:
        for g in table["globals"]:
            file.write(f"{g['address']}  {g.get('name', '?')}  {g.get('type', '')}" +
                       (f"\n    {g['comment']}" if g.get("comment") else "") + "\n")
    total = sum(len(rows) for rows in index.values())
    result = f"{total} functions, {sum(left.values())} variables without a name"
    with open(os.path.join(options.out, "index.txt"), "w", encoding="utf-8") as file:
        file.write("AirXonix 1.37 (Milka English), decompiled by Ghidra with the names from zword. Private: derived from the "
                   f"game's code, never publish.\n{result}. Types: types.h, variables: globals.txt.\n")
        for folder in sorted(index):
            file.write(f"\n== {folder}: {len(index[folder])} functions\n" + "\n".join(index[folder]) + "\n")
    print(f"{options.out}: {result}")
    return 1 if program["problems"] else 0


def wrap(text, width=116):
    return textwrap.wrap(text, width)


def check(options):
    """Read the store, not the table: what is in the program and has no name of ours?"""
    with Zword(options) as zword:
        rows = zword.functions()
        table = table_from_entries(zword.entries())
        references = data_references(zword, rows)
        locals_left = unnamed_locals(zword, rows)
        texts = [(int(row["address"], 16), len(row["text"]) + 1) for row in string_rows(zword, min_length=2)]
    functions = {f["address"]: f for f in table["functions"]}
    findings = collections.defaultdict(list)
    for row in rows:
        address = int(row["address"], 16)
        name = functions.get(row["address"], {}).get("name")
        where = "library function" if address >= LIBRARY_BEGIN else "function"
        if not name:
            findings[f"{where} without a name"].append(row["address"])
        elif GENERATED.match(name):
            findings[f"{where} with a generated name"].append(f"{row['address']} {name}")
        if address >= LIBRARY_BEGIN:
            continue
        style = PASCAL if address < GAME_BEGIN else SNAKE
        if name and not GENERATED.match(name) and not style.match(name):
            findings["function name against the convention"].append(f"{row['address']} {name}")
        record = functions.get(row["address"], {})
        if "signature" not in record:
            findings["function without a signature"].append(row["address"])
        else:
            for parameter in parameter_names(record["signature"]):
                if not SNAKE.match(parameter) or GENERATED.match(parameter):
                    findings["parameter name against the convention"].append(f"{row['address']} {parameter}")
        if "comment" not in record:
            findings["function without a comment"].append(row["address"])
        for names in (record.get("variables", {}), record.get("listing_names", {})):
            for variable, given in names.items():
                if not SNAKE.match(given) or GENERATED.match(given):
                    findings["local name against the convention"].append(f"{row['address']} {variable} {given}")
    covered = []
    for g in table["globals"]:
        start = int(g["address"], 16)
        if "name" in g:
            covered.append((start, start + g.get("size", 1)))
            if start < DATA_END and not SNAKE.match(g["name"]) or GENERATED.match(g["name"]):
                findings["global name against the convention"].append(f"{g['address']} {g['name']}")
        else:
            findings["global with a type but no name"].append(g["address"])
    # A literal text of the program is shown as such in the pseudocode and needs no name.
    literals = {address for address in references if any(start <= address < start + size for start, size in texts)}
    covered.sort()
    starts = [start for start, _ in covered]
    ends = list(itertools.accumulate((end for _, end in covered), max))  # some names lie inside a larger variable
    for address in sorted(references.keys() - literals):
        position = bisect.bisect_right(starts, address) - 1
        if position < 0 or address >= ends[position]:
            findings["global without a name"].append(f"{hexadecimal(address)} used at {hexadecimal(references[address])}")
    for t in table["types"]:
        if not PASCAL.match(t["name"]):
            findings["type name against the convention"].append(t["name"])
        # The methods of DirectX objects keep the names Microsoft gave them.
        style = PASCAL if t["name"].endswith("Methods") else SNAKE
        fields = re.findall(r"^\s+[^{}]*?\b(\w+)(?:\[\w+\])*;$", t["c"], flags=re.M)
        fields += re.findall(r"^\s+[^{}]*?\(\s*\*\s*(\w+)\s*\)\(.*;$", t["c"], flags=re.M)
        for field in fields:
            if not style.match(field) or GENERATED.match(field):
                findings["field name against the convention"].append(f"{t['name']}.{field}")
    skipped = len(locals_left.pop(REGISTRATION_CHECK, []))
    for address, left in sorted(locals_left.items()):
        findings["local without a name"].append(f"{hexadecimal(address)} {' '.join(left)}")
    print(summary(table))
    print(f"{len(rows)} functions in the program, {sum(int(r['address'], 16) < LIBRARY_BEGIN for r in rows)} of them engine and "
          f"game; {len(references)} data addresses used by engine and game, {len(literals)} of them literal texts")
    print(f"{skipped} locals of the registration check are left alone on purpose")
    for title in sorted(findings):
        shown = findings[title] if options.all else findings[title][:5]
        print(f"{len(findings[title]):5}  {title}: {', '.join(shown)}{' ...' if len(shown) < len(findings[title]) else ''}")
    serious = [title for title in findings if not title.startswith("library")]
    print("nothing left to name in engine and game" if not serious else f"{len(serious)} kinds of findings in engine and game")
    return 1 if serious else 0


def unnamed_locals(zword, rows):
    """Locals that zword still numbers itself (v1, v2 ...)."""
    left = {}
    for row in rows:
        if int(row["address"], 16) < LIBRARY_BEGIN:
            page = zword.call("decompile", budget_ms=120000, address=row["address"], max_bytes=1000000, max_reply_bytes=1500000)
            names = sorted(set(re.findall(r"\bv\d+\b", page["pseudocode"])), key=natural)
            if names:
                left[int(row["address"], 16)] = names
    return left


def data_references(zword, rows):
    """Address of a variable -> an instruction of the engine or the game that uses it."""
    found = {}
    for row in rows:
        address, end = int(row["address"], 16), int(row["end"], 16)
        if address >= LIBRARY_BEGIN:
            continue
        while address is not None and address < end:
            page = zword.call("instructions_at", address=hexadecimal(address), count=64)
            for line in page.get("instructions", []):
                at = int(line["address"], 16)
                if at >= end:
                    break
                if re.match(r"cmp \w+,[0-9A-F]+h$", line["instruction"]):
                    continue  # the end of an array as the limit of a loop
                for number in re.findall(r"\b0?([0-9A-Fa-f]{6})h\b", line["instruction"]):
                    if DATA_BEGIN <= int(number, 16) < DATA_END and int(number, 16) not in BEFORE_AN_ARRAY:
                        found.setdefault(int(number, 16), at)
            following = page.get("next_address")
            address = int(following, 16) if following else None
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["export", "import", "check", "listing"])
    parser.add_argument("--table", default=TABLE)
    parser.add_argument("--server", default="zword-mcp")
    parser.add_argument("--store", default="~/zword/store")
    parser.add_argument("--import-root", default="~/zword/samples")
    parser.add_argument("--program", default="airxonix/program-milka-eng.exe", help="path below the import root")
    parser.add_argument("--ghidra", default="/opt/ghidra", help="Ghidra installation, for listing")
    parser.add_argument("--work", help="folder that keeps the Ghidra project between runs of listing")
    parser.add_argument("--out", default=os.path.join(ROOT, ".local/re/readable"))
    parser.add_argument("--all", action="store_true", help="check: print every finding")
    options = parser.parse_args()
    return {"export": export, "import": import_table, "check": check, "listing": listing}[options.command](options)


if __name__ == "__main__":
    sys.exit(main())
