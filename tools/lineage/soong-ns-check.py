#!/usr/bin/env python3
# Check a PRODUCT_SOURCE_ROOT_DIRS exclusion list (#8) before a long Soong run. Two references from
# kept Android.bp files into skipped ones fail the analysis even with ALLOW_MISSING_DEPENDENCIES:
# soong_namespace imports, and team: properties naming a team module defined in a skipped tree.
#   python3 soong-ns-check.py -cts -platform_testing ... packages/services/Car/teams
# (the list as in device.mk's PRODUCT_SOURCE_ROOT_DIRS)
import os, re, sys
top = os.path.expanduser(os.environ.get('SRC', '~/cityman-24.0'))
# As blueprint matches them: plain string prefixes, the longest wins, "-dir" skips and "dir" keeps
rules = sorted(((a[1:], False) if a.startswith('-') else (a, True)) for a in sys.argv[1:])
rules.sort(key=lambda r: -len(r[0]))
def excluded(p):
    for prefix, keep in rules:
        if p.startswith(prefix): return not keep
    return False
imp = re.compile(r'soong_namespace\s*\{[^}]*?imports\s*:\s*\[([^\]]*)\]', re.S)
teamdef = re.compile(r'\bteam\s*\{[^}]*?name\s*:\s*"([^"]+)"', re.S)
teamuse = re.compile(r'\b(?:default_)?team\s*:\s*"([^"]+)"')
ns_hits, team_defs_skipped, team_defs_kept, team_uses = {}, set(), set(), {}
for root, dirs, files in os.walk(top):
    rel = os.path.relpath(root, top)
    if rel in ('out', '.repo') or rel.startswith(('out/', '.repo/')):
        dirs[:] = []; continue
    dirs[:] = [d for d in dirs if not d.startswith('.')]
    if 'Android.bp' not in files:
        continue
    try: s = open(os.path.join(root, 'Android.bp'), errors='replace').read()
    except Exception: continue
    skipped = excluded(rel)
    for t in teamdef.findall(s):
        (team_defs_skipped if skipped else team_defs_kept).add(t)
    if skipped:
        continue
    for m in imp.finditer(s):
        for ns in re.findall(r'"([^"]+)"', m.group(1)):
            if excluded(ns): ns_hits.setdefault(ns, set()).add(rel)
    for t in teamuse.findall(s):
        team_uses.setdefault(t, set()).add(rel)
for ns, users in sorted(ns_hits.items()):
    print('namespace', ns, '<-', ' '.join(sorted(users)))
bad = 0
for t, users in sorted(team_uses.items()):
    if t in team_defs_skipped and t not in team_defs_kept:
        bad += 1
        print('team', t, '<-', ' '.join(sorted(users)))
print('namespaces', len(ns_hits), 'teams', bad)
