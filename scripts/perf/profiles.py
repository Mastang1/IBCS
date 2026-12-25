"""Fixed message sizes include the benchmark header."""
from backend import DDS

import re


def rounds(name):
    return {'baseline':7,'regression':3,'full':5,'business':3}.get(name,1)


def size_bytes(text):
    match = re.fullmatch(r'([1-9][0-9]*)(B|KiB|MiB)?', text)
    if not match:
        raise ValueError('use 4096, 4KiB or 4MiB')
    size = int(match[1]) * {None:1,'B':1,'KiB':1024,'MiB':1048576}[match[2]]
    if not 32 <= size <= 4194304:
        raise ValueError('size outside 32 B .. 4 MiB')
    return size


def matrix(name, seconds=600, size=4096, rate=0):
    common = name in ('quick','full','baseline','regression')
    brief = name=='quick'
    if common or name=='rpc':
        for a,b in [(32,32),(64,1024),(1024,1024),(65536,1024),(1048576,4096),(4194304,4096)]:
            if brief and a not in (32,1048576):
                continue
            for stack in ['tcp','zmq','ibcs']+(['dds'] if DDS and a<=4096 else []):
                yield (stack,'rpc',a,b,500 if a<1048576 else 850,0,'none','normal')
    if common or name=='stream':
        for a in (32,256,1024,4096,65536,262144,1048576,4194304):
            if brief and a not in (4096,1048576):
                continue
            for stack in ['tcp','zmq','ibcs']+(['dds'] if DDS and a<=4096 else []):
                yield (stack,'stream',a,0,500,0,'none','normal')
    if common or name=='queue':
        for a in ([4096] if brief else [32,4096,1048576]):
            for pace in (['pause'] if brief else ['normal','slow','pause']):
                yield ('ibcs','queue',a,0,200,0,'none',pace)
                for side in (['both'] if brief else ['tx','rx','both']):
                    for depth in ([4] if brief or a!=4096 or pace!='pause' else [1,4,16,64]):
                        yield ('ibcs','queue',a,0,200,depth,side,pace)
    if common or name=='mixed':
        yield ('ibcs','mixed',4096,0,850,0,'none','normal')
    if name=='soak':
        yield ('ibcs','soak',size,0,seconds*1000,0,'none',f'hz{rate}' if rate else 'normal')
