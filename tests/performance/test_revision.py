"""Regression contracts for the second generation harness."""
import copy
import unittest
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "scripts/perf"))
import backend
import runner
import compare
import profiles


class Revision(unittest.TestCase):
    def test_counts(self):
        self.assertEqual([profiles.rounds(p) for p in
                          ('quick', 'regression', 'full', 'baseline')], [1, 3, 5, 7])

    def test_thresholds(self):
        self.assertEqual(compare.confidence(314),'diagnostic')
        self.assertEqual(compare.confidence(1000),'trend')
        self.assertEqual(compare.confidence(10000),'strong')
        self.assertNotIn('peak_kib',runner.metrics('ibcs/stream/'))
        self.assertIn('large_p50_us',runner.metrics('ibcs/mixed/'))

    def test_paced(self):
        self.assertEqual(list(profiles.matrix('soak',10,4194304,30)),
                         [('ibcs','soak',4194304,0,10000,0,'none','hz30')])
        self.assertEqual(profiles.size_bytes('4MiB'),4194304)
        for text in ('31','5MiB','0','nan','-4096'):
            with self.assertRaises(ValueError):
                profiles.size_bytes(text)

    def test_window_missing(self):
        self.assertRaises(ValueError,backend.windows,'WINDOW 12 12 3 1 1',4,12)
        self.assertRaises(ValueError,backend.windows,'WINDOW 12 9 4 1 1',4,12)

    def test_source(self):
        self.assertEqual(backend.normal(b'a\r\nb'),b'a\nb')
        self.assertNotEqual(backend.normal(b'a \r\nb'),b'a\nb')

    def test_product_modes(self):
        old=dict(commit='a'*40,library_sha256='a'*64,product={'dirty':False,'sha256':'b'*64})
        self.assertEqual(compare.identity(old,old,'same'),'same')
        new=dict(old,commit='b'*40,library_sha256='c'*64)
        self.assertRaises(ValueError,compare.identity,old,new,'same')
        self.assertEqual(compare.identity(old,new,'cross'),'cross')
        self.assertRaises(ValueError,compare.identity,old,dict(old,product={'dirty':True}),'same')

    def test_tampered_aggregate(self):
        case=('ibcs','stream',4096,0,500,0,'none','normal')
        name=runner.key(case)
        fields=' '.join('age_'+s+'_us=5' for s in ('avg','p50','p90','p95','p99','max'))
        row=backend.parse(('TX count=400 ns=500000000 cpu_pct=3 peak_kib=4\n'
                           'RX count=400 last=400 ns=500000000 cpu_pct=1 peak_kib=4 '+fields),case)
        raw={name:[row]*7}
        base=dict(cases=runner.summarize(raw),raw=raw)
        runner.validate_trials(base,[case])
        changed=copy.deepcopy(base)
        changed['cases'][name]['mib_s']+=1
        self.assertRaisesRegex(ValueError,'aggregate',runner.validate_trials,changed,[case])
        raw[name].pop()
        self.assertRaises(ValueError,runner.validate_trials,base,[case])


if __name__=='__main__':
    unittest.main()
