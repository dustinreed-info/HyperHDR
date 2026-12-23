import unittest
from piccap_report import STAGES, summarize


def frame(i=60, **values):
    row = dict(deliveries=i, framerate=60, overBudgetLast60=6, uiReadsLast60=60,
               alphaChecksLast60=60, transparentLast60=60, waitAverageUs=500)
    for name in STAGES:
        row[name + 'AverageUs'] = 50
    row.update(alphaAverageUs=8000)
    return {**row, **values}


class PicCapReport(unittest.TestCase):
    def test_work(self):
        result = summarize([frame(), frame(), frame(120), frame(60)])
        self.assertEqual(result['repeatedPolls'], 1)
        self.assertEqual(result['counterResets'], 1)
        group = result['groups']['Fully transparent overlays']
        self.assertEqual(group['samples'], 3)
        self.assertEqual(group['largestStage'], 'alpha')
        self.assertEqual(group['medianMs']['total'], 8.35)
        self.assertEqual(group['sampledOverBudgetPct'], 10)

    def test_split(self):
        result = summarize([frame(), frame(120, transparentLast60=1),
                            frame(180, uiReadsLast60=0, alphaChecksLast60=0, transparentLast60=0),
                            frame(240, alphaChecksLast60=0, transparentLast60=0), frame(300, isRunning=False)])
        self.assertEqual(result['inactivePolls'], 1)
        self.assertEqual(len(result['groups']), 4)

    def test_bad_status(self):
        for invalid in [dict(alphaChecksLast60=12), dict(framerate=-1), dict(returnValue=False),
                        dict(transparentLast60=-1), dict(overBudgetLast60=61)]:
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                summarize([frame(**invalid)])

    def test_history(self):
        before = frame(longestGapUs=16660)
        trigger = frame(120, longestGapUs=102000, framerate=18.58, waitAverageUs=35000)
        history = dict(events=2, trigger=1, windows=[before, trigger, before])
        result = summarize([frame(lastSlowdown=history)])
        entry = result['lastRecordedSlowdown']['windows'][1]
        self.assertEqual((entry['offset'], entry['fps'], entry['largestStage']), (0,18.58,'wait'))
        self.assertEqual(entry['longestGapMs'], 102)
        for bad in (dict(history, trigger=True), dict(history, trigger=3),
                    dict(history, windows=[before]), dict(history, windows=[before, 0])):
            with self.assertRaises(ValueError):
                summarize([frame(lastSlowdown=bad)])
