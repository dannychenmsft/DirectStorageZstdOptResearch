r"""Round-robin A/B of prebuilt zstdgpu_demo binaries on the DRAM-source (latency) metric.

Each session runs every arm once (order alternates between sessions). A run decodes the corpus in
small batches with `--prf-lvl 2`, and the arm's score for that session is the sum over batches of the
per-batch median (across --run-cnt sweeps) of the session time and of every pass. Acceptance uses the
between-session spread of the paired ratio cand/best.

Usage:
  python ab.py --arm best=path\to\best.exe --arm cand=path\to\cand.exe [--src upload|l0|vram ...]
"""
import argparse, csv, json, os, statistics, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
# Real-workload shape: frames <= 256 KB of 1-4 blocks (rep_list, built by mkrep.py from lat_list content), 128 frames/batch.
DEFAULT_LIST = os.path.join(HERE, '..', 'data', 'rep_list.txt')
SRC_FLAGS = {'vram': [], 'upload': ['--src-upload'], 'l0': ['--src-l0']}


def cpu_load():
    # Min of 3 samples: a single WMI sample often catches our own process start-up.
    try:
        out = subprocess.run(['powershell', '-NoProfile', '-Command',
                              '(1..3 | % { Start-Sleep 1; (Get-CimInstance Win32_Processor | Measure-Object LoadPercentage -Average).Average } | Measure-Object -Minimum).Minimum'],
                             capture_output=True, text=True, timeout=60).stdout.strip()
        return float(out)
    except Exception:
        return -1.0


def run_arm(exe, src, args, tmpdir, tag):
    out_csv = os.path.join(tmpdir, f'{tag}.csv')
    if os.path.exists(out_csv):
        os.remove(out_csv)
    cmd = [exe, '--zst', '@' + args.list, '--frame-batch-count', str(args.batch), '--ext-mem', '--seq-cnt',
           '--prf-lvl', '2', '--run-cnt', str(args.runs), '--out-csv', out_csv] + SRC_FLAGS[src] + args.demo_args
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=tmpdir)
    if p.returncode != 0 or not os.path.exists(out_csv):
        sys.stderr.write(p.stdout[-2000:] + p.stderr[-2000:])
        raise RuntimeError(f'{tag}: demo failed rc={p.returncode}')
    with open(out_csv, newline='') as f:
        rows = list(csv.DictReader(f))
    cols = [c for c in rows[0].keys() if c and c.endswith('(us)')]
    n = len(rows)
    nb = n // args.runs
    res = {}
    for c in cols:
        tot = 0.0
        for b in range(nb):
            vals = [float(rows[s * nb + b][c]) for s in range(args.runs)]
            tot += statistics.median(vals)
        res[c] = tot
    return res


def summarize(sess, best, cand, metric):
    ratios = [s[cand][metric] / s[best][metric] for s in sess if s[best][metric] > 0]
    m = statistics.mean(ratios)
    sd = statistics.stdev(ratios) if len(ratios) > 1 else 0.0
    se = sd / len(ratios) ** 0.5
    return m, se, ratios


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--arm', action='append', required=True, help='name=exe; first arm is the reference')
    ap.add_argument('--src', action='append', help='source pools to measure (default: upload)')
    ap.add_argument('--list', default=DEFAULT_LIST)
    ap.add_argument('--batch', type=int, default=128)
    ap.add_argument('--runs', type=int, default=3)
    ap.add_argument('--sessions', type=int, default=6)
    ap.add_argument('--json', help='write the full result here')
    ap.add_argument('--max-load', type=float, default=35.0)
    ap.add_argument('--stable-pwr', action='store_true', help='keep SetStablePowerState(TRUE) (noisy, down-clocked on RDNA4)')
    args = ap.parse_args()
    args.demo_args = [] if args.stable_pwr else ['--no-stable-pwr']
    arms = [a.split('=', 1) for a in args.arm]
    srcs = args.src or ['upload']
    load = cpu_load()
    print(f'cpu load {load}%', flush=True)
    if load > args.max_load:
        print('ABORT: cpu load too high', flush=True)
        sys.exit(2)
    tmpdir = tempfile.mkdtemp(prefix='zgab_')
    t0 = time.time()
    sessions = {src: [] for src in srcs}
    for s in range(args.sessions):
        for src in srcs:
            order = arms if s % 2 == 0 else arms[::-1]
            rec = {}
            for name, exe in order:
                rec[name] = run_arm(exe, src, args, tmpdir, f'{name}_{src}_{s}')
            sessions[src].append(rec)
            msg = ' '.join(f'{n}={rec[n]["Session (us)"] / 1000:.1f}ms' for n, _ in arms)
            print(f'  s{s} {src}: {msg}', flush=True)
    out = {'arms': dict(arms), 'batch': args.batch, 'runs': args.runs, 'sessions': args.sessions,
           'cpu_load': load, 'seconds': round(time.time() - t0, 1), 'results': {}}
    best = arms[0][0]
    for src in srcs:
        sess = sessions[src]
        cols = list(sess[0][best].keys())
        out['results'][src] = {'per_session': sess, 'compare': {}}
        for name, _ in arms[1:]:
            comp = {}
            for c in cols:
                if statistics.mean(x[best][c] for x in sess) < 1000:  # skip passes < 1 ms total
                    continue
                m, se, r = summarize(sess, best, name, c)
                comp[c] = {'ratio': m, 'se': se, 'z': (1 - m) / se if se > 0 else 0.0,
                           'best_ms': statistics.mean(x[best][c] for x in sess) / 1000,
                           'cand_ms': statistics.mean(x[name][c] for x in sess) / 1000}
            out['results'][src]['compare'][name] = comp
            ses = comp['Session (us)']
            print(f'[{src}] {name} vs {best}: time ratio {ses["ratio"]:.4f} se {ses["se"]:.4f} '
                  f'(speedup {(1 / ses["ratio"] - 1) * 100:+.2f}%, Z {ses["z"]:.2f})', flush=True)
            for c, v in sorted(comp.items(), key=lambda kv: -kv[1]['best_ms']):
                print(f'      {c[:48]:48s} {v["best_ms"]:9.1f} -> {v["cand_ms"]:9.1f} ms  ratio {v["ratio"]:.4f} se {v["se"]:.4f}')
    print(f'elapsed {out["seconds"]} s', flush=True)
    if args.json:
        with open(args.json, 'w') as f:
            json.dump(out, f, indent=1)


if __name__ == '__main__':
    main()
