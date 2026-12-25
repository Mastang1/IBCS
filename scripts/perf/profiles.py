"""Fixed message sizes include the benchmark header."""
from backend import DDS

def matrix(name, seconds=600):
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
        yield ('ibcs','soak',4096,0,seconds*1000,0,'none','normal')
