"""Reject inconsistent role summaries and verify resource trend diagnostics."""
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'scripts/perf'))
import business
from audit import resource_trend


def record(role, n):
    return f'{role} n={n} late=0 p50_us=1 p95_us=2 p99_us=3 p100_us=4\n'


class Directed(unittest.TestCase):
    def setUp(self):
        self.lines = ''.join(record(k, n) for k, n in [
            ('CTRL',60),('CTRL_WAKE',60),('JOB',90),('JOB_WAKE',90),('TX_WAKE',180)])

    def test_gap_policy(self):
        data = self.lines + record('RESULT',179)
        self.assertRaises(ValueError,business.series,data,business.CASES['pause60'],3)
        result = business.series(data,business.CASES['latest60'],3)
        self.assertEqual(result['RESULT']['gap_n'],1)

    def test_missing_and_duplicate(self):
        case = business.CASES['mixed60']
        self.assertRaises(ValueError,business.series,self.lines,case,3)
        self.assertRaises(ValueError,business.series,self.lines+record('RESULT',180)*2,case,3)
        self.assertRaises(ValueError,business.series,self.lines+record('RESULT',180).replace('p99_us=3','p99_us=9'),case,3)

    def test_split(self):
        case = business.CASES['mixed60']
        self.assertRaises(ValueError,business.series,self.lines+record('RESULT',180),case,3,'split')
        business.series(self.lines+record('INTERVAL',180),case,3,'split')

    def test_invalid_data(self):
        for item in ('inf','4.5'):
            line = record('RESULT',180).replace('p100_us=4','p100_us=inf') if item=='inf' else record('RESULT',4.5)
            self.assertRaises(ValueError,business.series,self.lines+line,business.CASES['latest60'],3)

    def test_memory_trend(self):
        def series(step):
            return [dict(second=i+1,TX=dict(pid=10, rss_kib=8000+i*step,
                                             fds=4, threads=3)) for i in range(120)]
        self.assertEqual(resource_trend(series(0),'TX')['attention'],False)
        self.assertEqual(resource_trend(series(0)[:30],'TX')['attention'],None)
        self.assertEqual(resource_trend(series(128),'TX')['attention'],True)
        data = series(0)
        data[-1]['TX']['fds'] += 1
        self.assertTrue(resource_trend(data,'TX')['attention'])
        data[-1]['second'] = 1
        self.assertRaises(ValueError,resource_trend,data,'TX')
