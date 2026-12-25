"""Agent entry point behind verify.sh --perf."""
import argparse
import telemetry
import profiles
import backend
import compare as grading
import datetime
import fcntl
import json
import pathlib
import re
import statistics
import sys
import traceback

from backend import OUT, BUILD, P, build, digest, output, run, derive
from profiles import matrix
from compare import validate, grade, delta

def key(case):
    return '/'.join(map(str,case))

def summarize(raw):
    result={}
    for name,rows in raw.items():
        result[name]={k:statistics.median(r['metrics'][k] for r in rows)
                      for k in rows[0]['metrics']}
    return result

def validate_trials(report, cases):
    raw=report['raw']
    if set(raw)!=set(map(key,cases)):
        raise ValueError('inconsistent trial set')
    for case in cases:
        trials=raw[key(case)]
        if len(trials)!=profiles.rounds('baseline'):
            raise ValueError('incomplete baseline')
        for row in trials:
            if not row.get('TX') or not row.get('RX') or derive(row,case)!=row:
                raise ValueError(f'inconsistent trial {case}')
    if report['cases']!=summarize(raw):
        raise ValueError('inconsistent aggregate')

def save(path,data):
    path.write_text(json.dumps(data,ensure_ascii=False,indent=2,allow_nan=False)+'\n')

def metrics(name):
    if not name.startswith('ibcs/'):
        return []
    kind=name.split('/')[1]
    return {'rpc':['p50_us','p99_us'],'stream':['mib_s'],
            'mixed':['p50_us','p99_us','mib_s','large_p50_us','large_p99_us']}.get(kind,[])

def compare(old,report):
    validate(old,report)
    changes=[]
    for name,row in report['cases'].items():
        for metric in metrics(name):
            if 'p99' in metric:
                counter='large_sampled_n' if metric.startswith('large') else 'latency_sampled_n'
                if min(t['metrics'][counter] for r in (old,report) for t in r['raw'][name])<1000:
                    report.setdefault('diagnostic_only',[]).append([name,metric,'n<1000'])
                    continue
            base=old['cases'][name][metric]
            changes.append([name,metric,base,row[metric],delta(base,row[metric]),grade(base,row[metric],metric)])
    if not changes:
        raise ValueError('no comparisons')
    return changes

def render(report,folder):
    lines=['# IBCS · WSL2 TCP 回环与 Fast DDS UDP 回环','',
           f"版本 {report['commit']} · {report['mode']} · {report['verdict']}",'',
           '各轮中位数。RPC 为 RTT，Stream 和队列为已交付帧龄，混合负载为控制 RTT。'
           'MiB/s 按 RPC 请求加响应或实际收到的 Stream 字节计算。CPU 按两进程相加，100% 为一核。','',
           '|栈/场景/字节/回复/ms/深度/丢旧端/节奏|延迟观测/保留|P99 等级|P50 μs|P99 μs|条/s|MiB/s|缺口 %|CPU %|',
           '|---|---:|---:|---:|---:|---:|---:|---:|']
    for name,r in report['cases'].items():
        lines.append(f"|{name}|{r['latency_observed_n']:.0f}/{r['latency_sampled_n']:.0f}|{grading.confidence(min(t['metrics']['latency_sampled_n'] for t in report['raw'][name]))}|{r['p50_us']:.2f}|{r['p99_us']:.0f}|{r['msg_s']:.1f}|{r['mib_s']:.2f}|{r['gap_pct']:.3f}|{r['cpu_pct']:.1f}|")
    if any(k.startswith('tcp/') for k in report['cases']):
        lines+=['','## 同载荷回环对照','','RPC 列为 P50 RTT 倍数，Stream 列为接收吞吐百分比。','',
                '|用例|IBCS / TCP|IBCS / ZeroMQ|IBCS − TCP|IBCS − ZeroMQ|','|---|---:|---:|---:|---:|']
        for name,r in report['cases'].items():
            if name.startswith('tcp/'):
                rpc='/rpc/' in name
                metric='p50_us' if rpc else 'mib_s'
                val=report['cases']['ibcs'+name[3:]][metric]
                def ratio(base):
                    num=val/base[metric]
                    return f'{num:.2f}×' if rpc else f'{num:.1%}'
                lines.append(f"|{name[4:]}|{ratio(r)}|{ratio(report['cases']['zmq'+name[3:]])}|{val-r[metric]:+.2f}|{val-report['cases']['zmq'+name[3:]][metric]:+.2f}|")
    if report.get('changes'):
        lines+=['','|用例|指标|基线|本轮|变化|判定|','|---|---|---:|---:|---:|---|']
        for name,m,x,y,d,g in report['changes']:
            lines.append(f'|{name}|{m}|{x:.2f}|{y:.2f}|{d:+.1f}%|{g}|')
    lines+=['','## 混合负载及资源','']
    for name,row in report['cases'].items():
        if '/mixed/' in name:
            lines.append(f"大 RPC 样本 {row['large_n']:.0f}，P50 {row['large_p50_us']:.1f} μs，P99 {row['large_p99_us']:.0f} μs。")
        if '/soak/' in name:
            snap=report['raw'][name][0]['resources']
            for side in ('TX','RX'):
                values=[s[side]['rss_kib']/1024 for s in snap]
                lines.append(f"{side} RSS 范围 {min(values):.1f} 至 {max(values):.1f} MiB，{len(snap)} 组快照。")
    if 'changes' in report:
        lines+=['','候选与回归的各轮范围见 result.json 的 ranges。P99 每轮至少 1000 个保留样本才评分。','',
                '## 诊断项变化（不影响退出码）','','|用例|指标|基线|当前|变化量|','|---|---|---:|---:|---:|']
        for row in report['diagnostics']:
            if row['attention']:
                lines.append(f"|{row['case']}|{row['metric']}|{row['before']:.2f}|{row['after']:.2f}|{row['after']-row['before']:+.2f}|")
    (folder/'report.md').write_text('\n'.join(lines)+'\n')

def execute(args,folder):
    # Source distributions have no Git history. Measurement and baseline
    # commands still require provenance, the build-only probe does not.
    if args.profile=='self-check':
        build()
        return 0
    product=telemetry.product()
    if args.profile=='baseline' and product['dirty']:
        raise ValueError('cannot establish baseline from dirty product sources')
    env=build()
    if args.profile=='business':
        import business
        return business.execute(args,folder,env,product)
    cases=list(matrix(args.profile,args.seconds,args.size,args.rate))
    raw={key(c):[] for c in cases}
    report=dict(env=env,mode=args.profile,commit=output('git','rev-parse','HEAD'),
                changes_in_tree=output('git','status','--short','--','src','include','CMakeLists.txt','cmake','third_party','tests/performance','scripts/perf'),
                library_sha256=digest(BUILD/'libibcs_v3.so'),run_id=folder.name,
                cases={},raw=raw,verdict='MEASURED')
    report.update(product=product,benchmark_sha256=backend.fingerprint(),
                  observed_start=telemetry.environment(),rounds=profiles.rounds(args.profile))
    if not cases:
        raise ValueError('empty matrix')
    old=None
    if args.profile=='regression':
        old=json.loads(args.reference.read_text())
        validate(old,dict(env=env,cases=raw))
        if old.get('mode')!='baseline' or old.get('verdict')!='CANDIDATE':
            raise ValueError('not a baseline collection')
        validate_trials(old,cases)
        report['comparison']=grading.identity(old,report,args.comparison)
        report['reference']=str(args.reference)
        report['reference_sha256']=digest(args.reference)
        report['reference_commit']=old['commit']
        report['reference_library']=old['library_sha256']
    save(folder/'metadata.json', report)
    rounds=report['rounds']
    def measure(group,epoch):
        for i,case in enumerate(group):
            label=key(case)
            print(epoch,i+1,len(group),label,flush=True)
            record=run(case,folder/'resources.jsonl')
            raw[label].append(record)
            with (folder/'trials.jsonl').open('a') as f:
                print(json.dumps([epoch,label,record]), file=f)
        report['cases']=summarize(raw)
    for epoch in range(rounds):
        measure(cases if epoch%2==0 else cases[::-1],epoch+1)
    report['observed_end']=telemetry.environment()
    if (digest(BUILD/'libibcs_v3.so')!=report['library_sha256'] or
        telemetry.product()['sha256']!=product['sha256'] or
        backend.fingerprint()!=report['benchmark_sha256'] or
        output('git','rev-parse','HEAD')!=report['commit']):
        raise ValueError('inputs changed during run')
    report['ranges']={k:{m:[min(t['metrics'][m] for t in rows),
                            max(t['metrics'][m] for t in rows)]
                         for m in rows[0]['metrics']} for k,rows in raw.items()}
    if args.profile=='baseline':
        validate_trials(report,cases)
        report['verdict']='CANDIDATE'
    if old:
        report['diagnostics']=grading.diagnostics(old,report)
        report['reference_ranges']=old['ranges']
        report['changes']=compare(old,report)
        report['verdict']=max((row[-1] for row in report['changes']),key=['PASS','WARN','FAIL'].index)
    render(report,folder)
    save(folder/'result.json',report)
    print(report['verdict'],folder,flush=True)
    return {'FAIL':1,'WARN':3}.get(report['verdict'],0)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('profile',choices='quick full rpc stream queue mixed soak baseline regression self-check business'.split())
    parser.add_argument('--duration',default=None)
    parser.add_argument('--reference',type=pathlib.Path)
    parser.add_argument('--comparison',choices=('same','cross'))
    parser.add_argument('--size',type=profiles.size_bytes)
    parser.add_argument('--rate')
    args=parser.parse_args()
    if args.profile!='regression' and args.comparison:
        parser.error('comparison only for regression')
    args.comparison=args.comparison or 'same'
    if args.profile!='soak' and (args.size is not None or args.rate is not None):
        parser.error('size/rate only for soak')
    args.size=args.size or 4096
    if args.rate not in (None,'max') and not re.fullmatch('[1-9][0-9]{0,5}',args.rate):
        parser.error('rate must be max or a positive integer up to 999999 Hz')
    args.rate=0 if args.rate in (None,'max') else int(args.rate)
    if args.profile not in ('soak','business') and args.duration or args.profile!='regression' and args.reference:
        parser.error('profile/option mismatch')
    match=re.fullmatch(r'([1-9][0-9]*)([smh])',args.duration or ('12s' if args.profile=='business' else '10m'))
    if not match:
        parser.error('duration: 10m, 1h or 8h')
    args.seconds=int(match[1])*dict(s=1,m=60,h=3600)[match[2]]
    if args.profile=='soak' and (args.seconds<3 or (args.rate and args.rate*args.seconds<3)):
        parser.error('soak minimum 3s')
    if args.seconds>86400:
        parser.error('maximum 24h')
    args.reference=args.reference or P('evidence/performance/baselines/wsl-v3.json')
    OUT.mkdir(parents=True,exist_ok=True)
    with (OUT/'active.lock').open('a') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        folder=OUT/'reports'/(datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')+'-'+args.profile)
        folder.mkdir(parents=True)
        print('REPORT',folder,flush=True)
        try:
            return execute(args,folder)
        except Exception as exc:
            (folder/'failure.txt').write_text(traceback.format_exc())
            traceback.print_exc()
            return 2 if isinstance(exc,(FileNotFoundError,ValueError,KeyError)) else 1

if __name__=='__main__':
    sys.exit(main())
