#!/usr/bin/env python3
"""BO3_FAST_MEM support: the build makes guest loads / stores plain (non-volatile) accesses (runtime/src/ppc_fastmem.h), so the
compiler can keep values in registers and drop dead stores - except inside short loops (a backward branch within 60 lines of its
label: spin locks, polling of a flag another thread writes), whose loads this script renames PPC_LOAD_* -> PPC_LOADV_* (volatile).
Guest function calls go through weak noinline wrappers, so a polling loop that calls something is never hoisted either.
Idempotent; --undo renames back. usage: tools/ppc_plain_mem.py ppc/zm [ppc/mp ...] [--undo]"""
import glob, re, sys
undo = '--undo' in sys.argv
dirs = [a for a in sys.argv[1:] if not a.startswith('--')]
fall = '''
#ifndef PPC_LOADV_U8   // (loads inside short loops: volatile; plain loads elsewhere with BO3_FAST_MEM)
#define PPC_LOADV_U8(x) PPC_LOAD_U8(x)
#define PPC_LOADV_U16(x) PPC_LOAD_U16(x)
#define PPC_LOADV_U32(x) PPC_LOAD_U32(x)
#define PPC_LOADV_U64(x) PPC_LOAD_U64(x)
#endif
'''
lab = re.compile(r'^(loc_[0-9A-F]+):')
jmp = re.compile(r'goto (loc_[0-9A-F]+);')
ld = re.compile(r'PPC_LOAD_U(8|16|32|64)\(')
ldv = re.compile(r'PPC_LOADV_U(8|16|32|64)\(')
MAXD = 60
n_marked = 0
for d in dirs:
    for f in glob.glob(d + '/ppc_recomp.*.cpp'):
        lines = open(f).read().split('\n')
        if undo:
            out = [ldv.sub(r'PPC_LOAD_U\1(', l) for l in lines]
        else:
            out = list(lines)
            i = 0
            while i < len(lines):
                if lines[i].startswith('PPC_FUNC_IMPL('):
                    j = i
                    while j < len(lines) and lines[j] != '}': j += 1
                    labels = {}
                    for k in range(i, j):
                        m = lab.match(lines[k])
                        if m: labels[m.group(1)] = k
                    mark = [False] * (j - i + 1)
                    for k in range(i, j):
                        m = jmp.search(lines[k])
                        if m and m.group(1) in labels and 0 <= k - labels[m.group(1)] <= MAXD:
                            for q in range(labels[m.group(1)], k + 1): mark[q - i] = True
                    for k in range(i, j):
                        if mark[k - i] and ld.search(lines[k]):
                            out[k] = ld.sub(r'PPC_LOADV_U\1(', lines[k]); n_marked += 1
                    i = j
                i += 1
        if out != lines: open(f, 'w').write('\n'.join(out))
    h = d + '/ppc_context.h'
    s = open(h).read()
    if not undo and 'PPC_LOADV_U8' not in s: open(h, 'a').write(fall)
    elif undo and fall in s: open(h, 'w').write(s.replace(fall, ''))
print('loads kept volatile:', n_marked)
