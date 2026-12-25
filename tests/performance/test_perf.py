"""Contract tests for performance grading."""
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "scripts/perf"))
from backend import parse
from profiles import matrix
import runner
from runner import compare, summarize
from compare import grade, validate, delta

class Contract(unittest.TestCase):
    def test_directions(self):
        self.assertEqual(grade(100, 130, 'p50_us'), 'FAIL')
        self.assertEqual(grade(100, 120, 'p99_us'), 'WARN')
        self.assertEqual(grade(100, 60, 'mib_s'), 'FAIL')
        self.assertEqual(grade(100, 140, 'mib_s'), 'PASS')
        self.assertEqual(delta(100, 50), -50)
    def test_comparability(self):
        a = dict(env={'cpu': 'x'}, cases={'a': {}})
        for b in [dict(a, env={}), dict(a, cases={}), {}]:
            with self.assertRaises(ValueError):
                validate(a, b)
    def test_empty(self):
        with self.assertRaises(ValueError):
            validate({}, {})

    def test_limits(self):
        for v in [0, -1, float('nan'), float('inf')]:
            with self.assertRaises(ValueError):
                delta(v, 1)
        self.assertEqual(grade(100,90,'mib_s'), 'PASS')
        self.assertEqual(grade(100,80,'mib_s'), 'WARN')

    def test_matrix(self):
        cases = list(matrix('baseline'))
        self.assertEqual(cases, list(matrix('regression')))
        self.assertEqual(len(cases), len(set(cases)))
        self.assertEqual({c[2:] for c in cases if c[0]=='tcp'},
                         {c[2:] for c in cases if c[0]=='ibcs' and c[1] in ('rpc','stream')})
        self.assertEqual({1,4,16,64}, {c[5] for c in cases if c[5]})

    def test_delivery_and_rejection(self):
        case = ('ibcs','queue',1048576,0,200,4,'rx','pause')
        fields = ' '.join('age_'+s+'_us=5' for s in ('avg','p50','p90','p95','p99','max'))
        data = ('TX count=40 api_p99_us=20 ns=200000000 cpu_pct=3 peak_kib=4\n'
                'RX count=20 recovery_us=0 last=40 ns=250000000 cpu_pct=1 peak_kib=4 '+fields)
        row=parse(data,case)['metrics']
        self.assertEqual(row['gap_pct'],50)
        self.assertEqual(row['mib_s'],80)
        with self.assertRaises(ValueError):
            parse(data,case[:6]+('none','normal'))
        with self.assertRaises(ValueError):
            parse(data.replace('last=40','last=39'),case)
        with self.assertRaises(ValueError):
            parse(data.replace('count=40','count=1'),case)

    def test_anomaly_recheck(self):
        name='ibcs/stream/32/0/500/0/none/normal'
        def result(rates):
            rows=[dict(metrics=dict(mib_s=x,peak_kib=10,cpu_pct=10)) for x in rates]
            return dict(env={'cpu':'test'}, cases=summarize({name:rows}))
        old=result([100]*5)
        self.assertEqual(compare(old,result([60,100,100]))[0][-1], 'PASS')
        self.assertEqual(compare(old,result([60,100,60]))[0][-1], 'FAIL')

    def test_missing_or_inconsistent_evidence(self):
        case=('ibcs','stream',4096,0,500,0,'none','normal')
        name=runner.key(case)
        fields=' '.join('age_'+s+'_us=5' for s in ('avg','p50','p90','p95','p99','max'))
        data=('TX count=400 ns=500000000 cpu_pct=3 peak_kib=4\n'
              'RX count=400 last=400 ns=500000000 cpu_pct=1 peak_kib=4 '+fields)
        row=parse(data,case)
        raw={name:[row]*7}
        baseline=dict(cases=summarize(raw),raw=raw)
        runner.validate_trials(baseline,[case])
        row['RX']['last']=399
        with self.assertRaises(ValueError):
            runner.validate_trials(baseline,[case])
        del row['RX']
        with self.assertRaises(ValueError):
            runner.validate_trials(baseline,[case])

    def test_insufficient_mixed_samples(self):
        case=('ibcs','mixed',4096,0,850,0,'none','normal')
        fields=' '.join('ctrl_'+s+'_us=5' for s in ('avg','p50','p90','p95','p99','max'))
        data=('TX count=400 ns=850000000 cpu_pct=3 peak_kib=4 ctrl_n=4 large_n=3 '+fields+'\n'
              'RX count=400 last=400 ns=850000000 cpu_pct=1 peak_kib=4')
        with self.assertRaises(ValueError):
            parse(data,case)

if __name__ == '__main__':
    unittest.main()
