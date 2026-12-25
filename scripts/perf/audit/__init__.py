"""Read a completed soak and summarize steady-state observations."""
import json
import pathlib
import statistics
import sys


def resource_trend(samples, side):
    if (not samples or any(b['second'] <= a['second'] for a,b in zip(samples,samples[1:]))
            or len({s[side]['pid'] for s in samples}) != 1):
        raise ValueError('missing or unordered resource samples')
    rows = [s[side] for s in samples if s['second'] > 20]
    if len(rows) < 60:
        return dict(attention=None, samples=len(rows))
    parts = [rows[len(rows)*i//3:len(rows)*(i+1)//3] for i in range(3)]
    rss = [statistics.median(r['rss_kib'] for r in block) for block in parts]
    spans = {k:[min(r[k] for r in rows),max(r[k] for r in rows)]
             for k in ('threads','fds','rss_kib')}
    sustained = rss[0] < rss[1] < rss[2] and rss[2]-rss[0] > 4096
    return dict(samples=len(rows), median_rss_kib=rss, ranges=spans,
                attention=sustained or any(spans[k][0]!=spans[k][1] for k in ('threads','fds')))


def main():
    import argparse
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--run',type=pathlib.Path,required=True)
    folder = p.parse_args().run
    data = json.loads((folder/'result.json').read_text())
    if data['mode']!='soak' or data['verdict']!='MEASURED' or len(data['raw'])!=1:
        raise ValueError('expected one completed soak')
    row, = next(iter(data['raw'].values()))
    samples = row['resources']
    if (samples != [json.loads(s) for s in (folder/'resources.jsonl').read_text().splitlines()]
            or sum(w['n'] for w in row['windows']) != row['RX']['count']
            or row['TX']['count']!=row['RX']['count']):
        raise ValueError('resource or delivery mismatch')
    result = {s:resource_trend(samples,s) for s in ('TX','RX')}
    print(json.dumps(dict(run_id=data['run_id'],roles=result),indent=2))
    return 0


if __name__=='__main__':
    try:
        sys.exit(main())
    except (OSError,KeyError,TypeError,ValueError) as exc:
        print(exc,file=sys.stderr)
        sys.exit(2)
