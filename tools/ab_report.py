#!/usr/bin/env python3
"""A/B within one run (BO3_AB_TOGGLE=1): averages GPU busy ms and vertices per frame for the [A] and [B] periods
of the busy part. usage: ab_report.py bo3.log [min_frame]"""
import re, sys
lab = None; fr = 0; vert = 0; rows = {'A': [], 'B': []}
minf = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
for l in open(sys.argv[1], errors='ignore'):
    m = re.search(r'frame (\d+), ([\d.]+) fps', l)
    if m: fr = int(m[1])
    m = re.search(r'CP thread per frame.*\[(A|B)\]', l)
    if m: lab = m[1]
    m = re.search(r'(\d+) vertices/frame', l)
    if m: vert = int(m[1])
    m = re.search(r'GPU busy ([\d.]+) ms/frame', l)
    if m and lab and fr >= minf and vert > 400000: rows[lab].append((float(m[1]), vert))
for k in 'AB':
    r = rows[k]
    if r: print('%s: n=%d gpu %.1f ms verts %.2fM (%.1f ms/Mvert)' % (k, len(r), sum(x[0] for x in r)/len(r), sum(x[1] for x in r)/len(r)/1e6, sum(x[0] for x in r)/sum(x[1] for x in r)*1e6))
