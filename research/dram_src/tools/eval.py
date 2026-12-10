r"""Evaluator for the DRAM-source fetch/prefetch research loop (singleton: owns the GPU).

For one queued proposal (<queue>\<id>.patch + <id>.json) this:
  1. scope-checks and applies the patch on top of the current best (the research branch HEAD),
  2. rebuilds zstdgpu_demo (deleting the generated shader headers first),
  3. runs the correctness gate (gate.ps1, byte-exact --chk-gpu on UPLOAD/VRAM/whole-buffer paths),
  4. A/Bs the candidate against the prebuilt best binary on the UPLOAD-source latency metric
     (extends once when inconclusive) plus a VRAM-source guard,
  5. accepts (commit + promote the binary) or rejects (revert), and appends journal/ledger/coverage/status.

Usage: python eval.py --id <proposal-id>
"""
import argparse, csv, datetime, glob, json, os, shutil, statistics, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
RESEARCH = os.path.normpath(os.path.join(HERE, '..'))
REPO = os.path.normpath(os.path.join(RESEARCH, '..', '..'))
WORK = r'P:\Code\zg_dram'
QUEUE = os.path.join(WORK, 'queue')
BIN = os.path.join(WORK, 'bin')
BEST_EXE = os.path.join(BIN, 'best.exe')
MSBUILD = r'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\MSBuild.exe'
SCOPE = ('zstd/zstdgpu/', 'zstd/tools/srtgen/zstdgpu_srt_decl.h')
SCOPE_PATHS = ['zstd/zstdgpu', 'zstd/tools/srtgen/zstdgpu_srt_decl.h']
MIN_GAIN = 1.0      # % speedup on the UPLOAD-source metric
MIN_Z = 3.0
VRAM_MAX_LOSS = 1.0  # % slowdown tolerated on the VRAM-source guard (only if also Z < -2)


def sh(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def git(*a):
    return sh(['git', '-C', REPO] + list(a))


def cpu_load():
    out = sh(['powershell', '-NoProfile', '-Command',
              '(Get-CimInstance Win32_Processor | Measure-Object LoadPercentage -Average).Average']).stdout.strip()
    try:
        return float(out)
    except ValueError:
        return -1.0


def wait_quiet(limit=30.0, tries=20):
    for _ in range(tries):
        load = cpu_load()
        if 0 <= load <= limit:
            return load
        print(f'  cpu load {load}% > {limit}%, waiting...', flush=True)
        time.sleep(15)
    return cpu_load()


def revert():
    # git apply --3way stages new files; unstage them so clean removes them.
    git('reset', '-q', 'HEAD', '--', *SCOPE_PATHS)
    git('checkout', 'HEAD', '--', *SCOPE_PATHS)
    git('clean', '-fdq', 'zstd/zstdgpu')


def patch_paths(patch):
    paths = set()
    with open(patch, encoding='utf-8', errors='replace') as f:
        for line in f:
            if line.startswith('diff --git '):
                parts = line.split()
                paths.add(parts[2][2:])
                paths.add(parts[3][2:])
    return paths


def build():
    for h in glob.glob(os.path.join(REPO, 'zstd', 'x64', 'Release', 'Shaders', '*.h')):
        os.remove(h)
    p = sh([MSBUILD, 'zstd.sln', '-t:zstdgpu_demo', '-p:Configuration=Release', '-p:Platform=x64', '-m', '-v:m', '-nologo'],
           cwd=os.path.join(REPO, 'zstd'))
    errs = [l for l in p.stdout.splitlines() if ' error ' in l]
    return p.returncode == 0, '\n'.join(errs[:12])


def run_ab(cand_exe, src, sessions, tag):
    out_json = os.path.join(WORK, 'ab', f'{tag}.json')
    os.makedirs(os.path.dirname(out_json), exist_ok=True)
    p = sh([sys.executable, os.path.join(HERE, 'ab.py'), '--arm', f'best={BEST_EXE}', '--arm', f'cand={cand_exe}',
            '--src', src, '--runs', '4', '--sessions', str(sessions), '--json', out_json, '--max-load', '40'])
    print(p.stdout, flush=True)
    if p.returncode != 0:
        print(p.stderr[-3000:], flush=True)
        return None
    with open(out_json) as f:
        return json.load(f)['results'][src]['per_session']


SRC_KEY = 'Source passes (us)'  # Session minus ExecuteSequences (which never reads the compressed source)
EXEC_KEY = 'Stage 2 :: ExecuteSequences (us)'


def stats(per_session):
    for s in per_session:
        for arm in ('best', 'cand'):
            a = s[arm]
            if 'Session (us)' in a and EXEC_KEY in a:
                a[SRC_KEY] = a['Session (us)'] - a[EXEC_KEY]
    out = {}
    cols = list(per_session[0]['best'].keys())
    for c in cols:
        b = statistics.mean(s['best'][c] for s in per_session)
        if b < 1000:
            continue
        r = [s['cand'][c] / s['best'][c] for s in per_session if s['best'][c] > 0]
        m = statistics.mean(r)
        se = statistics.stdev(r) / len(r) ** 0.5 if len(r) > 1 else 0.0
        out[c] = {'best_ms': b / 1000, 'cand_ms': statistics.mean(s['cand'][c] for s in per_session) / 1000,
                  'speedup_pct': (1 / m - 1) * 100, 'se_pct': se * 100, 'z': (1 - m) / se if se > 0 else 0.0, 'n': len(r)}
    return out


def append_csv(path, row, header):
    new = not os.path.exists(path)
    with open(path, 'a', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=header)
        if new:
            w.writeheader()
        w.writerow({k: row.get(k, '') for k in header})


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--id', required=True)
    ap.add_argument('--sessions', type=int, default=8)
    ap.add_argument('--no-commit', action='store_true')
    args = ap.parse_args()
    patch = os.path.join(QUEUE, f'{args.id}.patch')
    meta = {}
    if os.path.exists(os.path.join(QUEUE, f'{args.id}.json')):
        with open(os.path.join(QUEUE, f'{args.id}.json'), encoding='utf-8') as f:
            meta = json.load(f)
    t0 = time.time()
    best_commit = git('rev-parse', '--short', 'HEAD').stdout.strip()
    res = {'id': args.id, 'explorer': meta.get('explorer', ''), 'class': meta.get('class', ''), 'stage': meta.get('stage', ''),
           'title': meta.get('title', args.id), 'hypothesis': meta.get('hypothesis', ''), 'best_commit': best_commit,
           'time': datetime.datetime.now().isoformat(timespec='seconds')}
    up, vr = None, None

    def finish(verdict, reason):
        res['verdict'], res['reason'] = verdict, reason
        res['seconds'] = round(time.time() - t0)
        if verdict == 'ACCEPT' and not args.no_commit:
            git('add', '-A', *SCOPE_PATHS)
            msg = f"dram-src {args.id}: {res['title']}\n\n{res['hypothesis']}\n\nUPLOAD-source {res.get('upload_speedup_pct', 0):+.2f}% (Z {res.get('upload_z', 0):.1f}); VRAM-source {res.get('vram_speedup_pct', 0):+.2f}%.\n\nCo-authored-by: Copilot <223556219+Copilot@users.noreply.github.com>"
            c = git('commit', '-q', '-m', msg)
            if c.returncode != 0:
                print(c.stdout, c.stderr)
            res['commit'] = git('rev-parse', '--short', 'HEAD').stdout.strip()
            shutil.copyfile(os.path.join(BIN, f'cand_{args.id}.exe'), BEST_EXE)
        else:
            revert()
        done = os.path.join(QUEUE, 'done')
        os.makedirs(done, exist_ok=True)
        for ext in ('.patch', '.json', '.md'):
            src = os.path.join(QUEUE, args.id + ext)
            if os.path.exists(src):
                shutil.move(src, os.path.join(done, args.id + ext))
        write_records(res, up, vr)
        print(f"VERDICT {verdict}: {reason}", flush=True)

    if not os.path.exists(patch):
        return finish('ERROR', f'missing {patch}')
    bad = [p for p in patch_paths(patch) if p != '/dev/null' and not p.startswith(SCOPE)]
    if bad:
        return finish('REJECT', f'out of scope: {bad}')
    if git('status', '--porcelain', *SCOPE_PATHS).stdout.strip():
        return finish('ERROR', 'evaluator tree zstd/zstdgpu is dirty')
    git('update-index', '-q', '--really-refresh')
    a = git('apply', '--3way', '--whitespace=nowarn', patch)
    if a.returncode != 0 and 'does not match index' in a.stderr:
        # Racily-clean index entries (CRLF files just rewritten by checkout) make --3way refuse; retry once.
        revert()
        time.sleep(2)
        git('update-index', '-q', '--really-refresh')
        a = git('apply', '--3way', '--whitespace=nowarn', patch)
    if a.returncode != 0 or '<<<<<<<' in git('diff').stdout:
        return finish('REJECT', 'patch does not apply on current best: ' + (a.stderr.strip()[:400]))
    print('building...', flush=True)
    ok, errs = build()
    if not ok:
        return finish('REJECT', 'build failed:\n' + errs)
    cand = os.path.join(BIN, f'cand_{args.id}.exe')
    shutil.copyfile(os.path.join(REPO, 'zstd', 'x64', 'Release', 'zstdgpu_demo.exe'), cand)
    print('gate...', flush=True)
    g = sh(['pwsh', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', os.path.join(HERE, 'gate.ps1'), '-Exe', cand])
    print(g.stdout, flush=True)
    if g.returncode != 0:
        res['gate'] = 'FAIL'
        return finish('REJECT', 'correctness gate failed:\n' + '\n'.join(l for l in g.stdout.splitlines() if 'FAIL' in l)[:1500])
    res['gate'] = 'PASS'
    res['cpu_load'] = wait_quiet()
    per = run_ab(cand, 'upload', args.sessions, f'{args.id}_upload')
    if per is None:
        return finish('ERROR', 'A/B failed to run')
    up = stats(per)
    s = up[SRC_KEY]
    if s['speedup_pct'] >= 0.5 and 1.5 <= s['z'] < MIN_Z:
        print('inconclusive, extending...', flush=True)
        per2 = run_ab(cand, 'upload', args.sessions, f'{args.id}_upload_ext')
        if per2:
            per += per2
            up = stats(per)
            s = up[SRC_KEY]
    ss = up['Session (us)']
    res.update(upload_speedup_pct=round(s['speedup_pct'], 3), upload_se_pct=round(s['se_pct'], 3), upload_z=round(s['z'], 2),
               upload_n=s['n'], upload_best_ms=round(s['best_ms'], 1), upload_cand_ms=round(s['cand_ms'], 1))
    print(f"[gate metric] source passes {s['speedup_pct']:+.2f}% Z {s['z']:.1f}; session {ss['speedup_pct']:+.2f}% Z {ss['z']:.1f}", flush=True)
    pv = None
    for attempt in range(3):
        wait_quiet()
        pv = run_ab(cand, 'vram', 4, f'{args.id}_vram')
        if pv:
            break
    if not pv and s['speedup_pct'] >= MIN_GAIN and s['z'] >= MIN_Z:
        return finish('ERROR', f"UPLOAD {s['speedup_pct']:+.2f}% Z {s['z']:.1f} but VRAM guard could not run; re-evaluate")
    if pv:
        vr = stats(pv)
        v = vr['Session (us)']
        res.update(vram_speedup_pct=round(v['speedup_pct'], 3), vram_se_pct=round(v['se_pct'], 3), vram_z=round(v['z'], 2))
    if s['speedup_pct'] >= MIN_GAIN and s['z'] >= MIN_Z:
        if ss['z'] < -2:
            return finish('REJECT', f"source passes {s['speedup_pct']:+.2f}% but UPLOAD session regresses {ss['speedup_pct']:+.2f}% (Z {ss['z']:.1f})")
        if vr and res['vram_speedup_pct'] < -VRAM_MAX_LOSS and res['vram_z'] < -2:
            return finish('REJECT', f"UPLOAD win {s['speedup_pct']:+.2f}% but VRAM regresses {res['vram_speedup_pct']:+.2f}% (Z {res['vram_z']})")
        return finish('ACCEPT', f"UPLOAD source passes {s['speedup_pct']:+.2f}% Z {s['z']:.1f} (session {ss['speedup_pct']:+.2f}%)")
    # Pass-level path: the remaining UPLOAD-vs-VRAM gaps are single passes worth <1% of a session, and
    # paired per-pass ratios are far less noisy than session totals (clock drift in unchanged passes).
    # Literals and Sequences run concurrently (litseqoverlap), so their scopes trade time with each other
    # and with the next scope; a win there is not evidence on its own.
    wins = [(k, v) for k, v in pass_cols(up) if v['speedup_pct'] >= PASS_MIN_GAIN and v['z'] >= PASS_MIN_Z
            and not any(o in k for o in OVERLAPPED_SCOPES)]
    if wins:
        if not pv:
            return finish('ERROR', 'pass-level win but VRAM guard could not run; re-evaluate')
        bad = [f"UPLOAD {k} {v['speedup_pct']:+.2f}% Z {v['z']:.1f}" for k, v in pass_cols(up)
               if v['speedup_pct'] < -PASS_MAX_LOSS and v['z'] <= -3.5]
        bad += [f"VRAM {k} {v['speedup_pct']:+.2f}% Z {v['z']:.1f}" for k, v in pass_cols(vr)
                if v['speedup_pct'] < -VRAM_PASS_MAX_LOSS and v['z'] <= -3.5]
        # Non-source passes (e.g. ExecuteSequences) are valid targets once the source gap is closed: allow a
        # non-positive source metric when the UPLOAD session itself is a conclusive win.
        if s['speedup_pct'] <= 0 and not (ss['speedup_pct'] >= MIN_GAIN and ss['z'] >= MIN_Z):
            bad.append(f"source passes {s['speedup_pct']:+.2f}% not positive")
        if ss['z'] < -2:
            bad.append(f"session {ss['speedup_pct']:+.2f}% Z {ss['z']:.1f}")
        w = '; '.join(f"{k} {v['speedup_pct']:+.2f}% Z {v['z']:.1f}" for k, v in wins)
        if bad:
            return finish('REJECT', f"pass-level win ({w}) but: {'; '.join(bad)}")
        return finish('ACCEPT', f"pass-level: {w}; source passes {s['speedup_pct']:+.2f}% Z {s['z']:.1f}, session {ss['speedup_pct']:+.2f}%")
    return finish('REJECT', f"UPLOAD source passes {s['speedup_pct']:+.2f}% Z {s['z']:.1f} (needs >= {MIN_GAIN}% and Z >= {MIN_Z}, or a pass >= {PASS_MIN_GAIN}% Z >= {PASS_MIN_Z}); session {ss['speedup_pct']:+.2f}%")


PASS_MIN_GAIN, PASS_MIN_Z, PASS_MAX_LOSS, VRAM_PASS_MAX_LOSS, PASS_MIN_MS = 3.0, 5.0, 1.0, 2.0, 2.0
OVERLAPPED_SCOPES = ('Decompress Literals', 'Decompress Sequences')


def pass_cols(st):
    """Individual passes (>= PASS_MIN_MS) plus the Stage 0/1 totals, which include untimed passes."""
    for k, v in st.items():
        if v['best_ms'] >= PASS_MIN_MS and ('::' in k or k in ('Stage 0 (us)', 'Stage 1 (us)')):
            yield k, v


LEDGER_HDR = ['time', 'id', 'explorer', 'class', 'stage', 'title', 'best_commit', 'gate', 'verdict', 'upload_speedup_pct',
              'upload_se_pct', 'upload_z', 'upload_n', 'upload_best_ms', 'upload_cand_ms', 'vram_speedup_pct', 'vram_se_pct',
              'vram_z', 'commit', 'cpu_load', 'seconds', 'reason']
COV_HDR = ['id', 'class', 'stage', 'verdict', 'upload_speedup_pct']


def write_records(res, up, vr):
    append_csv(os.path.join(RESEARCH, 'ledger.csv'), res, LEDGER_HDR)
    append_csv(os.path.join(RESEARCH, 'coverage.csv'), res, COV_HDR)
    lines = [f"\n## {res['id']} — {res['title']}  [{res['verdict']}]\n",
             f"- time {res['time']}, explorer `{res['explorer']}`, class `{res['class']}`, stage `{res['stage']}`, on best `{res['best_commit']}`",
             f"- hypothesis: {res['hypothesis']}",
             f"- verdict: **{res['verdict']}** — {res['reason']}"]
    if up:
        lines.append('\n| pass | best ms | cand ms | speedup | se | Z |\n|---|---:|---:|---:|---:|---:|')
        for c, v in sorted(up.items(), key=lambda kv: -kv[1]['best_ms']):
            lines.append(f"| UPLOAD {c.replace(' (us)', '')} | {v['best_ms']:.1f} | {v['cand_ms']:.1f} | {v['speedup_pct']:+.2f}% | {v['se_pct']:.2f}% | {v['z']:.1f} |")
    if vr:
        v = vr['Session (us)']
        lines.append(f"| VRAM Session | {v['best_ms']:.1f} | {v['cand_ms']:.1f} | {v['speedup_pct']:+.2f}% | {v['se_pct']:.2f}% | {v['z']:.1f} |")
    with open(os.path.join(RESEARCH, 'journal.md'), 'a', encoding='utf-8') as f:
        f.write('\n'.join(lines) + '\n')
    st_path = os.path.join(RESEARCH, 'status.json')
    st = {}
    if os.path.exists(st_path):
        with open(st_path) as f:
            st = json.load(f)
    st['iterations'] = st.get('iterations', 0) + 1
    st['accepts'] = st.get('accepts', 0) + (res['verdict'] == 'ACCEPT')
    st['last'] = {k: res.get(k) for k in ('id', 'verdict', 'upload_speedup_pct', 'upload_z', 'time')}
    st['best_commit'] = git('rev-parse', '--short', 'HEAD').stdout.strip()
    st['queue'] = sorted(os.path.splitext(os.path.basename(p))[0] for p in glob.glob(os.path.join(QUEUE, '*.patch')))
    with open(st_path, 'w') as f:
        json.dump(st, f, indent=1)


if __name__ == '__main__':
    main()
