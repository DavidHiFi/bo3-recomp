#!/usr/bin/env python3
"""Owner tool for the curated pipeline caches (tools/supabase_shader_caches.sql).

  export SUPABASE_URL=https://xxxx.supabase.co
  export SUPABASE_SERVICE_KEY=<service_role key, Project settings > API: NEVER commit it or put it in the app>

  shader_cache_admin.py intake                 list what devices sent (device / file / size / date)
  shader_cache_admin.py published              list the published caches
  shader_cache_admin.py promote <device> [file]   publish the newest (or the named) intake file of a device as <device>.bin
  shader_cache_admin.py unpublish <device>     remove a published cache
  shader_cache_admin.py purge <device>         delete the intake files of a device

A cache is the driver's machine code of the GPU and cannot be inspected: publish only files that came from devices you trust (your own
phones, testers you know). The game takes published caches only, and the driver refuses one that is not for its GPU / driver."""
import json, os, sys, urllib.request, urllib.error

URL = os.environ.get('SUPABASE_URL', '').rstrip('/')
KEY = os.environ.get('SUPABASE_SERVICE_KEY', '')
if not URL or not KEY: sys.exit('set SUPABASE_URL and SUPABASE_SERVICE_KEY')

def call(method, path, body=None, headers=None, raw=False):
    h = {'apikey': KEY, 'Authorization': 'Bearer ' + KEY}
    h.update(headers or {})
    data = body if isinstance(body, (bytes, type(None))) else json.dumps(body).encode()
    if isinstance(body, dict) or isinstance(body, list): h.setdefault('Content-Type', 'application/json')
    req = urllib.request.Request(URL + path, data=data, headers=h, method=method)
    try:
        with urllib.request.urlopen(req, timeout=300) as r:
            out = r.read()
            return out if raw else json.loads(out or b'null')
    except urllib.error.HTTPError as e:
        sys.exit(f'{method} {path}: {e.code} {e.read()[:300]}')

def ls(bucket, prefix=''):
    return call('POST', f'/storage/v1/object/list/{bucket}', {'prefix': prefix, 'limit': 1000, 'sortBy': {'column': 'created_at', 'order': 'desc'}})

def intake():
    rows = []
    for d in ls('shader-intake'):
        if d.get('id'): continue   # (a file at the root: not ours)
        for f in ls('shader-intake', d['name']):
            rows.append((d['name'], f['name'], (f.get('metadata') or {}).get('size', 0), f.get('created_at', '')))
    return rows

cmd = sys.argv[1] if len(sys.argv) > 1 else ''
if cmd == 'intake':
    for dev, f, size, at in intake(): print(f'{dev:60} {f:16} {size / 1e6:8.1f} MB  {at}')
elif cmd == 'published':
    for f in ls('shader-caches'): print(f"{f['name']:70} {(f.get('metadata') or {}).get('size', 0) / 1e6:8.1f} MB  {f.get('updated_at', '')}")
elif cmd == 'promote' and len(sys.argv) >= 3:
    dev = sys.argv[2]
    files = [(f, at) for d, f, size, at in intake() if d == dev]
    if not files: sys.exit('nothing in the intake for that device')
    name = sys.argv[3] if len(sys.argv) > 3 else sorted(files, key=lambda x: x[1])[-1][0]
    blob = call('GET', f'/storage/v1/object/shader-intake/{dev}/{name}', raw=True)
    call('POST', f'/storage/v1/object/shader-caches/{dev}.bin', blob, {'Content-Type': 'application/octet-stream', 'x-upsert': 'true'})
    print(f'published {dev}.bin ({len(blob) / 1e6:.1f} MB) from {name}')
elif cmd == 'unpublish' and len(sys.argv) >= 3:
    call('DELETE', f'/storage/v1/object/shader-caches/{sys.argv[2]}.bin'); print('removed')
elif cmd == 'purge' and len(sys.argv) >= 3:
    names = [f'{sys.argv[2]}/{f}' for d, f, s, a in intake() if d == sys.argv[2]]
    if names: call('DELETE', '/storage/v1/object/shader-intake', {'prefixes': names})
    print(f'{len(names)} files deleted')
else:
    print(__doc__)
