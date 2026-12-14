#!/usr/bin/env python3
"""Turn a generated data header into a data pack: the header's tables as a .BIN beside the EBOOT, and a stub header
with no data in it (docs/DATA_FREE_EBOOT.md).

The generators write C headers (typedefs, #defines, and `static const T name[...] = {...};` tables built from the
player's ISO). This reads one, lays its tables out as the PSP's compiler would (MIPS, 32-bit pointers, natural
alignment; types from every header in the folder), and writes:

  <out>/DP_<NAME>.BIN   'DPK1', u32 symbols, u32 relocations, u32 data bytes, u32 offsets[symbols], u32
                        relocations[...] (the data's 32-bit words that hold an offset into the data: the loader adds
                        the data's address), then the data (16-aligned)
  <stub>/<name>.h       the header without its tables: its typedefs and #defines, and each table as a pointer the
                        loader sets (`extern const T *dp_name; #define name dp_name`), with DP_COUNT_name its length
  <stub>/dp_<name>.c    the pointers, a table of their addresses, and dp_load_<name>(), which reads the pack (dpack.c)
                        and sets them

Nothing here is the game's data: it's the shape of our own tables. The installer runs the generators and this with
the player's ISO and Python alone.

    python tools/header2bin.py build/testroom/generated/unlock_runtime.h --types build/testroom/generated \
        --out build/testroom --stub build/testroom/generated_stub
"""
import argparse
import re
import struct
from pathlib import Path

ATTR = r"__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)"
BASE = {"char": (1, "b"), "signed char": (1, "b"), "unsigned char": (1, "B"), "short": (2, "h"),
        "signed short": (2, "h"), "unsigned short": (2, "H"), "int": (4, "i"), "signed int": (4, "i"),
        "unsigned int": (4, "I"), "unsigned": (4, "I"), "long": (4, "i"), "unsigned long": (4, "I"),
        "float": (4, "f"), "double": (8, "d"), "signed": (4, "i"), "unsigned short int": (2, "H"),
        "short int": (2, "h"), "long int": (4, "i"), "unsigned long int": (4, "I"), "_Bool": (1, "B")}


class T:
    """A C type: kind 'base' (fmt), 'ptr' (to), 'struct' (fields: [(name, type, offset)]), 'array' (elem, n)."""

    def __init__(self, kind, size, align, **kw):
        self.kind, self.size, self.align = kind, size, align
        self.__dict__.update(kw)


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", " ", text)


class Types:
    def __init__(self):
        self.named, self.consts, self.waiting = {}, {}, []
        self.text, self.order, self.define_text = {}, [], {}   # for the verify prelude: each typedef's source, in order

    def resolve(self):
        """The structs whose fields' types are known now, until none more resolve."""
        progress = True
        while progress and self.waiting:
            progress, left = False, []
            for name, body in self.waiting:
                try:
                    self.named[name] = self.struct(body)
                    self.text[name] = "typedef struct {%s} %s;" % (body, name)
                    self.order.append(name)
                    progress = True
                except (KeyError, NameError, SyntaxError, TypeError):
                    left.append((name, body))
            self.waiting = left

    def base(self, spec):
        words = [w for w in spec.split() if w not in ("const", "volatile", "static", "struct", "enum")]
        name = " ".join(words)
        if name in BASE:
            n, fmt = BASE[name]
            return T("base", n, n, fmt=fmt)
        if name in self.named:
            return self.named[name]
        raise KeyError(f"type {spec!r}")

    sizeof = None   # Pack sets it: sizeof(table) / sizeof(Type)

    def value(self, expr):
        expr = expr.strip()
        if "sizeof" in expr:
            def size(m):
                name = m.group(1).strip()
                if self.sizeof and name in self.sizeof:
                    return str(self.sizeof[name])
                return str(self.base(name).size)
            expr = re.sub(r"sizeof\s*\(\s*([^()]+?)\s*\)", size, expr)
        e = re.sub(r"\b([0-9]+(?:\.[0-9]*)?(?:[eE][-+]?[0-9]+)?)[fFuUlL]+\b", r"\1", expr)
        e = re.sub(r"\b(0[xX][0-9a-fA-F]+)[uUlL]+\b", r"\1", e)
        e = re.sub(r"\(\s*(?:unsigned|signed|int|short|char|float|long|const|\s)+\)", "", e)   # casts to numbers
        e = e.replace("&&", " and ").replace("||", " or ")
        tern = re.match(r"^\s*\(?(.+?)\?(.+?):(.+?)\)?\s*$", e)
        if tern:   # a ? b : c
            e = f"(({tern.group(2)}) if ({tern.group(1)}) else ({tern.group(3)}))"
        e = re.sub(r"(?<![<>=!])!(?!=)", " not ", e)
        return eval(e, {"__builtins__": {}}, self.consts)

    def declarators(self, decl):
        """'const char *key, *motion' / 'float m[3][3]' -> (spec, [(name, ptr depth, dims)])."""
        decl = re.sub(ATTR, " ", decl).strip()
        m = re.match(r"((?:(?:const|volatile|unsigned|signed|struct|enum)\s+)*[A-Za-z_]\w*(?:\s+(?:int|char|short|long))?)\s*(.*)$", decl, re.S)
        spec, rest = m.group(1), m.group(2)
        out = []
        for part in split_top(rest, ","):
            part = part.strip()
            if not part:
                continue
            pa = re.match(r"\(\s*\*+\s*(?:const\s+)?([A-Za-z_]\w*)\s*\)\s*\[", part)
            if pa:   # (*name)[N]: one pointer to arrays
                out.append((pa.group(1), 1, []))
                continue
            depth = part.count("*")
            part = part.replace("*", " ").replace("const", " ").strip()
            nm = re.match(r"\(?\s*([A-Za-z_]\w*)\s*\)?(.*)$", part, re.S)
            dims = [d for d in re.findall(r"\[([^\]]*)\]", nm.group(2))]
            out.append((nm.group(1), depth, dims))
        return spec, out

    def make(self, spec, depth, dims):
        t = self.base(spec) if depth == 0 else T("ptr", 4, 4, to=None)
        for d in reversed(dims):
            n = self.value(d) if d.strip() else None
            t = T("array", (t.size * n) if n is not None else 0, t.align, elem=t, n=n)
        return t

    def struct(self, body):
        fields, off, align = [], 0, 1
        for decl in split_top(body, ";"):
            if not decl.strip():
                continue
            spec, decls = self.declarators(decl)
            for name, depth, dims in decls:
                t = self.make(spec, depth, dims)
                off = (off + t.align - 1) // t.align * t.align
                fields.append((name, t, off))
                off += t.size
                align = max(align, t.align)
        return T("struct", (off + align - 1) // align * align, align, fields=fields)

    def scan(self, text):
        text = strip_comments(text)
        for m in re.finditer(r"#define\s+(\w+)\s+([^\n]+)", text):
            try:
                self.consts[m.group(1)] = self.value(m.group(2))
                self.define_text.setdefault(m.group(1), m.group(0))
            except Exception:
                pass
        for m in re.finditer(r"typedef\s+enum\s*\w*\s*\{(.*?)\}\s*(\w+)\s*;", text, re.S):
            v = -1
            for item in split_top(m.group(1), ","):
                if not item.strip():
                    continue
                if "=" in item:
                    k, e = item.split("=", 1)
                    v = self.value(e)
                else:
                    k, v = item, v + 1
                self.consts[k.strip()] = v
            self.named[m.group(2)] = T("base", 4, 4, fmt="i")
            self.text[m.group(2)] = m.group(0)
            self.order.append(m.group(2))
        self.waiting += [(m.group(2), m.group(1)) for m in re.finditer(r"typedef\s+struct\s*\w*\s*\{(.*?)\}\s*(\w+)\s*;", text, re.S)]
        self.resolve()
        for m in re.finditer(r"typedef\s+([^{};()]+?)\s+(\w+)\s*;", text):
            if m.group(1).split()[0] not in ("struct", "enum"):
                try:
                    self.named[m.group(2)] = self.base(m.group(1))
                except KeyError:
                    pass


def split_top(text, sep):
    out, depth, cur, quote = [], 0, [], False
    i = 0
    while i < len(text):
        c = text[i]
        if quote:
            cur.append(c)
            if c == "\\":
                cur.append(text[i + 1])
                i += 1
            elif c == '"':
                quote = False
        elif c == '"':
            quote = True
            cur.append(c)
        elif c in "{([":
            depth += 1
            cur.append(c)
        elif c in "})]":
            depth -= 1
            cur.append(c)
        elif c == sep and depth == 0:
            out.append("".join(cur))
            cur = []
        else:
            cur.append(c)
        i += 1
    out.append("".join(cur))
    return out


def c_string(lit):
    """The bytes of one or more adjacent C string literals."""
    out = bytearray()
    for body in re.findall(r'"((?:\\.|[^"\\])*)"', lit, re.S):
        i = 0
        while i < len(body):
            c = body[i]
            if c != "\\":
                out += c.encode("latin1")
                i += 1
                continue
            n = body[i + 1]
            if n == "x":
                m = re.match(r"[0-9a-fA-F]+", body[i + 2:])
                out.append(int(m.group(0), 16) & 0xFF)
                i += 2 + len(m.group(0))
            elif n in "01234567":
                m = re.match(r"[0-7]{1,3}", body[i + 1:])
                out.append(int(m.group(0), 8) & 0xFF)
                i += 1 + len(m.group(0))
            else:
                out += {"n": b"\n", "t": b"\t", "r": b"\r", "0": b"\0", "\\": b"\\", '"': b'"', "'": b"'",
                        "a": b"\a", "b": b"\b", "f": b"\f", "v": b"\v"}[n]
                i += 2
    return bytes(out) + b"\0"


def parse_init(text):
    """A C initializer as nested lists of token strings ([k] = v as a (k, v) tuple)."""
    text = text.strip()
    m = re.match(r"^\[\s*([^\]]+?)\s*\]\s*=\s*(.*)$", text, re.S)
    if m:
        return (m.group(1), parse_init(m.group(2)))
    if not text.startswith("{"):
        return text
    inner = text[1:text.rindex("}")]
    return [parse_init(p) for p in split_top(inner, ",") if p.strip()]


class Pack:
    def __init__(self, types):
        self.types, self.data, self.relocs, self.syms = types, bytearray(), [], []
        self.pending = []   # (data offset, symbol name, element byte offset) for pointers to tables

    def align(self, n):
        while len(self.data) % n:
            self.data.append(0)

    def put(self, t, init, at):
        if t.kind == "array":
            items = init if isinstance(init, list) else None
            if items is not None and any(isinstance(it, tuple) for it in items):   # [k] = value
                k = 0
                for it in items:
                    if isinstance(it, tuple):
                        k = self.types.value(it[0])
                        it = it[1]
                    self.put(t.elem, it, at + k * t.elem.size)
                    k += 1
                return
            if items is None:   # a string literal for a char array
                b = c_string(init)
                self.data[at:at + len(b)] = b[:t.size or len(b)]
                return
            for k, it in enumerate(items):
                self.put(t.elem, it, at + k * t.elem.size)
        elif t.kind == "struct":
            items = init if isinstance(init, list) else [init]
            for (name, ft, off), it in zip(t.fields, items):
                self.put(ft, it, at + off)
        elif t.kind == "ptr":
            self.pointer(init, at)
        else:
            if isinstance(init, list):
                init = init[0] if init else "0"
            v = self.types.value(init)
            if t.fmt in "fd":
                struct.pack_into("<" + t.fmt, self.data, at, float(v))
            else:
                struct.pack_into("<" + t.fmt, self.data, at, int(v) & ((1 << (8 * t.size)) - 1) if t.fmt.isupper()
                                 else ((int(v) + (1 << (8 * t.size - 1))) % (1 << (8 * t.size))) - (1 << (8 * t.size - 1)))

    def pointer(self, init, at):
        if isinstance(init, list):
            init = init[0] if init else "0"
        s = init.strip()
        s = re.sub(r"^\(\s*(?:const\s+)?[\w\s]+\*+\s*(?:const\s*)?\)\s*", "", s)   # a cast
        if s in ("0", "NULL", "(void*)0", "((void*)0)"):
            return
        if s.startswith('"'):
            b = c_string(s)
            self.strings.append((at, b))
            return
        m = re.match(r"^&?\s*([A-Za-z_]\w*)\s*(?:\[\s*([^\]]+)\s*\])?\s*(?:\+\s*(.+))?$", s)
        if not m:
            raise ValueError(f"pointer {s!r}")
        self.pending.append((at, m.group(1), m.group(2), m.group(3)))

    def add(self, name, t, init):
        if t.kind == "array" and t.n is None:   # its length from the initializer
            if isinstance(init, list) and any(isinstance(it, tuple) for it in init):
                n, k = 0, 0
                for it in init:
                    k = self.types.value(it[0]) if isinstance(it, tuple) else k
                    n = max(n, k + 1)
                    k += 1
            else:
                n = len(init) if isinstance(init, list) else len(c_string(init))
            t = T("array", t.elem.size * n, t.elem.align, elem=t.elem, n=n)
        self.align(16)
        at = len(self.data)
        self.data += bytes(t.size)
        self.syms.append((name, at, t))
        self.types.sizeof = self.types.sizeof or {}
        self.types.sizeof[name] = t.size
        self.put(t, init, at)
        return t

    def finish(self):
        offsets = {name: (at, t) for name, at, t in self.syms}
        for at, name, index, plus in self.pending:
            if name not in offsets:
                raise KeyError(f"pointer to {name!r}: not in this header")
            base, t = offsets[name]
            elem = t.elem.size if t.kind == "array" else t.size
            off = base + (self.types.value(index) * elem if index else 0) + (self.types.value(plus) * elem if plus else 0)
            struct.pack_into("<I", self.data, at, off)
            self.relocs.append(at)
        placed = {}   # one copy of each string, as psp-gcc's merged constants (they're only read through const char *)
        for at, b in self.strings:
            if b not in placed:
                placed[b] = len(self.data)
                self.data += b
            struct.pack_into("<I", self.data, at, placed[b])
            self.relocs.append(at)
        self.align(16)


DECL = re.compile(r"static\s+const\s+(?P<spec>[^=;{}]*?)\s*(?P<ptr>\*\s*const\s+|\*\s*)?(?P<name>[A-Za-z_]\w*)\s*(?P<dims>(?:\[[^\]]*\])*)\s*(?:__attribute__\s*\(\((?:[^()]|\([^()]*\))*\)\)\s*)?=\s*", re.S)


def convert(header, types, out_dir, stub_dir, prelude=""):
    raw = header.read_text(encoding="latin1")
    text = strip_comments(raw)
    pack = Pack(types)
    pack.strings = []
    stub, pos, entries = [], 0, []
    for m in DECL.finditer(text):
        start = m.start()
        # the initializer: braces balanced, up to ';'
        i, depth, quote = m.end(), 0, False
        while True:
            c = text[i]
            if quote:
                if c == "\\":
                    i += 1
                elif c == '"':
                    quote = False
            elif c == '"':
                quote = True
            elif c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
            elif c == ";" and depth == 0:
                break
            i += 1
        init_text = text[m.end():i]
        spec = re.sub(ATTR, " ", m.group("spec")).strip()
        ptr = m.group("ptr")
        dims = re.findall(r"\[([^\]]*)\]", m.group("dims"))
        if not dims and not init_text.strip().startswith("{") and not ptr:   # a scalar constant: stays a constant
            stub.append(text[pos:i + 1])
            pos = i + 1
            continue
        stub.append(text[pos:start])
        pos = i + 1
        t = types.make(spec, 1 if ptr else 0, dims) if dims else types.make(spec, 1 if ptr else 0, [])
        t = pack.add(m.group("name"), t, parse_init(init_text))
        entries.append((m.group("name"), spec, ptr, dims, t))
    stub.append(text[pos:])
    pack.finish()
    name = header.stem
    tag = re.sub(r"_runtime$", "", name).upper()
    blob = struct.pack("<4sIII", b"DPK1", len(pack.syms), len(pack.relocs), len(pack.data))
    blob += struct.pack(f"<{len(pack.syms)}I", *[at for _, at, _ in pack.syms])
    blob += struct.pack(f"<{len(pack.relocs)}I", *pack.relocs)
    blob += bytes(-len(blob) % 16)
    (out_dir / f"DP_{tag}.BIN").write_bytes(blob + bytes(pack.data))

    decls, defs, sets = [], [], []
    for k, (sym, spec, ptr, dims, t) in enumerate(entries):
        elem_ptr = "*const " if ptr and ptr.replace(" ", "").startswith("*const") else ("*" if ptr else "")
        inner = "".join(f"[{d}]" for d in dims[1:])
        if dims:
            decl = f"const {spec} {elem_ptr}(*dp_{sym}){inner}" if inner else f"const {spec} {elem_ptr}*dp_{sym}"
            macro = f"#define {sym} dp_{sym}"
            count = t.n
        else:
            decl = f"const {spec} {elem_ptr}*dp_{sym}"
            macro = f"#define {sym} (*dp_{sym})"
            count = 1
        decl = re.sub(r"\bconst const\b", "const", decl)
        decls += [f"extern {decl};", macro, f"#define DP_COUNT_{sym} {count}"]
        defs.append(f"{decl};")
        sets.append(f"    (void *)&dp_{sym},")
    stub_text = "".join(stub).rstrip() + "\n/* The tables: loaded from DP_%s.BIN (dp_load_%s, tools/header2bin.py). */\n" % (tag, name)
    stub_text += "\n".join(decls) + f"\nint dp_load_{name}(void);\n"
    stub_text = re.sub(r"\n\s*\n\s*\n+", "\n\n", stub_text)
    (stub_dir / header.name).write_text("/* Generated by tools/header2bin.py: no data here. */\n" + stub_text, encoding="ascii")
    c = [f"/* Generated by tools/header2bin.py: {header.name}'s tables, from DP_{tag}.BIN. */",
         "/* The other headers' types it uses: */", prelude,
         f'#include "{header.name}"', '#include "dpack.h"'] + defs + [
         "/* Each table's pointer, in the pack's order: dp_load_slots sets them (a table, not code per pointer). */",
         "static void *const slots[] = {"] + sets + ["};",
         f"int dp_load_{name}(void) {{",
         f'    return dp_load_slots("DP_{tag}.BIN", {len(entries)}, slots);', "}", ""]
    (stub_dir / f"dp_{name}.c").write_text("\n".join(c), encoding="ascii")
    return len(entries), len(pack.data), len(pack.relocs), [e[0] for e in entries]


def verify(header, bin_path, bindir, prelude="", names=()):
    """Our builds only: compile the original header with psp-gcc and compare each table's bytes with the pack's
    (the pointer words aside). Returns the tables that differ."""
    import os, subprocess, tempfile
    env = dict(os.environ, PATH=str(Path(bindir).resolve()) + os.pathsep + os.environ.get("PATH", ""))   # cc1's DLLs
    gcc, nm, objcopy = (str(Path(bindir) / f"psp-{t}.exe") for t in ("gcc", "nm", "objcopy"))
    blob = bin_path.read_bytes()
    nsym, nrel, size = struct.unpack_from("<III", blob, 4)
    offsets = struct.unpack_from(f"<{nsym}I", blob, 16)
    relocs = set(struct.unpack_from(f"<{nrel}I", blob, 16 + 4 * nsym))
    data = blob[(16 + 4 * (nsym + nrel) + 15) & ~15:]
    with tempfile.TemporaryDirectory() as tmp:
        c = Path(tmp) / "v.c"
        c.write_text(prelude + f'\n#include "{header.resolve().as_posix()}"\n', encoding="ascii")
        o = Path(tmp) / "v.o"
        r = subprocess.run([gcc, "-O0", "-G0", "-fkeep-static-consts", "-fno-merge-constants", "-fno-toplevel-reorder", "-c", str(c), "-o", str(o)],
                           capture_output=True, text=True, env=env)
        if r.returncode:
            raise SystemExit(f"{header.name}: psp-gcc: " + "\n".join(r.stderr.splitlines()[:6]))
        syms = {}
        for line in subprocess.run([nm, "-S", "-n", str(o)], capture_output=True, text=True, check=True, env=env).stdout.splitlines():
            parts = line.split()
            if len(parts) == 4 and parts[2].lower() in "rd":
                syms[parts[3]] = (int(parts[0], 16), int(parts[1], 16))
        ro = Path(tmp) / "ro.bin"
        subprocess.run([objcopy, "-O", "binary", "-j", ".rodata", str(o), str(ro)], check=True, env=env)
        rodata = ro.read_bytes()
    bad = []
    for k, name in enumerate(names):
        if name not in syms:
            if offsets[k] == (offsets[k + 1] if k + 1 < nsym else len(data)) or not any(data[offsets[k]:offsets[k + 1] if k + 1 < nsym else len(data)]):
                continue   # an empty table ({}): the compiler keeps no symbol for it
            bad.append(name + " (not in the compiler's object)")
            continue
        addr, n = syms[name]
        ours = bytearray(data[offsets[k]:offsets[k] + n])
        theirs = bytearray(rodata[addr:addr + n])
        for r in relocs:   # pointers: relocated at load on our side, by the linker on theirs
            if offsets[k] <= r < offsets[k] + n:
                at = r - offsets[k]
                ours[at:at + 4] = theirs[at:at + 4] = b"\0\0\0\0"
        if ours != theirs:
            bad.append(name)
    return bad


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("headers", type=Path, nargs="+")
    ap.add_argument("--types", type=Path, required=True, help="the folder whose headers give the typedefs")
    ap.add_argument("--more-types", type=Path, action="append", default=[], help="another folder of typedefs (the sources')")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--stub", type=Path, required=True)
    ap.add_argument("--verify", type=Path, help="our builds: psp-gcc's folder, to check the packs against the compiler")
    a = ap.parse_args()
    a.stub.mkdir(parents=True, exist_ok=True)
    for header in a.headers:
        types = Types()
        for folder in [a.types] + a.more_types:
            for h in sorted(folder.glob("*.h")):
                if h.name != header.name:
                    types.scan(h.read_text(encoding="latin1"))
        others = set(types.order)
        own = Types()
        own_text = strip_comments(header.read_text(encoding="latin1"))
        own.named = {n: None for n in re.findall(r"typedef\s+(?:struct|enum)\s*\w*\s*\{.*?\}\s*(\w+)\s*;", own_text, re.S)}
        own.consts = {n: None for n in re.findall(r"#define\s+(\w+)", own_text)}
        # the prelude for --verify: the other files' typedefs and macros this header uses, with what they use
        words = set(re.findall(r"[A-Za-z_]\w*", strip_comments(header.read_text(encoding="latin1"))))
        need, todo = set(), [w for w in words if (w in types.text or w in types.define_text) and w not in own.named and w not in own.consts]
        while todo:
            w = todo.pop()
            if w in need:
                continue
            need.add(w)
            body = types.text.get(w, types.define_text.get(w, ""))
            todo += [x for x in re.findall(r"[A-Za-z_]\w*", body) if (x in types.text or x in types.define_text) and x != w
                     and x not in own.named and x not in own.consts]
        prelude = "\n".join(types.define_text[k] for k in types.define_text if k in need) + "\n" + \
                  "\n".join(types.text[k] for k in types.order if k in need)
        types.scan(header.read_text(encoding="latin1"))
        n, size, relocs, names = convert(header, types, a.out, a.stub, prelude)
        print(f"{header.name}: {n} tables, {size:,} bytes, {relocs} pointers -> DP_*.BIN, stub")
        if a.verify:
            tag = re.sub(r"_runtime$", "", header.stem).upper()
            bad = verify(header, a.out / f"DP_{tag}.BIN", a.verify, prelude, names)
            if bad:
                raise SystemExit(f"{header.name}: the pack differs from the compiler's layout in {bad[:8]}")
            print(f"{header.name}: verified against psp-gcc")


if __name__ == "__main__":
    main()
