"""Directed scenarios. Only loopback peers share a monotonic clock."""
import json
import math
import selectors
import socket
import statistics
import subprocess

import backend
import profiles
import telemetry

SOURCE = backend.TEST / 'business/scenario.cpp'
BINARY = backend.BUILD / 'business'
# RESULT Hz, bytes; JOB bytes (64 -> synthetic localization); pause ms; RX depth
CASES = {
    'control': (0, 32, 0, 0, 0),
    'locate': (0, 32, 64, 0, 0),
    'result30': (30, 4096, 0, 0, 0),
    'result60': (60, 4096, 0, 0, 0),
    'mixed60': (60, 4096, 1048576, 0, 0),
    'tracking120': (120, 256, 1048576, 0, 0),
    'pause60': (60, 4096, 1048576, 50, 0),
    'latest60': (60, 4096, 1048576, 50, 1),
    'large30': (60, 4096, 4194304, 0, 0),
}


def series(lines, case, seconds, clock='local'):
    hz, _, job, _, depth = case
    count = {'CTRL': seconds * 20, 'CTRL_WAKE': seconds * 20}
    if job:
        count['JOB'] = count['JOB_WAKE'] = (5 if job == 64 else 30) * seconds
    key = 'RESULT' if clock == 'local' else 'INTERVAL'
    if hz:
        count[key] = count['TX_WAKE'] = hz * seconds
    result = {}
    for line in lines.splitlines():
        name, *values = line.split()
        if name not in count or name in result:
            raise ValueError('unexpected channel: '+name)
        row = {k: float(v) for k, v in (f.split('=') for f in values)}
        if (set(row) != {'n','late','p50_us','p95_us','p99_us','p100_us'} or
                not all(math.isfinite(v) for v in row.values()) or
                not row['n'].is_integer() or not row['late'].is_integer() or
                not 0 < row['n'] <= count[name] or
                (row['n'] != count[name] and not (depth and name == key)) or
                not 0 <= row['late'] <= row['n'] or
                not 0 <= row['p50_us'] <= row['p95_us'] <= row['p99_us'] <= row['p100_us']):
            raise ValueError('invalid channel data: '+name)
        row['gap_n'] = count[name] - row['n']
        result[name] = row
    if set(count) != set(result):
        raise ValueError('missing channel')
    return result


def stop(proc):
    if proc and proc.poll() is None:
        proc.kill()
        proc.wait()


def trial(case, seconds, clock='local'):
    for attempt in range(3):
        first = backend.port()
        with socket.socket() as check:
            try:
                check.bind(('127.0.0.1', first + 3))
            except OSError:
                continue
        args = ['127.0.0.1', str(first), str(seconds), *map(str,case), clock]
        host = card = None
        try:
            card = subprocess.Popen([BINARY, 'card', *args], text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            with selectors.DefaultSelector() as wait:
                wait.register(card.stdout, selectors.EVENT_READ)
                if not wait.select(timeout=8):
                    raise TimeoutError('card readiness')
            if card.stdout.readline().strip() != 'READY':
                err = card.stderr.read()
                if attempt < 2 and 'business open' in err:
                    continue
                raise RuntimeError('card init: '+err)
            host = subprocess.Popen([BINARY, 'host', *args], text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            out, err = host.communicate(timeout=seconds+15)
            if host.returncode:
                raise RuntimeError('host: '+err)
            tx, err = card.communicate(timeout=8)
            if card.returncode:
                raise RuntimeError('card: '+err)
            return series(out+tx, case, seconds, clock)
        finally:
            stop(host)
            stop(card)
    raise RuntimeError('no free business ports')


def compile_probe():
    subprocess.run(['g++','-std=c++17','-pthread','-O3','-DNDEBUG',
                    '-Iinclude',SOURCE,'-L'+str(backend.BUILD),'-libcs_v3',
                    '-o',BINARY], check=True)
    if str(backend.BUILD/'libibcs_v3.so') not in backend.output('ldd', BINARY):
        raise RuntimeError('incorrect business library')


def execute(args, folder, env, product):
    if not 3 <= args.seconds <= 600:
        raise ValueError('business duration 3..600s')
    compile_probe()
    raw = {name: [] for name in CASES}
    data = dict(env=env, product=product, mode='business', run_id=folder.name,
                observed_start=telemetry.environment(), commit=backend.output('git','rev-parse','HEAD'),
                library_sha256=backend.digest(backend.BUILD/'libibcs_v3.so'),
                scenario_sha256=backend.digest(SOURCE), driver_sha256=backend.digest(backend.P(__file__)),
                seconds=args.seconds, rounds=profiles.rounds('business'), profiles=CASES)
    def save(name):
        (folder/name).write_text(json.dumps(data,indent=2,allow_nan=False)+'\n')
    save('metadata.json')
    # A second process pair exercises the unsynchronised two-board mode.
    data['split_smoke'] = trial(CASES['mixed60'], 3, 'split')
    for epoch in range(data['rounds']):
        for name in (list(CASES) if epoch%2==0 else list(reversed(CASES))):
            print(epoch+1, name, flush=True)
            result = trial(CASES[name], args.seconds)
            raw[name].append(result)
            with (folder/'trials.jsonl').open('a') as out:
                print(json.dumps([epoch+1, name, result]), file=out)
    medians = {}
    lines = ['# 主控与加速卡业务模拟', '',
             'WSL2 同机双进程。控制和供数为 RTT，回传从发送前计至接收返回。单位 ms，三轮中位数，P99 仅供观察。', '',
             '|场景|控制 P99|任务 P99|回传 P50|回传 P99|超过帧周期 / 交付 / 缺口（三轮合计）|',
             '|---|---:|---:|---:|---:|---:|']
    for name, rows in raw.items():
        summary = {role:{m:statistics.median(row[role][m] for row in rows)
                         for m in rows[0][role]} for role in rows[0]}
        medians[name] = summary
        def cell(role, metric='p99_us'):
            return f'{summary[role][metric]/1000:.3f}' if role in summary else '—'
        totals = ' / '.join(str(int(sum(r['RESULT'][m] for r in rows)))
                            for m in ('late','n','gap_n')) if 'RESULT' in summary else '—'
        lines.append(f"|{name}|{cell('CTRL')}|{cell('JOB')}|{cell('RESULT','p50_us')}|{cell('RESULT')}|{totals}|")
    data.update(raw=raw,cases=medians,verdict='MEASURED',observed_end=telemetry.environment())
    if (backend.output('git','rev-parse','HEAD') != data['commit'] or
        telemetry.product()['sha256'] != product['sha256'] or
        data['library_sha256'] != backend.digest(backend.BUILD/'libibcs_v3.so') or
        data['scenario_sha256'] != backend.digest(SOURCE) or
        data['driver_sha256'] != backend.digest(backend.P(__file__))):
        raise RuntimeError('scenario changed during measurement')
    save('result.json')
    (folder/'report.md').write_text('\n'.join(lines)+'\n')
    print('MEASURED',folder)
    return 0
