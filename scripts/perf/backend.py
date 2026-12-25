"""WSL-only builds and independent pairs. No product-internal entry points."""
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
DEPS = P(os.environ.get('HOST_DEPS', P.home() / 'ibcs-deps/host'))
DDS = (ROS / 'include/fastrtps/fastdds/dds/topic/TopicDataType.hpp').exists()

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def output(*cmd):
    return sp.check_output(cmd, text=True).strip()

def build():
    if 'microsoft' not in platform.release().lower():
        raise RuntimeError('requires WSL2')
    if not (DEPS / 'lib/libzmq.so').exists():
        raise FileNotFoundError('HOST_DEPS/lib/libzmq.so')
    os.environ.pop('LD_PRELOAD', None)
    os.environ['LD_LIBRARY_PATH'] = f'{BUILD}:{DEPS}/lib:{ROS}/lib'
    sp.run(['cmake','-S','.', '-B',BUILD,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',
            '-DIBCS_BUILD_TESTS=OFF',f'-DCMAKE_PREFIX_PATH={DEPS}',
            '-UIBCS_MAX_MESSAGE_BYTES','-UIBCS_SNDHWM','-UIBCS_RCVHWM',
            '-UIBCS_DEFAULT_TIMEOUT_MS','-UIBCS_RESULT_PREFER_LATEST'],check=True)
    sp.run(['cmake','--build',BUILD,'--target','ibcs','-j4'],check=True)
    cmd=['g++','-std=c++17','-O3','-DNDEBUG','-pthread','-Iinclude',f'-I{DEPS}/include',
         TEST/'main.cpp',TEST/'link.cpp',f'-L{BUILD}',f'-L{DEPS}/lib','-libcs_v3','-lzmq']
    if DDS:
        cmd += ['-DIBCS_PERF_DDS',f'-I{ROS}/include/fastrtps',f'-I{ROS}/include/fastcdr',
                TEST/'dds.cpp',f'-L{ROS}/lib','-lfastrtps','-lfastcdr']
    sp.run(cmd+['-o',BUILD/'pair'],check=True)
    linked = output('ldd', BUILD/'pair')
    for path in (BUILD/'libibcs_v3.so', DEPS/'lib/libzmq.so'):
        if str(path) not in linked:
            raise RuntimeError(linked)
    cpu=next(s.split(':',1)[1].strip() for s in P('/proc/cpuinfo').read_text().splitlines()
             if s.startswith('model name'))
    sources=sorted([*TEST.glob('*.cpp'), *TEST.glob('*.hpp'), *P('scripts/perf').glob('*.py')])
    return dict(cpu=cpu,cores=len(os.sched_getaffinity(0)),kernel=platform.release(),
                distro=next(s for s in P('/etc/os-release').read_text().splitlines() if s.startswith('PRETTY_NAME')),
                gcc=output('g++','-dumpfullversion'),mode='Release',config=digest(P('include/ibcs_config.h')),
                zmq=(DEPS/'lib/libzmq.so').resolve().name,libzmq_sha=digest(DEPS/'lib/libzmq.so'),
                dds=(ROS/'lib/libfastrtps.so').resolve().name if DDS else None,
                benchmark=hashlib.sha256(''.join(map(digest,sources)).encode()).hexdigest())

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
    if mode in ('rpc','stream') and tx['count']<100:
        raise ValueError('insufficient for P99')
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
    return dict(metrics=stats,TX=tx,RX=rx)

def run(case):
    cmd=[BUILD/'pair',*case[:2],str(port()),*map(str,case[2:])]
    proc=sp.Popen(cmd,stdout=sp.PIPE,stderr=sp.PIPE,text=True,start_new_session=True)
    try:
        data,err=proc.communicate(timeout=case[4]/1000+18)
        if proc.returncode:
            raise RuntimeError(f'{case} exit={proc.returncode} {err} {data}')
        row=parse(data,case)
        if case[1]=='soak':
            windows=[]
            for line in err.splitlines():
                if line.startswith('WINDOW '):
                    end,span,n,worst,rss=map(int,line.split()[1:])
                    windows.append(dict(second=end/1e9, msg_s=n*1e9/span,
                                        n=n,max_us=worst/1000,rx_kib=rss))
            if sum(x['n'] for x in windows)!=row['RX']['count']:
                raise ValueError('incomplete soak windows')
            row['windows']=windows
        return row
    finally:
        if proc.poll() is None or proc.returncode:
            try:
                os.killpg(proc.pid,signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait()
