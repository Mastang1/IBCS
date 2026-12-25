"""Agent entry point behind verify.sh --perf."""
import argparse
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
        if len(trials)!=5:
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
            'mixed':['p50_us','p99_us','mib_s']}.get(kind,[]) + (
            ['cpu_pct','peak_kib'] if kind in ('rpc','stream','mixed') else [])

def compare(old,report):
    validate(old,report)
    changes=[]
    for name,row in report['cases'].items():
        for metric in metrics(name):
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
           '|栈/场景/字节/回复/ms/深度/丢旧端/节奏|样本数|P50 μs|P99 μs|条/s|MiB/s|缺口 %|CPU %|',
           '|---|---:|---:|---:|---:|---:|---:|---:|']
    for name,r in report['cases'].items():
        lines.append(f"|{name}|{r['n']:.0f}|{r['p50_us']:.2f}|{r['p99_us']:.2f}|{r['msg_s']:.1f}|{r['mib_s']:.2f}|{r['gap_pct']:.3f}|{r['cpu_pct']:.1f}|")
    if any(k.startswith('tcp/') for k in report['cases']):
        lines+=['','## 同载荷回环对照','','RPC 列为 P50 RTT 倍数，Stream 列为接收吞吐百分比。','',
                '|用例|IBCS / TCP|IBCS / ZeroMQ|','|---|---:|---:|']
        for name,r in report['cases'].items():
            if name.startswith('tcp/'):
                rpc='/rpc/' in name
                metric='p50_us' if rpc else 'mib_s'
                val=report['cases']['ibcs'+name[3:]][metric]
                def ratio(base):
                    num=val/base[metric]
                    return f'{num:.2f}×' if rpc else f'{num:.1%}'
                lines.append(f"|{name[4:]}|{ratio(r)}|{ratio(report['cases']['zmq'+name[3:]])}|")
    if report.get('changes'):
        lines+=['','|用例|指标|基线|本轮|变化|判定|','|---|---|---:|---:|---:|---|']
        for name,m,x,y,d,g in report['changes']:
            lines.append(f'|{name}|{m}|{x:.2f}|{y:.2f}|{d:+.1f}%|{g}|')
    (folder/'report.md').write_text('\n'.join(lines)+'\n')

def execute(args,folder):
    env=build()
    cases=list(matrix(args.profile,args.seconds))
    raw={key(c):[] for c in cases}
    report=dict(env=env,mode=args.profile,commit=output('git','rev-parse','HEAD'),
                changes_in_tree=output('git','status','--short','--','src','include','CMakeLists.txt','tests/performance','scripts/perf'),
                library_sha256=digest(BUILD/'libibcs_v3.so'),run_id=folder.name,
                cases={},raw=raw,verdict='MEASURED')
    if not cases:
        raise ValueError('empty matrix')
    old=None
    if args.profile=='regression':
        old=json.loads(args.reference.read_text())
        validate(old,dict(env=env,cases=raw))
        if old.get('mode')!='baseline' or old.get('verdict')!='CANDIDATE':
            raise ValueError('not a baseline collection')
        validate_trials(old,cases)
        report['reference']=str(args.reference)
    save(folder/'metadata.json', report)
    rounds=5 if args.profile=='baseline' else 3 if args.profile=='full' else 1
    def measure(group,epoch):
        for i,case in enumerate(group):
            label=key(case)
            print(epoch,i+1,len(group),label,flush=True)
            record=run(case)
            raw[label].append(record)
            with (folder/'trials.jsonl').open('a') as f:
                print(json.dumps([epoch,label,record]), file=f)
        report['cases']=summarize(raw)
    for epoch in range(rounds):
        measure(cases if epoch%2==0 else cases[::-1],epoch+1)
    if args.profile=='baseline':
        validate_trials(report,cases)
        report['verdict']='CANDIDATE'
    if old:
        first=compare(old,report)
        suspect={item[0] for item in first if item[-1]!='PASS'}
        if suspect:
            for epoch in (2,3):
                measure([c for c in cases if key(c) in suspect],epoch)
        report['changes']=compare(old,report)
        report['verdict']=max((row[-1] for row in report['changes']),key=['PASS','WARN','FAIL'].index)
    render(report,folder)
    save(folder/'result.json',report)
    print(report['verdict'],folder,flush=True)
    return {'FAIL':1,'WARN':3}.get(report['verdict'],0)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('profile',choices='quick full rpc stream queue mixed soak baseline regression'.split())
    parser.add_argument('--duration',default=None)
    parser.add_argument('--reference',type=pathlib.Path)
    args=parser.parse_args()
    if args.profile!='soak' and args.duration or args.profile!='regression' and args.reference:
        parser.error('profile/option mismatch')
    match=re.fullmatch(r'([1-9][0-9]*)([smh])',args.duration or '10m')
    if not match:
        parser.error('duration: 10m, 1h or 8h')
    args.seconds=int(match[1])*dict(s=1,m=60,h=3600)[match[2]]
    if args.seconds>86400:
        parser.error('maximum 24h')
    args.reference=args.reference or P('evidence/performance/baselines/wsl.json')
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
