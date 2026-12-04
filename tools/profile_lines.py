#!/usr/bin/env python3
"""Source-line profile of bo3_profile.txt (BO3_PROFILE) for a non-PIE executable built with -DBO3_PROFILE_LINES=ON.
usage: profile_lines.py [top] [exe=build/bo3_zm] [file=bo3_profile.txt]   (needs addr2line)"""
import subprocess, collections, sys
top = int(sys.argv[1]) if len(sys.argv) > 1 else 25
exe = sys.argv[2] if len(sys.argv) > 2 else 'build/bo3_zm'
prof = sys.argv[3] if len(sys.argv) > 3 else 'bo3_profile.txt'
lines = open(prof).read().split('\n')
n = int(lines[0].split()[1]); ips = [int(x, 16) for x in lines[1:1 + n]]
pos = n + 1
if lines[pos].startswith('stacks '): pos += 1 + int(lines[pos].split()[1])
maps = []
for l in lines[pos + 1:]:
    p = l.split(None, 5)
    if len(p) >= 6 and 'x' in p[1]:
        a, b = (int(x, 16) for x in p[0].split('-')); maps.append((a, b, p[5].strip()))
mine = [(a, b) for a, b, path in maps if path.endswith(exe.split('/')[-1])]
sel = [ip for ip in ips if any(a <= ip < b for a, b in mine)]
cnt = collections.Counter(sel)
t = cnt.most_common(900)
out = subprocess.run(['addr2line', '-e', exe, '-f', '-C'] + [hex(x) for x, _ in t], capture_output=True, text=True).stdout.split('\n')
agg = collections.Counter(); fn = {}
for i, (x, c) in enumerate(t):
    loc = out[2 * i + 1].split('/')[-1]; agg[loc] += c; fn.setdefault(loc, out[2 * i][:46])
print(len(sel), 'of', len(ips), 'samples in', exe)
for k, v in agg.most_common(top): print('%5.1f%%  %-34s %s' % (100 * v / len(ips), k, fn[k]))
