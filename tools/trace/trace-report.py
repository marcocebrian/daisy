#!/usr/bin/env python3
"""trace-report.py <daisy-trace-....log> [min draws/frame for "battle", default 450]

Summarises a trace made with trace-match.sh (PE2_TRACE=1 PE2_PROF=1). Every 5 s window is classed as battle (many draws
per frame) or light. For each class: frame rate, game speed (C&C 3 at its own 30 fps: frames / 30, at most 100%),
GPU busy and CPU-side Direct3D time per frame, waits; then where the game's main thread spends its time (profile
samples: the proportions are right, the "% of a core" is not under Rosetta), by part and by function.
"""
import re, sys, os, collections

FPS = re.compile(r'd3d: ([\d.]+) fps, (\d+) draws/frame, (\d+) uploads \((\d+) MB\).*?passes/frame (\d+).*?gpu waits \d+ \((\d+) ms\), '
                 r'waiting for frames (\d+) ms(?:, waiting for a drawable (\d+) ms)?(?:, gpu busy (\d+) ms)?(?:, commits \d+ \(\d+ for queries\))?, new pipelines (\d+) \((\d+) ms.*?'
                 r'uploads (\d+) ms, draws (\d+) ms, longest frame (\d+) ms, frames over 45 ms (\d+)')
PHEAD = re.compile(r'prof main: (\d+) samples in (\d+) s')
PROW = re.compile(r'prof main:\s+([\d.]+)% 0x[0-9a-f]+ (\S+?)(?:\+(?:0x[0-9a-f]+|\d+))? (\S+)$')
YIELD = re.compile(r'prof yields: (\d+) Sleep\(0\)/SwitchToThread in \d+ s(?:, (\d+) ms inside them)?')


def part(sym, mod):
    if re.match(r'm_retailexe|m_.*_(exe|dat)_', sym): return 'game code'
    if sym.startswith('m_'): return 'game DLL ' + sym[2:].split('_dll')[0]
    if mod == 'KW' or mod == 'TW' or mod.endswith('.app'): return 'DAISY ' + sym
    if 'libsystem_kernel' in mod: return 'macOS kernel ' + sym
    return 'macOS ' + mod


def main():
    path = sys.argv[1]; battle_draws = int(sys.argv[2]) if len(sys.argv) > 2 else 450
    lines = open(path, 'rb').read().decode('latin-1').splitlines()
    wins, cur, prof, yields = [], None, None, None
    for l in lines:
        m = FPS.search(l)
        if m:
            g = [float(x) if x else 0.0 for x in m.groups()]
            cur = dict(fps=g[0], draws=g[1], uploads=g[2], mb=g[3], passes=g[4], gpuwait=g[5], slot=g[6], drawable=g[7],
                       gpu=g[8], newpipe=g[9], pipems=g[10], upms=g[11], drawms=g[12], longest=g[13], slow=g[14],
                       prof=collections.Counter(), samples=0, yields_ms=0.0)
            wins.append(cur); continue
        m = PHEAD.match(l)
        if m and cur is not None: prof = cur; pn = int(m[1]); prof['samples'] += pn; continue
        m = PROW.match(l)
        if m and prof is not None: prof['prof'][(m[2], m[3])] += float(m[1]) * pn / 100.0; continue   # back to samples
        m = YIELD.search(l)
        if m and cur is not None and m[2]: cur['yields_ms'] += float(m[2])

    info = os.path.splitext(path)[0] + '.info'
    if os.path.exists(info): print(open(info).read().strip()); print()
    game = [w for w in wins if w['draws'] >= 150]
    groups = [('BATTLE (>= %d draws/frame)' % battle_draws, [w for w in game if w['draws'] >= battle_draws]),
              ('LIGHT', [w for w in game if w['draws'] < battle_draws])]
    for name, ws in groups:
        if not ws: print(f'== {name}: no windows\n'); continue
        n = len(ws); avg = lambda k: sum(w[k] for w in ws) / n
        frames = sum(w['fps'] * 5 for w in ws) or 1
        per_frame = lambda k: sum(w[k] for w in ws) / frames
        print(f'== {name}: {n} windows ({n * 5} s)')
        print(f'   fps {avg("fps"):.1f} (worst {min(w["fps"] for w in ws):.1f}), game speed ~{min(100, avg("fps") / 30 * 100):.0f}%, '
              f'draws/frame {avg("draws"):.0f}, passes/frame {avg("passes"):.1f}')
        print(f'   per frame: gpu busy {per_frame("gpu"):.1f} ms, Direct3D draws {per_frame("drawms"):.2f} ms, uploads {per_frame("upms"):.2f} ms '
              f'({avg("mb") / 5:.0f} MB/s), waiting: gpu {per_frame("gpuwait"):.2f} / frame slot {per_frame("slot"):.2f} / drawable {per_frame("drawable"):.2f} ms')
        print(f'   frame time {1000 / max(avg("fps"), 0.1):.1f} ms; longest {max(w["longest"] for w in ws):.0f} ms; frames over 45 ms {sum(w["slow"] for w in ws):.0f}; '
              f'new pipelines {sum(w["newpipe"] for w in ws):.0f} ({sum(w["pipems"] for w in ws):.0f} ms); main thread in Sleep(0) {sum(w["yields_ms"] for w in ws) / (n * 5) / 10:.0f}% of the time')
        tot = collections.Counter(); samples = sum(w['samples'] for w in ws) or 1
        for w in ws: tot.update(w['prof'])
        parts = collections.Counter()
        for (sym, mod), v in tot.items():
            p = part(sym, mod); parts['macOS ' + p.split(' ')[1] if p.startswith('macOS') else 'DAISY runtime' if p.startswith('DAISY') else p] += v
        listed = sum(tot.values())
        print(f'   main thread ({samples} samples; the top rows cover {listed / samples * 100:.0f}%, the rest is spread thin, almost all game code):')
        for k, v in parts.most_common(8): print(f'     {v / samples * 100:5.1f}%  {k.strip()}')
        print('   top functions:')
        for (sym, mod), v in tot.most_common(20): print(f'     {v / samples * 100:5.1f}%  {sym}  ({mod})')
        print()
    th = os.path.splitext(path)[0] + '.threads'
    if os.path.exists(th):
        rows = [l.split() for l in open(th) if 'total' in l]
        if rows:
            tots = [float(r[2]) for r in rows if len(r) > 2 and r[2].replace('.', '').isdigit()]
            tops = [float(r[4]) for r in rows if len(r) > 4]
            print(f'== CPU (ps, every 5 s): process {max(tots):.0f}% peak, {sum(tots) / len(tots):.0f}% average; busiest thread {max(tops):.0f}% peak '
                  f'({sum(tops) / len(tops):.0f}% average): 100% = one core full')


if __name__ == '__main__':
    main()
