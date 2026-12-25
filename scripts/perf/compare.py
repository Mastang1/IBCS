"""Pure grading rules. A missing case can never pass."""
import math

LIMITS = {'p50_us': (10, 20), 'p99_us': (15, 30), 'mib_s': (10, 20),
          'cpu_pct': (15, 30), 'peak_kib': (10, 20)}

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
