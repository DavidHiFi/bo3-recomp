#!/usr/bin/env python3
"""Builds shaderbase_<game>.pack from recorded sessions: what travels between platforms.

  BO3_DUMP_SHADERS=<dumpdir> BO3_SHADER_PRELOAD=1 build/bo3_zm      (play the maps; the game dumps the microcode of every shader it
                                                                      sees and records shadercache/pipelines_zm_<map>.list per map)
  tools/make_shader_pack.py zm <dumpdir> <shadercache dir> [more <dumpdir> <shadercache dir> pairs...] -o shaderbase_zm.pack

Several recording sessions (other maps, other machines) merge: shaders by hash, pipelines per map without duplicates.
Pack layout (little endian): header {magic 'B3SP', version 1, descSize, nShaders, nMaps, nPipes, blobWords, 0}, maps (48-byte names),
shaders {u64 hash, u32 type, u32 dwords, u32 offset, u32 pad}, pipelines {u32 map, u32 pad, PipelineDesc}, blob (u32 microcode words).
Only shaders used by a pipeline of the pack are kept."""
import argparse, glob, os, struct, sys

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('kind', choices=['zm', 'mp'])
    ap.add_argument('pairs', nargs='+', help='<dumpdir> <shadercache dir> ...')
    ap.add_argument('-o', '--out')
    a = ap.parse_args()
    if len(a.pairs) % 2: sys.exit('pairs of <dumpdir> <shadercache dir>')
    out = a.out or f'shaderbase_{a.kind}.pack'
    shaders = {}            # hash -> (type, words bytes)
    maps = {}               # name -> index
    pipes = {}              # (map, desc bytes) -> None (ordered)
    desc_size = None
    for i in range(0, len(a.pairs), 2):
        dump, cache = a.pairs[i], a.pairs[i + 1]
        for f in glob.glob(os.path.join(dump, '*.bin')):
            n = os.path.basename(f)
            if not (n.startswith('vs_') or n.startswith('ps_')): continue
            h = int(n[3:-4], 16)
            data = open(f, 'rb').read()
            if len(data) % 4 or not data: continue
            shaders[h] = (0 if n.startswith('vs_') else 1, data)
        for f in glob.glob(os.path.join(cache, f'pipelines_{a.kind}_*.list')):
            name = os.path.basename(f)[len(f'pipelines_{a.kind}_'):-5]
            raw = open(f, 'rb').read()
            if len(raw) < 8: continue
            magic, sz = struct.unpack_from('<II', raw, 0)
            if magic != 0x314C5750 or (len(raw) - 8) % sz: continue
            if desc_size is None: desc_size = sz
            if sz != desc_size: sys.exit(f'{f}: descriptor size {sz} differs from {desc_size}')
            mi = maps.setdefault(name, len(maps))
            for o in range(8, len(raw), sz):
                pipes.setdefault((mi, raw[o:o + sz]), None)
    if not pipes: sys.exit('no pipelines found')
    used = set()
    keep = []
    for (mi, d) in pipes:
        vs, ps = struct.unpack_from('<QQ', d, 0)
        if vs in shaders and ps in shaders:
            keep.append((mi, d)); used.add(vs); used.add(ps)
    blob = bytearray(); table = []
    for h in sorted(used):
        t, data = shaders[h]
        table.append((h, t, len(data) // 4, len(blob) // 4))
        blob += data
    names = sorted(maps, key=maps.get)
    with open(out, 'wb') as f:
        f.write(struct.pack('<8I', 0x50533342, 1, desc_size, len(table), len(names), len(keep), len(blob) // 4, 0))
        for n in names: f.write(n.encode()[:47].ljust(48, b'\0'))
        for h, t, dw, off in table: f.write(struct.pack('<QIIII', h, t, dw, off, 0))
        for mi, d in keep: f.write(struct.pack('<II', mi, 0) + d)
        f.write(blob)
    print(f'{out}: {len(table)} shaders, {len(keep)} pipelines (of {len(pipes)}), maps {names}, {os.path.getsize(out) / 1e6:.1f} MB')

main()
