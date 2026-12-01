#!/usr/bin/env python3
"""SAGE FPS patch for DAISY: CNCStuff/cnc3_fps_patch (upstream/), baked into a C&C 3 Tiberium Wars or Kane's Wrath exe
before DAISY converts it. Only for these games; DAISY's engine is not involved.

  sage_fps.py check <exe>             print the resolved layout (JSON); exit 2 if the exe is not a supported build
"""
import json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(HERE, '.build')


class Unsupported(Exception):
    pass


def _host_resolver():
    """The vendored upstream resolver built for this Mac (host/resolve_host.c), rebuilt when its sources change."""
    out = os.path.join(BUILD, 'resolve_host')
    srcs = [os.path.join(HERE, 'host', 'resolve_host.c'), os.path.join(HERE, 'upstream', 'game_layout.c'),
            os.path.join(HERE, 'upstream', 'game_layout.h'), os.path.join(HERE, 'shim', 'windows.h')]
    if not os.path.exists(out) or os.path.getmtime(out) < max(os.path.getmtime(s) for s in srcs):
        os.makedirs(BUILD, exist_ok=True)
        subprocess.run(['clang', '-DSAGE_HOST', '-O1', '-w', '-I', os.path.join(HERE, 'shim'), '-I', os.path.join(HERE, 'upstream'),
                        srcs[0], srcs[1], '-o', out], check=True)
    return out


def resolve(exe):
    """The game layout (C field path -> RVA, plus target_name and image_base) or Unsupported."""
    r = subprocess.run([_host_resolver(), exe], capture_output=True, text=True)
    if r.returncode == 2: raise Unsupported(r.stdout.strip())
    if r.returncode: raise RuntimeError(f'resolve_host failed: {r.stderr.strip()}')
    return json.loads(r.stdout)


def main(argv):
    if len(argv) >= 3 and argv[1] == 'check':
        try: print(json.dumps(resolve(argv[2]), indent=2))
        except Unsupported as e: print(e); return 2
        return 0
    print(__doc__.strip()); return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
