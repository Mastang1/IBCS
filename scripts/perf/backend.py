"""WSL-only builds and independent pairs. No product-internal entry points."""
import time
import telemetry
from telemetry import normal
import math
import hashlib
import os
import pathlib
import platform
import random
import signal
import socket
import subprocess as sp

P = pathlib.Path
ROOT = P.cwd()
OUT = ROOT / 'build/performance'
BUILD = OUT / 'release'
TEST = P('tests/performance')
ROS = P('/opt/ros/humble')
PREFIX = os.environ.get('HOST_DEPS', '')
DEPS = P(PREFIX) if PREFIX else BUILD / '_deps/prefix'
DDS = (ROS / 'include/fastrtps/fastdds/dds/topic/TopicDataType.hpp').exists()

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def output(*cmd):
    return sp.check_output(cmd, text=True).strip()

def build():
    if 'microsoft' not in platform.release().lower():
        raise RuntimeError('requires WSL2')
    if PREFIX and not (DEPS / 'lib/libzmq.so').exists():
        raise FileNotFoundError('HOST_DEPS/lib/libzmq.so')
    os.environ.pop('LD_PRELOAD', None)
    sp.run(['cmake','-S','.', '-B',BUILD,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',
            '-DIBCS_BUILD_TESTS=OFF',f'-DCMAKE_PREFIX_PATH={PREFIX}',
            '-UIBCS_MAX_MESSAGE_BYTES','-UIBCS_SNDHWM','-UIBCS_RCVHWM',
            '-UIBCS_DEFAULT_TIMEOUT_MS','-UIBCS_RESULT_PREFER_LATEST'],check=True)
    sp.run(['cmake','--build',BUILD,'--target','ibcs','-j4'],check=True)
    cmd=['g++','-std=c++17','-O3','-DNDEBUG','-pthread','-Iinclude',f'-I{DEPS}/include',
         TEST/'main.cpp',TEST/'link.cpp',f'-L{BUILD}',f'-L{DEPS}/lib','-libcs_v3','-lzmq']
    if DDS:
        cmd += ['-DIBCS_PERF_DDS',f'-I{ROS}/include/fastrtps',f'-I{ROS}/include/fastcdr',
                TEST/'dds.cpp',f'-L{ROS}/lib','-lfastrtps','-lfastcdr']
    sp.run(cmd+['-o',BUILD/'pair'],check=True)
    os.environ['LD_LIBRARY_PATH'] = f'{BUILD}:{DEPS}/lib:{ROS}/lib'
    sp.run([BUILD/'pair','--self-test'],check=True,timeout=8)
    linked = output('ldd', BUILD/'pair')
    for path in (BUILD/'libibcs_v3.so', DEPS/'lib/libzmq.so'):
        if str(path) not in linked:
            raise RuntimeError(linked)
    cpu=next(s.split(':',1)[1].strip() for s in P('/proc/cpuinfo').read_text().splitlines()
             if s.startswith('model name'))

    return dict(protocol='ibcs-loop-v3.0',arch=platform.machine(),cpu=cpu,cores=len(os.sched_getaffinity(0)),kernel=platform.release(),
                distro=next(s for s in P('/etc/os-release').read_text().splitlines() if s.startswith('PRETTY_NAME')),
                gcc=output('g++','-dumpfullversion'),mode='Release',config=hashlib.sha256(normal(P('include/ibcs_config.h').read_bytes())).hexdigest(),
                zmq=(DEPS/'lib/libzmq.so').resolve().name,libzmq_sha=digest(DEPS/'lib/libzmq.so'),
                dds=(ROS/'lib/libfastrtps.so').resolve().name if DDS else None,
                dds_sha=digest(ROS/'lib/libfastrtps.so') if DDS else None)

def port():
    for _ in range(40):
        start=random.randint(20000,49000)
        try:
            for n in range(3):
                with socket.socket() as s:
                    s.bind(('127.0.0.1',start+n))
            return start
        except OSError:
            continue
    raise RuntimeError('no free loopback ports')

def parse(data, case):
    stack,mode,size,reply,ms,depth,drop,pace=case
    records={}
    for line in data.splitlines():
        role,*fields=line.split()
        if role not in ('TX','RX') or role in records:
            raise ValueError(line)
        records[role]={k:float(v) for k,v in (s.split('=') for s in fields)}
    return derive(records,case)

def derive(records,case):
    stack,mode,size,reply,ms,depth,drop,pace=case
    tx,rx=records['TX'],records['RX']
    for rec in (tx,rx):
        if any(not math.isfinite(v) or v<0 for v in rec.values()):
            raise ValueError('invalid counters')
    if tx['count']<2 or tx['ns']<ms*1000000:
        raise ValueError('insufficient sender samples')
    if not (reply and stack=='ibcs'):
        if (rx['last']!=tx['count'] or rx['count']<=0 or rx['count']>tx['count']
            or (drop=='none' and rx['count']!=tx['count'])):
            raise ValueError('delivery mismatch')
    if mode=='mixed' and min(tx['large_n'],tx['ctrl_n'])<100:
        raise ValueError('missing concurrent load')
    result=tx if reply else rx
    rate=result['count']*1e9/result['ns']
    stats=dict(n=result['count'],msg_s=rate,mib_s=rate*(size+reply)/1048576,
               gap_pct=100*(1-result['count']/tx['count']),
               cpu_pct=tx['cpu_pct']+rx['cpu_pct'],peak_kib=tx['peak_kib']+rx['peak_kib'])
    stats['latency_n']=tx['ctrl_n'] if mode=='mixed' else result['count']
    src = tx if mode=='mixed' else result
    prefix = 'ctrl_' if mode=='mixed' else 'api_' if reply else 'age_'
    for q in ('avg','p50','p90','p95','p99','max'):
        stats[q+'_us']=src[prefix+q+'_us']
    stats['latency_observed_n']=stats.pop('latency_n')
    stats['latency_sampled_n']=src.get(prefix+'sampled_n',stats['latency_observed_n'])
    if stats['latency_sampled_n']!=min(2000000,stats['latency_observed_n']):
        raise ValueError('sample accounting')
    if mode=='mixed':
        stats.update({k:tx[k] for k in ('large_n','large_p50_us','large_p99_us','large_sampled_n')})
        if stats['large_sampled_n']!=min(stats['large_n'],2000000):
            raise ValueError('mixed samples')
    if mode=='queue':
        stats.update(send_p99_us=tx['api_p99_us'],recovery_us=rx['recovery_us'])
    if mode=='soak' and pace.startswith('hz') and tx['count']!=int(pace[2:])*ms//1000:
        raise ValueError('paced count')
    return dict(metrics=stats,TX=tx,RX=rx)


def fingerprint():
    sources=sorted([*TEST.glob('*.cpp'), *TEST.glob('*.hpp'), *P('scripts/perf').glob('*.py')])
    return hashlib.sha256(''.join(map(digest,sources)).encode()).hexdigest()


def windows(err, count, total):
    rows=[]
    previous=0
    for line in err.splitlines():
        if line.startswith('WINDOW '):
            end,span,n,worst,rss=map(int,line.split()[1:])
            if span<=0 or n<=0 or end!=previous+span or worst<0 or rss<=0:
                raise ValueError('invalid soak interval')
            previous=end
            rows.append(dict(second=end/1e9, span_ns=span, msg_s=n*1e9/span,
                             n=n,max_us=worst/1000,rx_kib=rss))
    if sum(x['n'] for x in rows)!=count or abs(previous-total)>max(1,total*1e-9):
        raise ValueError('incomplete soak windows')
    return rows


def collect(proc, case, log):
    start=time.monotonic()
    end=start+case[4]/1000+18
    samples=[]
    while True:
        left=end-time.monotonic()
        if left<=0:
            raise TimeoutError(str(case))
        try:
            data,err=proc.communicate(timeout=min(1,left) if case[1]=='soak' else left)
            return data,err,samples
        except sp.TimeoutExpired:
            if case[1]=='soak':
                item=telemetry.snapshot(proc.pid,start,samples[-1] if samples else None)
                if item:
                    samples.append(item)
                    if log:
                        import json
                        with log.open('a') as file:
                            print(json.dumps(item),file=file)


def run(case, log=None):
    for attempt in range(3):
        cmd=[BUILD/'pair',*case[:2],str(port()),*map(str,case[2:])]
        proc=sp.Popen(cmd,stdout=sp.PIPE,stderr=sp.PIPE,text=True,start_new_session=True)
        try:
            data,err,samples=collect(proc,case,log)
            if proc.returncode:
                if attempt<2 and not samples and ('bind' in err or 'zmq setup' in err):
                    print('endpoint setup retry',cmd[3],err,flush=True)
                    continue
                raise RuntimeError(f'{case} exit={proc.returncode} {err} {data}')
            row=parse(data,case)
            for key in ('api_sampled_n','count'):
                if key not in row['TX']:
                    raise ValueError('missing TX statistic')
            if not case[3] and 'age_sampled_n' not in row['RX']:
                raise ValueError('missing RX samples')
            if case[1]=='soak':
                row['windows']=windows(err,row['RX']['count'],row['RX']['ns'])
                if len(samples)<max(1,case[4]//2000):
                    raise ValueError('missing resource samples')
                row['resources']=samples
            return row
        finally:
            if proc.poll() is None or proc.returncode:
                try:
                    os.killpg(proc.pid,signal.SIGKILL)
                except ProcessLookupError:
                    pass
                proc.wait()
