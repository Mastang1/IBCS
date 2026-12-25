"""Pure grading rules. A missing case can never pass."""
import math

LIMITS = {'p50_us': (10, 20), 'p99_us': (15, 30), 'mib_s': (10, 20),
          'large_p50_us': (10,20), 'large_p99_us': (15,30)}

def delta(old, new):
    if not (math.isfinite(old) and old > 0 and math.isfinite(new) and new >= 0):
        raise ValueError("invalid measurement")
    return (new - old) * 100 / old

def grade(old, new, metric):
    warn, fail = LIMITS[metric]
    change = delta(old, new) * (-1 if metric == 'mib_s' else 1)
    return 'FAIL' if change > fail else 'WARN' if change > warn else 'PASS'

def validate(old, new):
    if not old.get('env') or old['env'] != new.get('env'):
        raise ValueError('environment or benchmark differs')
    if not old.get('cases') or sorted(old['cases']) != sorted(new.get('cases', {})):
        raise ValueError('case set differs')

def confidence(count):
    if count<1000:
        return 'diagnostic'
    return 'trend' if count<10000 else 'strong'


def identity(old,new,requested):
    import re
    for data in (old,new):
        product=data.get('product',{})
        if (not re.fullmatch('[a-f0-9]{40,64}',data.get('commit','')) or
            not re.fullmatch('[a-f0-9]{64}',data.get('library_sha256','')) or
            not re.fullmatch('[a-f0-9]{64}',product.get('sha256','')) or
            not isinstance(product.get('dirty'),bool)):
            raise ValueError('missing build identity')
    if old['product']['dirty']:
        raise ValueError('baseline has modified product inputs')
    if requested=='same':
        if (new['product']['dirty'] or old['product']['sha256']!=new['product']['sha256']
                or any(old[k]!=new[k] for k in ('commit','library_sha256'))):
            raise ValueError('same requires clean product, same commit, sources and library')
    elif requested!='cross':
        raise ValueError('unknown comparison')
    return requested


def diagnostics(old,new):
    """Preserve all drift. Never classify reference noise as a product failure."""
    rows=[]
    for name,current in new['cases'].items():
        stack,kind=name.split('/')[:2]
        if kind=='queue':
            keys=('send_p99_us','p99_us','gap_pct','msg_s','recovery_us')
        elif stack!='ibcs':
            keys=('p50_us','p99_us') if kind=='rpc' else ('mib_s',)
        else:
            keys=('peak_kib','cpu_pct')
        for key in keys:
            base=old['cases'][name][key]
            value=current[key]
            change=delta(base,value) if base else None
            if key=='gap_pct':
                alert=abs(value-base)>5
            else:
                alert=abs(change)>15 if change is not None else value!=0
            rows.append(dict(case=name,metric=key,before=base,after=value,
                             change_pct=change,attention=alert))
    return rows
