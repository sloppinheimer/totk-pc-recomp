"""The actor-blackboard keys a take-over carries from an enemy's owner to its new owner (runtime/coop_enemy_mode.c,
history/PLAN.md "A take-over carries the owner's mode"): every bool or int key of an Enemy_* actor's blackboard that its brain
or a scheduler condition reads, the first decisions a new owner makes after a take-over (research enemy/gaps R59, its
mark T). Who writes it is not asked: R59's census found 13 of its 87 such keys written only by native code or an
OverwriteParam, which no graph scan sees, and a key nothing writes holds the same value in both games, so carrying it
changes nothing. A copy never runs its AI, so it holds its own defaults for them: the King Gleeok's IsFlying stayed False on its copy, and taken over in flight it chose the ground's wait in the air (the
tester's play, 2026-11-22).

Read from the game's RomFS, so a family added later gets its keys too:
- an actor's keys and their types: its ActorParam's BlackboardRef (the BlackboardInfo chain's BlackboardParamTables) and
  the tables its components name (BlackboardTableRef), as research R59 census_bb.py reads them;
- read for a decision: in a brain graph (one reached from a ".brain." root, its modules followed), an input bound to the
  graph's blackboard key of that name whose source is a BlackboardParamTable, or a string parameter naming it whose
  name holds "Key" or "Blackboard" (a getter's BlackboardKey); or a BSA condition naming it (a "Key" field of a
  Condition* entry in the actor pack's BSA files).
The graphs of an actor: its pack's AI files and the modules they call (a node named "<file>.module", from the actor
pack, else the global AI pack), followed to the end.

Written per install (tools/build_game.py), as the RomFS index is: build/<version>/coop_mode_keys.inc, one
{"name", type} row per key (1 bool, 2 int), sorted, the union over all enemies. The runtime looks each key up in each
actor's own blackboard and skips the ones it lacks.

    .venv\\Scripts\\python tools\\coop_mode_keys.py <romfs dir> <out dir>    # writes <out dir>/coop_mode_keys.inc
"""
import json
import struct
import sys
import time
from pathlib import Path

try:   # (the installer's Python 3.14 has zstd in its library; the build's .venv 3.12 has the zstandard package)
    import compression.zstd as _zstd

    def zstd_dict(b):
        return _zstd.ZstdDict(b)

    def zstd_unpack(raw, d=None):
        return _zstd.decompress(raw, zstd_dict=d) if d else _zstd.decompress(raw)
except ImportError:
    import zstandard

    def zstd_dict(b):
        return zstandard.ZstdCompressionDict(b)

    def zstd_unpack(raw, d=None):
        dec = zstandard.ZstdDecompressor(dict_data=d) if d else zstandard.ZstdDecompressor()
        return dec.decompress(raw, max_output_size=1 << 28)

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'coop'))
from check_content import GENERATED_MARKER  # noqa: E402
import byml  # noqa: E402

OUT_NAME = 'coop_mode_keys.inc'
TYPES = {'BlackboardParamBoolArray': 1, 'BlackboardParamS32Array': 2}


def sarc(d):   # {name: bytes} of a SARC archive
    assert d[:4] == b'SARC'
    e = '<' if struct.unpack_from('<H', d, 6)[0] == 0xFEFF else '>'
    data = struct.unpack_from(e + 'I', d, 0x0c)[0]
    count = struct.unpack_from(e + 'H', d, 0x1a)[0]
    names = 0x20 + 16 * count + 8
    out = {}
    for i in range(count):
        _, attr, lo, hi = struct.unpack_from(e + 'IIII', d, 0x20 + 16 * i)
        at = names + (attr & 0xffffff) * 4
        out[d[at:d.index(b'\0', at)].decode()] = d[data + lo:data + hi]
    return out


def frame_dict_id(raw):   # a zstd frame's dictionary id (its header's Dictionary_ID field), 0 none
    fhd = raw[4]
    size = (0, 1, 2, 4)[fhd & 3]
    at = 5 + (0 if fhd & 0x20 else 1)   # (a window descriptor unless the frame is a single segment)
    return int.from_bytes(raw[at:at + size], 'little') if size else 0


class RomFS:
    def __init__(self, root):
        self.files = {f['path']: f for f in json.loads((root / 'index.json').read_text(encoding='utf-8'))['files']}
        self.image = open(root / 'romfs.bin', 'rb')
        self.dicts = {}
        for b in sarc(zstd_unpack(self.read('Pack/ZsDic.pack.zs'))).values():
            self.dicts[struct.unpack_from('<I', b, 4)[0]] = zstd_dict(b)   # (a dictionary's id follows its magic)

    def read(self, path):
        f = self.files[path]
        self.image.seek(f['offset'])
        return self.image.read(f['size'])

    def unzs(self, raw):
        did = frame_dict_id(raw)
        return zstd_unpack(raw, self.dicts[did] if did else None)

    def pack(self, path):
        return sarc(self.unzs(self.read(path)))

    def banc_actors(self, dirs):
        """(path, actor) for every actor the Banc scene files under dirs place ('Banc/MainField/' and the like): their
        .bcett.byml.zs files, not the Merged ones; a file the reader can't take is left out."""
        for p in sorted(self.files):
            if not p.startswith(tuple(dirs)) or not p.endswith('.bcett.byml.zs') or '/Merged/' in p:
                continue
            try:
                d = byml.read(self.unzs(self.read(p)))
            except Exception:
                continue
            for a in d.get('Actors') or []:
                yield p, a


# ---- AINB (version 0x407) as research enemy/tools/ainb.py and R59 bbgraph.py read it --------------------------------
def u32(d, o):
    return struct.unpack_from('<I', d, o)[0]


IO_TYPES = ['int', 'bool', 'float', 'string', 'vec3', 'ptr']   # the inputs' and immediates' order
GLOBAL_TYPES = ['string', 'int', 'float', 'bool', 'vec3', 'ptr']   # the graph blackboard's order
GLOBAL_SIZE = {'string': 4, 'int': 4, 'float': 4, 'bool': 4, 'vec3': 12, 'ptr': 0}


class Ainb:
    def __init__(self, d):
        assert d[:4] == b'AIB '
        self.d = d
        self.sb = u32(d, 0x24)
        ncmd, nnode = u32(d, 0xc), u32(d, 0x10)
        self.node_off = 0x74 + 0x18 * ncmd
        self.desc = list(struct.unpack_from('<12I', d, u32(d, 0x34)))
        self.nodes = [self.node(i) for i in range(nnode)]
        self.globals = self.read_globals()

    def s(self, o):
        b = self.sb + (o & 0x7fffffff)
        try:
            return self.d[b:self.d.index(b'\0', b)].decode('latin1')
        except ValueError:
            return ''

    def node(self, i):
        d, r = self.d, self.node_off + i * 0x3c
        body = u32(d, r + 0x14)
        pairs = [struct.unpack_from('<2I', d, body + 0x30 + 8 * p) for p in range(12)]
        ins = {}
        for p in range(0, 12, 2):
            ents = []
            for k in range(pairs[p][0], pairs[p][0] + pairs[p][1]):
                nm, w1, w2, w3 = struct.unpack_from('<4I', d, self.desc[p] + 16 * k)
                ents.append(dict(name=self.s(nm), src=w1 & 0xffff, flags=w2, val=w3))
            ins[IO_TYPES[p // 2]] = ents
        return dict(name=self.s(u32(d, r + 8)), body=body, ins=ins)

    def read_globals(self):   # (type, index) -> (name, source file or '')
        d = self.d
        gp = u32(d, 0x20)
        hdr = [struct.unpack_from('<4H', d, gp + 8 * i) for i in range(6)]
        tot = sum(h[0] for h in hdr)
        vals = gp + 0x30 + 8 * tot
        files = vals + sum(h[0] * GLOBAL_SIZE[GLOBAL_TYPES[i]] for i, h in enumerate(hdr))
        out = {}
        for ti, (count, first, _, _) in enumerate(hdr):
            for k in range(count):
                w = u32(d, gp + 0x30 + 8 * (first + k))
                src = self.s(u32(d, files + 16 * ((w >> 24) & 0x7f))) if w >> 31 else ''
                out[(GLOBAL_TYPES[ti], k)] = (self.s(w & 0x3fffff), src)
        return out

    def string_immediates(self, n):   # [(name, value)] of a node's string parameters given in the file
        d = self.d
        offs = [u32(d, u32(d, 0x2c) + 4 * i) for i in range(6)]
        first, count = struct.unpack_from('<2I', d, n['body'] + 8 * 3)   # (the third table: strings)
        out = []
        for k in range(first, first + count):
            nm, _, v = struct.unpack_from('<3I', d, offs[3] + 12 * k)
            out.append((self.s(nm), self.s(v)))
        return out


def bgyml_name(p):
    p = p.lstrip('?')
    p = p[5:] if p.startswith('Work/') else p
    return p[:-5] + '.bgyml' if p.endswith('.gyml') else p


class Census:
    def __init__(self, rom):
        self.rom = rom
        self.resident = rom.pack('Pack/ResidentCommon.pack.zs')
        self.ai = rom.pack('Pack/AI.Global.Product.140.pack.zs')
        self.ai_lower = {n.lower(): n for n in self.ai}
        self.graph_cache = {}

    def load(self, pk, path):
        f = bgyml_name(path)
        try:
            for src in (pk, self.resident):
                if f in src:
                    return byml.read(src[f])
            if f in self.rom.files:
                return byml.read(self.rom.read(f))
            if f + '.zs' in self.rom.files:
                return byml.read(self.rom.unzs(self.rom.read(f + '.zs')))
        except Exception:
            return None
        return None

    def chain(self, pk, path, depth=0):   # [data], the file first, then its $parents
        d = self.load(pk, path)
        if d is None or depth > 8:
            return []
        out = [d]
        if isinstance(d, dict) and isinstance(d.get('$parent'), str):
            out += self.chain(pk, d['$parent'], depth + 1)
        return out

    def keys(self, pk):   # {name: 1 bool | 2 int} of the actor's blackboard
        ap = [n for n in pk if n.startswith('Actor/') and n.endswith('ActorParam.bgyml')]
        comps = {}
        for d in reversed(self.chain(pk, ap[0]) if ap else []):
            if isinstance(d, dict):
                comps.update(d.get('Components') or {})
        tables = []
        ref = comps.get('BlackboardRef')
        if isinstance(ref, str):
            for d in self.chain(pk, ref):
                for tp in (d.get('BlackboardParamTables') if isinstance(d, dict) else None) or []:
                    if tp not in tables:
                        tables.append(tp)
        for name, cref in comps.items():
            if name == 'BlackboardRef' or not isinstance(cref, str) or not cref.startswith('?'):
                continue
            for d in self.chain(pk, cref):
                tp = d.get('BlackboardTableRef') if isinstance(d, dict) else None
                if tp and tp not in tables:
                    tables.append(tp)
        out = {}
        for tp in tables:
            for d in self.chain(pk, tp):
                if not isinstance(d, dict):
                    continue
                for arr, ents in d.items():
                    ty = TYPES.get(arr)
                    for e in (ents if ty and isinstance(ents, list) else []):
                        k = e.get('BBKey') if isinstance(e, dict) else None
                        if isinstance(k, str):
                            out.setdefault(k, ty)
        return out

    def graph(self, pk, name):   # (actor keys bound to its inputs, modules called) of one AI file, or None
        lname = name.lower()
        local = {n.lower(): n for n in pk if n.startswith('AI/')}
        if lname in local:
            b, ck = pk[local[lname]], ('local', id(pk), lname)
        elif lname in self.ai_lower:
            b, ck = self.ai[self.ai_lower[lname]], ('global', lname)
        else:
            return None
        if ck not in self.graph_cache:
            g = Ainb(b)
            bound, mods = set(), set()
            for n in g.nodes:
                if n['name'].endswith('.module'):
                    mods.add('AI/' + n['name'] + '.ainb')
                for nm, v in g.string_immediates(n):   # (a getter's key given by name: QueryBlackboardGetBool's BlackboardKey)
                    if v and ('Key' in nm or 'Blackboard' in nm):
                        bound.add(v)
                for ty, ents in n['ins'].items():
                    for e in ents:
                        if e['src'] == 0xffff and e['flags'] & 0x80000000:
                            nm, src = g.globals.get((ty, e['flags'] & 0xffff), ('', ''))
                            if nm and 'BlackboardParamTable' in src:
                                bound.add(nm)
            self.graph_cache[ck] = (bound, mods)
        return self.graph_cache[ck]

    def actor(self, path):   # {key: type} the actor's take-over carries
        pk = self.rom.pack(path)
        keys = self.keys(pk)
        if not keys:
            return {}
        decided = set()
        seen = {}
        todo = [(n, '.brain.' in n.lower()) for n in pk if n.startswith('AI/') and n.endswith('.ainb')]
        while todo:   # every graph, and whether a brain root reaches it
            name, brain = todo.pop()
            if seen.get(name.lower(), False) or (name.lower() in seen and not brain):
                continue
            seen[name.lower()] = brain
            g = self.graph(pk, name)
            if not g:
                continue
            bound, mods = g
            if brain:
                decided |= bound
            todo += [(m, brain) for m in mods]
        for n, data in pk.items():
            if not n.endswith('.bgyml') or not (n.startswith('BSA/') or n.startswith('Game/BSA/')):
                continue
            try:
                d = byml.read(data)
            except Exception:
                continue
            conditions(d, '', decided)
        return {k: t for k, t in keys.items() if k in decided}


def conditions(o, ty, decided):   # the keys a BSA file's conditions name (Key of a Condition* entry)
    if isinstance(o, dict):
        t = o['$type'] if isinstance(o.get('$type'), str) else ty
        for k, v in o.items():
            if isinstance(v, str):
                if k == 'Key' and 'Condition' in t:
                    decided.add(v)
            else:
                conditions(v, t, decided)
    elif isinstance(o, list):
        for v in o:
            conditions(v, ty, decided)


def table(romfs):
    rom = RomFS(romfs)
    c = Census(rom)
    union = {}
    actors = sorted(p for p in rom.files if p.startswith('Pack/Actor/Enemy_') and p.endswith('.pack.zs'))
    for p in actors:
        try:
            for k, t in c.actor(p).items():
                union.setdefault(k, t)
        except Exception as e:   # (an actor pack this reader does not take: left out, said)
            print(f'coop_mode_keys: {p}: {e}', file=sys.stderr)
    return union, len(actors)


def text(union, n):
    rows = ''.join(f'{{"{k}", {t}}},\n' for k, t in sorted(union.items()))
    return (f'// The actor-blackboard keys a take-over carries, written by tools/coop_mode_keys.py from the RomFS ({n} enemy '
            f'actors); do not edit. {GENERATED_MARKER}\n{rows}')


def write(romfs, out):
    """Write out/coop_mode_keys.inc. Returns (key count, seconds); kept when the RomFS index is older than it."""
    t0 = time.monotonic()
    dst = out / OUT_NAME
    idx = romfs / 'index.json'
    if dst.is_file() and dst.stat().st_mtime >= idx.stat().st_mtime and dst.stat().st_mtime >= Path(__file__).stat().st_mtime:
        return dst.read_text(encoding='utf-8').count('\n') - 1, 0.0
    union, n = table(romfs)
    body = text(union, n)
    if not dst.is_file() or dst.read_text(encoding='utf-8') != body:
        dst.write_text(body, encoding='utf-8', newline='\n')
    else:
        dst.touch()
    return len(union), time.monotonic() - t0


def write_placeholder(out):
    """No RomFS: an empty table (the take-over carries no keys)."""
    dst = out / OUT_NAME
    body = f'// No RomFS found by tools/coop_mode_keys.py: no keys; do not edit. {GENERATED_MARKER}\n'
    if not dst.is_file() or dst.read_text(encoding='utf-8') != body:
        dst.write_text(body, encoding='utf-8', newline='\n')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    keys, dt = write(Path(sys.argv[1]), Path(sys.argv[2]))
    print(f'{keys} keys, {dt:.1f} s')
