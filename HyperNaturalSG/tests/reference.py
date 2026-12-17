"""Prueba de integración opcional, sin guardar WAV ni modificar los bancos."""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

BASE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(BASE/'tools'))
import kit


def reference(out, rows, root, modules):
    xpak, stacks, motor = modules
    decoder = xpak.Decoder()
    for row in rows['notes']:
        prefix = row.get('bank', rows.get('bank'))
        path, = root.rglob(prefix+'*.xpak')
        with xpak.opened(path) as data:
            bank = stacks.Bank(path, data)
            st, = [s for s in bank.stacks if (s.piece, s.art) == (row['piece'], row['art'])]
            selector = motor.Selector(st, rows.get('seed', 0))
            for v in [*range(1, 128), *([93]*128), *range(127, 0, -1)]:
                z = motor.curve(v, *row.get('curve', [0, 1, .5]))
                s, db = selector.trigger(z, v, row.get('p', 0))
                out.write(struct.pack('<BIIf', v, s.layer, s.number, 10**(db/20)))
            out.write(bytes(1))
            for k in sorted(st.vdr):
                for slot in st.variants(k):
                    take = bank.files[slot.file]
                    for mic, w in zip(stacks.MICS, row.get('mix', rows.get('mix', [1]*3))):
                        if mic not in bank.takes[take] or not w:
                            out.write(bytes(8))
                            continue
                        seg = bank.segments(take, mic)
                        out.write(struct.pack('<II', sum(b-a for _, a, b in seg), seg[0][0].channels))
                        for e, a, b in seg:
                            pcm, _ = decoder.decode(data, e, render=True)
                            out.write(pcm[4*e.channels*a:4*e.channels*b])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('config', type=Path)
    ap.add_argument('bank', type=Path)
    ap.add_argument('--analysis', type=Path, default=Path(os.getenv('HN_ANALYSIS', kit.DEFAULT)))
    ap.add_argument('--source', type=Path)
    args = ap.parse_args()
    modules = kit.load_analysis(args.analysis)
    with subprocess.Popen([BASE/'build/reference', args.bank], stdin=subprocess.PIPE) as child:
        with child.stdin as out:
            reference(out, json.loads(args.config.read_text()), args.source or modules[0].DEFAULT, modules)
        sys.exit(child.wait())


if __name__ == '__main__':
    main()
