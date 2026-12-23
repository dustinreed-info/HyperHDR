"""Offline timing export tests, including optional controller samples."""
import unittest
from preview_report import summarize


class TimingReport(unittest.TestCase):
    def setUp(self):
        self.sample = dict(at=0, result='painted')
        self.report = dict(samples=[self.sample])
        self.window = dict(fresh=66, input=60, sent=125, offsetMs=-5, durationMs=1010,
                           replaced=56, rapid=44, sampleAgeMs=100, busy=10, paced=0)

    def test_legacy(self):
        self.assertEqual(summarize(self.report)['delivery'], {})

    def test_window(self):
        self.sample['delivery'] = self.window
        result = summarize(self.report)['delivery']
        self.assertEqual(result['medianFreshPerSecond'], 66)
        self.assertEqual(result['rapid'], 44)
        self.assertEqual(result['maxAbsOffsetMs'], 5)

    def test_older_receiver(self):
        self.sample['delivery'] = dict(self.window, rapid=None)
        self.assertIsNone(summarize(self.report)['delivery']['rapid'])

    def test_adaptive(self):
        self.sample.update(bufferMs=89, delivery=dict(self.window, priorityWrites=3))
        self.report['samples'].append(dict(at=1, result='skipped', bufferMs=120,
                                           delivery=dict(self.window, priorityWrites=1)))
        result = summarize(self.report)
        self.assertEqual(result['delivery']['priorityWrites'], 4)
        self.assertEqual(result['bufferMs']['p95'], 120)
        del self.sample['delivery']['priorityWrites']
        self.assertIsNone(summarize(self.report)['delivery']['priorityWrites'])

    def test_buffer_limits(self):
        for value in (-1, 151, False, 2.5):
            with self.subTest(value=value), self.assertRaises(ValueError):
                self.sample['bufferMs'] = value
                summarize(self.report)

    def test_invalid(self):
        for key, value in [('queueRuns50', -1), ('queueRuns50', True), ('priorityWrites', -1), ('priorityWrites', True), ('rapid', 57), ('replaced', False), ('durationMs', 99),
                           ('fresh', -1), ('offsetMs', 151), ('offsetMs', -151), ('sampleAgeMs', 2501)]:
            with self.subTest(field=key, value=value), self.assertRaises(ValueError):
                self.sample['delivery'] = dict(self.window, **{key: value})
                summarize(self.report)

    def test_queue_samples(self):
        self.sample['delivery'] = dict(self.window, queueRuns50=2)
        self.assertEqual(summarize(self.report)['delivery']['queueRuns50'], 2)
        self.sample['delivery'] = self.window
        self.assertIsNone(summarize(self.report)['delivery']['queueRuns50'])
