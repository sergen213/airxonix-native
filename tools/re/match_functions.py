#!/usr/bin/env python3
"""Match the functions of two 32-bit x86 PE files by normalised machine code.

    match_functions.py A.dll B.exe [options]

Every function of A is compared with every function of B.  Before the comparison
the parts of an instruction that depend on where the linker put things are
removed: branch targets and every operand that is an address inside the image.
Four measurements are then made for a pair:

  exact   the masked machine code is byte for byte the same
  dice    overlap of the instruction n-grams (order-insensitive, 0..1)
  seq     length of the longest common instruction sequence (ordered, 0..1)
  const   overlap of the float constants and strings the code refers to

The score is 1.0 for exact pairs, otherwise the mean of dice and seq.  Ties, which
are common among tiny functions, are settled by the call graph: once two callers
are matched, the calls at the same place in both must reach matching functions.  What
is still open is settled by link order: linkers keep the functions of an object file
together, so an unmatched function between two matched neighbours is compared with
the unmatched functions between their partners (grade "positional").

Needs: pefile, capstone.  Contains no data from any particular program.

Function starts come from --funcs-a/--funcs-b (text lines "HEXADDR ..."; the third
column, if present, is a name) plus exports, the entry point and call targets.
Without those files only the latter are used.

Library code is told apart from program code by
  --region-a NAME=START-END / --region-b ...   hexadecimal address ranges
  --library FILE.exe  (repeatable)             a function that is also present, byte
                                               for byte, in this unrelated program

--static-dll NAME treats calls to that imported DLL as ordinary calls, for comparing a
program that has a component in a DLL with one that has it linked in.
--pair A=B records a pair established by reading the code (grade "by-hand"); its score
is still computed.
"""
import argparse
import bisect
import collections
import hashlib
import json
import struct
import sys
from difflib import SequenceMatcher

import capstone
import pefile
from capstone import x86

NGRAM = 3


class Image:
    def __init__(self, path, static_dlls=()):
        pe = pefile.PE(path, fast_load=True)
        pe.parse_data_directories(directories=[
            pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXPORT"],
            pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
        self.path = path
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.end = self.base + pe.OPTIONAL_HEADER.SizeOfImage
        self.entry = self.base + pe.OPTIONAL_HEADER.AddressOfEntryPoint
        self.mem = pe.get_memory_mapped_image()
        self.code = []
        self.writable = []
        self.file_backed = []
        for s in pe.sections:
            lo = self.base + s.VirtualAddress
            if s.Characteristics & 0x20000000:
                self.code.append((lo, lo + s.Misc_VirtualSize))
            if s.Characteristics & 0x80000000:
                self.writable.append((lo, lo + max(s.Misc_VirtualSize, s.SizeOfRawData)))
            self.file_backed.append((lo, lo + min(s.SizeOfRawData, s.Misc_VirtualSize)))
        self.first = min(lo for lo, _ in self.file_backed)
        self.exports = {}
        for e in getattr(getattr(pe, "DIRECTORY_ENTRY_EXPORT", None), "symbols", []):
            if e.name:
                self.exports[self.base + e.address] = e.name.decode()
        self.imports = {}
        for dll in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
            for i in dll.imports:
                name = i.name.decode() if i.name else "#%d" % i.ordinal
                self.imports[i.address] = dll.dll.decode().lower() + "!" + name
        self.static_calls = {a for a, n in self.imports.items() if n.split("!")[0] in static_dlls}

    @staticmethod
    def inside(ranges, a):
        return any(lo <= a < hi for lo, hi in ranges)

    def in_code(self, a):
        return self.inside(self.code, a)

    def is_address(self, v):
        return self.first <= v < self.end

    def bytes(self, a, n):
        return self.mem[a - self.base:a - self.base + n]

    def u32(self, a):
        b = self.bytes(a, 4)
        return struct.unpack("<I", b)[0] if len(b) == 4 else 0


class Function:
    __slots__ = ("addr", "name", "size", "insns", "digest", "tokens", "grams", "ngrams",
                 "calls", "refs", "consts", "region")


def disassembler():
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    return md


def walk(img, md, start, limit):
    """Recursive descent from start, never crossing limit.  Returns {address: insn}."""
    seen, todo = {}, [start]
    while todo:
        a = todo.pop()
        while start <= a < limit and a not in seen:
            insn = next(md.disasm(img.bytes(a, 16), a, 1), None)
            if insn is None:
                break
            seen[a] = insn
            a += insn.size
            groups = insn.groups
            if x86.X86_GRP_RET in groups or insn.id == x86.X86_INS_INT3:
                break
            if x86.X86_GRP_JUMP in groups:
                op = insn.operands[0]
                if op.type == x86.X86_OP_IMM:
                    todo.append(op.imm & 0xffffffff)
                elif op.type == x86.X86_OP_MEM and op.mem.index and op.mem.scale == 4:
                    table = op.mem.disp & 0xffffffff
                    while img.is_address(table) and start <= img.u32(table) < limit:
                        todo.append(img.u32(table))
                        table += 4
                if insn.id == x86.X86_INS_JMP:
                    break
    return seen


def constant(img, insn, addr):
    """Content behind an address operand if it is a float constant or a string."""
    if img.inside(img.writable, addr) and insn.id in (x86.X86_INS_FLD, x86.X86_INS_FMUL):
        return None
    if not img.inside(img.file_backed, addr):
        return None
    if insn.mnemonic.startswith("f") and insn.operands and insn.operands[0].type == x86.X86_OP_MEM:
        raw = img.bytes(addr, insn.operands[0].size)
        if len(raw) in (4, 8):
            return "f%r" % struct.unpack("<f" if len(raw) == 4 else "<d", raw)[0]
        return None
    if insn.id in (x86.X86_INS_PUSH, x86.X86_INS_MOV):
        raw = bytes(img.bytes(addr, 64)).split(b"\0")[0]
        if len(raw) >= 5 and all(32 <= c < 127 or c in (9, 10, 13) for c in raw):
            return "s" + hashlib.sha1(raw).hexdigest()[:12]
    return None


def analyse(img, md, start, limit, name):
    seen = walk(img, md, start, limit)
    if not seen:
        return None
    f = Function()
    f.addr, f.name, f.region = start, name, None
    f.insns = [seen[a] for a in sorted(seen)]
    f.size = sum(i.size for i in f.insns)
    masked, f.tokens, f.calls, f.refs, f.consts = hashlib.sha256(), [], {}, {}, set()
    for n, insn in enumerate(f.insns):
        raw = bytearray(insn.bytes)
        shape = [insn.mnemonic]
        branch = x86.X86_GRP_JUMP in insn.groups or x86.X86_GRP_CALL in insn.groups
        for op in insn.operands:
            if op.type == x86.X86_OP_REG:
                shape.append("r%d" % op.size)
            elif op.type == x86.X86_OP_IMM:
                v = op.imm & 0xffffffff
                if branch:
                    shape.append("rel")
                    at, width = insn.imm_offset, insn.imm_size
                    raw[at:at + width] = bytes(width)
                    if x86.X86_GRP_CALL in insn.groups:
                        f.calls[n] = v
                elif insn.imm_size == 4 and img.is_address(v):
                    shape.append("addr")
                    raw[insn.imm_offset:insn.imm_offset + 4] = bytes(4)
                    f.refs.setdefault(n, []).append(v)
                    c = constant(img, insn, v)
                    if c:
                        f.consts.add(c)
                else:
                    shape.append("#%x" % v)
            elif op.type == x86.X86_OP_MEM:
                d = op.mem.disp & 0xffffffff
                part = "m%d" % op.size + ("b" if op.mem.base else "") + ("i" if op.mem.index else "")
                if insn.disp_size == 4 and img.is_address(d):
                    raw[insn.disp_offset:insn.disp_offset + 4] = bytes(4)
                    if d in img.static_calls and x86.X86_GRP_CALL in insn.groups:
                        part = "rel"
                    elif d in img.imports:
                        part += ":" + img.imports[d]
                    else:
                        part += ":addr"
                        f.refs.setdefault(n, []).append(d)
                        c = constant(img, insn, d)
                        if c:
                            f.consts.add(c)
                elif op.mem.base not in (x86.X86_REG_ESP, x86.X86_REG_EBP):
                    part += ":%x" % d
                shape.append(part)
        # A short and a long form of the same branch only reflect code distance.
        masked.update(insn.mnemonic.encode() if branch and insn.operands[0].type == x86.X86_OP_IMM
                      else bytes(raw))
        f.tokens.append(" ".join(shape))
    f.digest = masked.hexdigest()[:16]
    grams = collections.Counter(tuple(f.tokens[i:i + NGRAM])
                                for i in range(max(1, len(f.tokens) - NGRAM + 1)))
    f.grams, f.ngrams = grams, sum(grams.values())
    return f


def load(path, listing, regions, static_dlls=()):
    img, md = Image(path, static_dlls), disassembler()
    names = {a: n for a, n in img.exports.items() if img.in_code(a)}
    if img.in_code(img.entry):
        names.setdefault(img.entry, "entry")
    if listing:
        with open(listing, encoding="utf-8", errors="replace") as fh:
            for line in fh:
                p = line.split()
                if p:
                    a = int(p[0], 16)
                    if img.in_code(a):
                        names.setdefault(a, p[2] if len(p) > 2 else "")
    # Call targets found on the way can add functions the listing did not have.
    while True:
        starts = sorted(names)
        ends = {a: b for a, b in zip(starts, starts[1:] + [max(hi for _, hi in img.code)])}
        funcs = {}
        for a in starts:
            f = analyse(img, md, a, ends[a], names[a] or "sub_%08x" % a)
            if f:
                funcs[a] = f
        covered = sorted((i.address, i.address + i.size) for f in funcs.values() for i in f.insns)
        lows = [c[0] for c in covered]

        def free(t):
            k = bisect.bisect_right(lows, t) - 1
            return img.in_code(t) and (k < 0 or covered[k][1] <= t)
        new = {t for f in funcs.values() for t in f.calls.values() if free(t)}
        # Code reached only through a pointer (window procedures, callbacks).
        for f in funcs.values():
            for i in f.insns:
                if i.id in (x86.X86_INS_PUSH, x86.X86_INS_MOV) and i.imm_size == 4:
                    t = i.operands[-1].imm & 0xffffffff if i.operands[-1].type == x86.X86_OP_IMM else 0
                    if free(t) and t % 16 == 0 and bytes(img.bytes(t - 1, 1)) in (b"\x90", b"\xcc", b"\xc3"):
                        new.add(t)
        if not new:
            break
        for t in new:
            names[t] = ""
    for f in funcs.values():
        f.region = next((n for n, lo, hi in regions if lo <= f.addr < hi), "program")
    return img, funcs


def dice(a, b):
    if len(a.grams) > len(b.grams):
        a, b = b, a
    common = sum(min(c, b.grams.get(g, 0)) for g, c in a.grams.items())
    return 2.0 * common / (a.ngrams + b.ngrams)


def aligned(a, b):
    return SequenceMatcher(None, a.tokens, b.tokens, autojunk=False).get_matching_blocks()


def match(fa, fb, keep, floor):
    """Best candidates of every function: {addr_a: [(score, dice, seq, exact, addr_b)]}."""
    index, digests = collections.defaultdict(set), collections.defaultdict(list)
    for f in fb.values():
        digests[f.digest].append(f.addr)
        for g in f.grams:
            index[g].add(f.addr)
    blocks, cands = {}, {}
    for f in fa.values():
        same = set(digests.get(f.digest, ()))
        hits = collections.Counter()
        for g in f.grams:
            if len(index[g]) < 200 or len(f.grams) < 10:
                hits.update(index[g])
        rough = sorted(((dice(f, fb[b]), b) for b, _ in hits.most_common(60)), reverse=True)
        rows = [(1.0, 1.0, 1.0, True, b) for b in same]
        for d, b in rough[:keep]:
            if b in same or d < floor:
                continue
            rows.append(pair_score(fa, fb, blocks, f.addr, b))
        cands[f.addr] = sorted(rows, key=lambda r: (-r[0], r[4]))
    return cands, blocks


def pair_score(fa, fb, blocks, a, b):
    d = dice(fa[a], fb[b])
    bl = blocks[a, b] = aligned(fa[a], fb[b])
    s = 2.0 * sum(x.size for x in bl) / (len(fa[a].tokens) + len(fb[b].tokens))
    return ((d + s) / 2, d, s, False, b)


def link_order(fa, fb, cands):
    """Expected index in B of every function of A, from unambiguous exact pairs."""
    ib = {b: i for i, b in enumerate(sorted(fb))}
    anchors = [(i, ib[cands[a][0][4]]) for i, a in enumerate(sorted(fa))
               if len(fa[a].tokens) >= 12 and cands[a] and cands[a][0][3]
               and (len(cands[a]) == 1 or not cands[a][1][3])]
    at = [x[0] for x in anchors]

    def distance(a_index, b):
        if not anchors:
            return 0
        k = max(0, bisect.bisect_right(at, a_index) - 1)
        near = min(anchors[k:k + 2], key=lambda x: abs(x[0] - a_index))
        return abs(near[1] + a_index - near[0] - ib[b])
    return distance


def fill_gaps(fa, fb, result, blocks, minimum):
    """Compare what is left between two matched neighbours.  Returns the pairs added."""
    order_a, order_b = sorted(fa), sorted(fb)
    ib = {b: i for i, b in enumerate(order_b)}
    taken, added = {r[4] for r in result.values()}, {}
    sure = [(i, ib[result[a][4]]) for i, a in enumerate(order_a)
            if a in result and result[a][0] >= 0.75 and len(fa[a].tokens) >= 8]
    for (a0, b0), (a1, b1) in zip(sure, sure[1:]):
        if not 0 < b1 - b0 < 40:
            continue
        rows = []
        for a in order_a[a0 + 1:a1]:
            if a in result:
                continue
            for b in order_b[b0 + 1:b1]:
                if b not in taken:
                    rows.append((pair_score(fa, fb, blocks, a, b), a))
        rows.sort(key=lambda r: (-r[0][0], r[1]))
        for r, a in rows:
            if r[0] >= minimum and a not in added and r[4] not in taken:
                added[a] = r
                taken.add(r[4])
    return added


def assign(fa, fb, cands, blocks, minimum, given):
    """One-to-one assignment.  Repeats until call-graph votes stop changing it."""
    votes = collections.Counter()
    fixed = {a: pair_score(fa, fb, blocks, a, b) for a, b in given.items()}
    result = {}
    distance = link_order(fa, fb, cands)
    index_a = {a: i for i, a in enumerate(sorted(fa))}
    for _ in range(12):
        order = []
        for a, rows in cands.items():
            for r in rows:
                v = votes[a, r[4]]
                # Position keeps equal functions in link order when nothing else decides.
                order.append((-(r[0] + min(v, 4) * 0.05), -len(fa[a].tokens),
                              distance(index_a[a], r[4]), a, r))
        order.sort(key=lambda o: o[:4])
        new, used = dict(fixed), {r[4] for r in fixed.values()}
        for _, _, _, a, r in order:
            if a in new or r[4] in used:
                continue
            if r[0] < (minimum / 2 if votes[a, r[4]] else minimum):
                continue
            new[a] = r
            used.add(r[4])
        votes = collections.Counter()
        for a, r in new.items():
            b = r[4]
            bl = blocks.get((a, b))
            if bl is None:
                bl = blocks[a, b] = aligned(fa[a], fb[b])
            for x in bl:
                for k in range(x.size):
                    ca, cb = fa[a].calls.get(x.a + k), fb[b].calls.get(x.b + k)
                    if ca in fa and cb in fb:
                        votes[ca, cb] += 1
                        if all(q[4] != cb for q in cands[ca]):
                            cands[ca].append(pair_score(fa, fb, blocks, ca, cb))
        if {a: r[4] for a, r in new.items()} == {a: r[4] for a, r in result.items()}:
            break
        result = new
    return result, votes


def ranges(items):
    out = []
    for it in items or []:
        n, _, r = it.partition("=")
        lo, _, hi = r.partition("-")
        out.append((n, int(lo, 16), int(hi, 16)))
    return out


def verdict(score, exact, votes, length, margin):
    if exact:
        return "exact" if length >= 8 or votes or margin > 0 else "exact-tiny"
    if score >= 0.90:
        return "near-identical"
    if score >= 0.70:
        return "strong"
    if score >= 0.50 and (votes or margin >= 0.1):
        return "probable"
    return "weak"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--funcs-a")
    ap.add_argument("--funcs-b")
    ap.add_argument("--region-a", action="append")
    ap.add_argument("--region-b", action="append")
    ap.add_argument("--library", action="append", default=[])
    ap.add_argument("--static-dll", action="append", default=[])
    ap.add_argument("--pair", action="append", default=[], metavar="A=B")
    ap.add_argument("--tsv", help="write the full table here (default: standard output)")
    ap.add_argument("--json", help="write [{name, a, b, score, kind}] here")
    ap.add_argument("--globals", help="write the table of matching data addresses here")
    ap.add_argument("--min-score", type=float, default=0.45)
    ap.add_argument("--keep", type=int, default=6, help="candidates examined in detail per function")
    opt = ap.parse_args()

    static = [d.lower() for d in opt.static_dll]
    ia, fa = load(opt.a, opt.funcs_a, ranges(opt.region_a), static)
    ib, fb = load(opt.b, opt.funcs_b, ranges(opt.region_b), static)
    given = {int(a, 16): int(b, 16) for a, b in (p.split("=") for p in opt.pair)}
    library = set()
    for p in opt.library:
        library |= {f.digest for f in load(p, None, [])[1].values() if len(f.tokens) >= 8}

    cands, blocks = match(fa, fb, opt.keep, 0.2)
    result, votes = assign(fa, fb, cands, blocks, opt.min_score, given)
    positional = fill_gaps(fa, fb, result, blocks, 0.3)
    result.update(positional)

    rows, summary = [], collections.Counter()
    for a in sorted(fa):
        f = fa[a]
        kind = f.region
        if kind == "program" and f.digest in library:
            kind = "library"
        r = result.get(a)
        if r is None:
            rows.append((a, f.name, f.size, kind, "", "", "", "", "none", "", "", "", ""))
            summary[kind, "none"] += 1
            continue
        g = fb[r[4]]
        other = max((q[0] for q in cands[a] if q[4] != r[4]), default=0.0)
        v = votes[a, r[4]]
        grade = verdict(r[0], r[3], v, len(f.tokens), r[0] - other)
        if a in positional and r[0] < 0.7:
            grade = "positional"
        if a in given:
            grade = "by-hand"
        ca, cb = f.consts, g.consts
        shared = "%d/%d" % (len(ca & cb), max(len(ca), len(cb)))
        rows.append((a, f.name, f.size, kind, g.addr, g.name, g.size, g.region, grade,
                     round(r[0], 4), v, shared, round(r[0] - other, 4)))
        summary[kind, grade] += 1

    head = "a_addr a_name a_size a_kind b_addr b_name b_size b_kind grade score call_votes consts margin".split()
    out = open(opt.tsv, "w") if opt.tsv else sys.stdout
    print("\t".join(head), file=out)
    for r in rows:
        print("\t".join("%08x" % c if i in (0, 4) and c != "" else str(c) for i, c in enumerate(r)), file=out)
    if opt.tsv:
        out.close()

    if opt.json:
        with open(opt.json, "w") as fh:
            json.dump([{"name": r[1], "a": "0x%08x" % r[0], "b": "0x%08x" % r[4], "score": r[9],
                        "kind": r[3], "grade": r[8]} for r in rows if r[4] != ""], fh, indent=1)
            fh.write("\n")

    if opt.globals:
        pairs = collections.defaultdict(collections.Counter)
        for a, r in result.items():
            if r[0] < 0.7:
                continue
            for x in blocks.get((a, r[4])) or aligned(fa[a], fb[r[4]]):
                for k in range(x.size):
                    for p, q in zip(fa[a].refs.get(x.a + k, ()), fb[r[4]].refs.get(x.b + k, ())):
                        if not ia.in_code(p) and not ib.in_code(q):
                            pairs[p][q] += 1
        with open(opt.globals, "w") as fh:
            print("a_addr\tb_addr\tagree\ttotal", file=fh)
            for p in sorted(pairs):
                q, n = pairs[p].most_common(1)[0]
                print("%08x\t%08x\t%d\t%d" % (p, q, n, sum(pairs[p].values())), file=fh)

    grades = ["exact", "exact-tiny", "near-identical", "strong", "probable", "positional", "by-hand",
              "weak", "none"]
    print("%-10s" % "kind" + "".join("%16s" % g for g in grades) + "%8s" % "total", file=sys.stderr)
    for k in sorted({k for k, _ in summary}):
        n = [summary[k, g] for g in grades]
        print("%-10s" % k + "".join("%16d" % c for c in n) + "%8d" % sum(n), file=sys.stderr)


if __name__ == "__main__":
    main()
