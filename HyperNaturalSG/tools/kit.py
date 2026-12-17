"""Compila un kit local a HNK1 conservando las pistas NXAC byte a byte."""
import argparse
from contextlib import ExitStack
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import zlib

DEFAULT = Path.home() / 'Documents/ChatGPT/Domotica en casa/Analisis_Pearl_Masterworks'
MIB = 1 << 20


def check(test, reason):
    if not test:
        raise ValueError(reason)


def load_analysis(path):
    sys.path[:0] = [str(path / part) for part in ('samples', 'app')]
    import xpak
    import stacks
    import motor
    return xpak, stacks, motor


def scales():
    def f(x):
        return struct.unpack('<f', struct.pack('<f', x))[0]
    anchors = [(1 if r >= 0 else -1) * 2**(16*(abs(r)/127-1)) for r in range(-128, 128)]
    anchors[0] = 0
    steps = [1 / f(2**((s-30)/10)) for s in range(256)]
    return struct.pack('<512f', *anchors, *steps)


def collect(config, root, modules):
    xpak, stacks, motor = modules
    routes, samples, index = [], [], {}
    notes = set()
    slots = 0
    groups = config['notes']
    check(1 <= len(groups) <= 20, 'El catálogo HN admite de 1 a 20 notas')
    bank_cache = {}

    for row in groups:
        note, name = row['note'], row['name']
        level, choke = row.get('gain', 127), row.get('choke', 0)
        check(0 <= note < 128 and note not in notes and 0 <= level <= 127 and
              0 <= choke <= 255, f'Nota, ganancia o grupo inválido en {row}')
        notes.add(note)
        check(0 < len(name.encode()) < 50 and name.isprintable(), 'Nombre HN inválido')
        prefix = row.get('bank', config.get('bank'))
        check(isinstance(prefix, str) and prefix.isalnum(), 'Usa un ID de banco como ADAP1069')
        if prefix not in bank_cache:
            paths = list(root.rglob(prefix+'*.xpak'))
            check(len(paths) == 1, f'Banco ambiguo o ausente {prefix}')
            with xpak.opened(paths[0]) as buf:
                bank_cache[prefix] = paths[0], stacks.Bank(paths[0], buf)
        path, bank = bank_cache[prefix]
        match = [s for s in bank.stacks if (s.piece, s.art) == (row['piece'], row['art'])]
        check(len(match) == 1, f'Articulación ambigua o ausente en {row}')
        st = match[0]
        n = len(st.vdr)
        slots += len(st.slots)
        check(n <= 32, 'Demasiadas capas')
        mix = row.get('mix', config.get('mix', [0.50, 0.24, 0.16]))
        check(len(mix) == 3 and all(0 <= w <= 2 for w in mix), 'Mezcla CL/OH/RM inválida')
        # Compilar la rama V2 para las 127 velocidades posibles. El estado
        # de alternancia vive en la Pi y no se persiste en el archivo.
        curve = row.get('curve', [0, 1, .5])
        selector = motor.Selector(st)
        velocities, gains = [0], [0.]
        for v in range(1, 128):
            z = motor.curve(v, *curve)
            _, db = selector.trigger(z, v, row.get('p', 0.))
            velocities.append(z)
            gains.append(10**(db/20))
        check(max(gains) <= 1024, 'Ganancia fuera de rango')
        # Los dos canales CL del bombo y de la tarola son micros independientes.
        dual = row.get('dual_close', st.piece[4:8] in ('KICK', 'SNAR'))
        check(isinstance(dual, bool), 'dual_close debe ser booleano')
        meta = bytearray(struct.pack('<4B50sBx3f128B128f', note, level, choke, n,
                         name.encode(), int(dual), *mix, *velocities, *gains))
        start = len(samples)

        def source(e):
            key = path, e.offset
            if key not in index:
                samples.append((path, e))
                index[key] = len(samples)  # 0 indica una pista ausente.
            return index[key]

        for k in range(1, n+1):
            variants = st.variants(k)
            check(1 <= len(variants) <= 16, 'Número de variantes fuera de rango')
            meta += struct.pack('<I', len(variants))
            for slot in variants:
                take = bank.files[slot.file]
                meta += struct.pack('<I', slot.number)
                active = 0
                for mic, weight in zip(stacks.MICS, mix):
                    if mic not in bank.takes[take] or not weight:
                        meta += bytes(16)
                        continue
                    active += 1
                    seg = bank.segments(take, mic)
                    tail, at = (source(seg[1][0]), seg[1][1]) if len(seg) > 1 else (0, 0)
                    meta += struct.pack('<4I', source(seg[0][0]), seg[0][2], tail, at)
                check(active, f'Toma sin micrófonos activos en {name}')
        routes.append(meta)
        size = sum(e.size for _, e in samples[start:])
        print(f'{note:3}  {name:24} {n:2} capas  {len(st.slots):3} variantes  +{size/MIB:6.2f} MiB')
    check(len(samples) <= 8192 and slots <= 4096, 'Demasiadas pistas o variantes para HNK1')
    return samples, routes


def build(config, root, modules, target=None, budget=380):
    samples, routes = collect(config, root, modules)
    workers = config.get('workers', 3)
    check(workers in (1, 3), 'Usa 1 o 3 núcleos de audio')
    check(isinstance(config.get('benchmark', True), bool), 'benchmark debe ser booleano')
    params = struct.pack('<6I', 44100, len(routes), len(samples), workers,
                         int(config.get('benchmark', True)), config.get('seed', 0)) + scales()
    total = 12 + len(params) + sum(map(len, routes)) + sum(e.size+4 for _, e in samples)
    raw = sum(e.frames*e.channels*2 for _, e in samples)
    print(f'{len(samples)} NXAC · {total:,} bytes ({total/MIB:.2f} MiB) · '
          f'PCM16 físico sin duplicar colas {raw/MIB:.2f} MiB')
    check(total <= budget*MIB, f'Se excede el presupuesto de {budget} MiB')
    if not target:
        return
    target = target.resolve()
    check(target.suffix.lower() == '.hnk' and root.resolve() not in target.parents,
          'Usa un destino .hnk fuera de Sound Data')
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as out:
        tmp = Path(out.name)
        try:
            crc = 0

            def emit(buf):
                nonlocal crc
                out.write(buf)
                crc = zlib.crc32(buf, crc)

            out.write(bytes(12))
            emit(params)
            with ExitStack() as stack:
                opened = {}
                for path, e in samples:
                    if path not in opened:
                        opened[path] = stack.enter_context(path.open('rb'))
                    src = opened[path]
                    src.seek(e.offset)
                    data = src.read(e.size)
                    check(len(data) == e.size, 'Pista truncada')
                    emit(struct.pack('<I', e.size))
                    emit(data)
            for route in routes:
                emit(route)
            check(out.tell() == total, 'Tamaño incoherente')
            out.seek(0)
            out.write(struct.pack('<4sII', b'HNK1', total, crc))
            out.close()
            os.replace(tmp, target)
            print(f'{target}  CRC32 {crc:08x}')
        finally:
            tmp.unlink(missing_ok=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('config', type=Path)
    ap.add_argument('output', nargs='?', type=Path, help='Sin destino, solo calcula tamaños')
    ap.add_argument('--analysis', type=Path, default=Path(os.getenv('HN_ANALYSIS', DEFAULT)))
    ap.add_argument('--source', type=Path)
    ap.add_argument('--budget', type=int, default=380, help='Límite del archivo en MiB')
    args = ap.parse_args()
    try:
        modules = load_analysis(args.analysis)
        build(json.loads(args.config.read_text()), args.source or modules[0].DEFAULT,
              modules, args.output, args.budget)
    except (ImportError, OSError, KeyError, ValueError, TypeError, struct.error) as exc:
        ap.exit(1, f'Error de kit: {exc}\n')


if __name__ == '__main__':
    main()
