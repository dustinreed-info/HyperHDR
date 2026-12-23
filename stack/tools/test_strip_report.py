import unittest
import copy
from strip_report import summarize

def frame(i):
    bins = [0, 70*i, 0, 0, 0]
    stage = dict(n=70*i, bins=bins)
    delivery = dict(shown=70*i, cleared=0, ready=125*i, coalesced=55*i,
                    pending=False, ageBins=bins)
    ddp = dict(format='RGBW64', fallback=False, drop=0, bounds=[2,8,16,50], callback=stage,
               locked=stage, present=stage, delivery=delivery)
    return dict(supported=True, live=True, lm='DDP', sampleMs=i*1000, ageMs=999, cacheAge=10, uptime=i,
                shows=130*i, ddp=ddp, more=False, buses=[
        dict(index=0, type=30, start=0, length=2, wireUs=80, phases=8, scale=255,
             sums=[10, 0, 2, 4]),
        dict(index=2, type=32, start=2, length=4, wireUs=200, phases=4, scale=204,
             sums=[0, 0, 0, 3, 9])])

class ReportTest(unittest.TestCase):
    def setUp(self):
        self.rows = list(map(frame, range(1, 5)))

    def test_buses(self):
        data = summarize(self.rows)
        a, b = data['outputs']
        self.assertEqual(data['refreshesPerSecond'], 130)
        self.assertEqual(a['meanCode'], dict(R=5, G=0, B=1, W=2))
        self.assertEqual(b['meanCode']['CW'], 2.25)
        self.assertEqual(b['coolShareOfWhitePct'], 75)
        self.assertEqual(b['minimumScalePct'], 80)
        self.assertEqual(b['limitedSamples'], 4)
        window, = data['ddpWindows']
        for k,v in dict(seconds=3, handoffP95UpperMs=8, freshPerSecond=70,
                        replacedPct=44, replaced=165).items():
            self.assertEqual(window[k], v)

    def test_silence_and_no_mapping(self):
        for rec in self.rows:
            rec['live'] = False
            rec['more'] = True
            rec['buses'][0].pop('sums')
            rec['buses'][1]['sums'] = [0]*5
        data = summarize(self.rows)
        self.assertTrue(data['moreOutputs'])
        self.assertNotIn('meanCode', data['outputs'][0])
        self.assertIsNone(data['outputs'][1]['coolShareOfWhitePct'])
        self.assertEqual(data['ddpWindows'], [])
        self.assertIsNone(summarize(self.rows[:1])['refreshesPerSecond'])

    def test_age_correction(self):
        self.rows[-1].update(cacheAge=110, ageMs=599)
        a, = summarize(self.rows)['ddpWindows']
        self.assertEqual(a['seconds'], 2.5)
        self.assertEqual(a['freshPerSecond'], 84)

    def test_splits(self):
        for update in [dict(cacheAge=350), dict(ddp={}), dict(live=False), dict(lm='')]:
            with self.subTest(update=update):
                rows = copy.deepcopy(self.rows)
                rows[1].update(update)
                part, = summarize(rows)['ddpWindows']
                self.assertEqual(part['seconds'],1)
        for item in self.rows[2:]:
            item['ddp']['format']='RGB48'
        self.assertEqual([w['format'] for w in summarize(self.rows)['ddpWindows']],['RGBW64','RGB48'])

    def test_changed_hardware(self):
        for change in [dict(sums=[1,2,3]), dict(sums=[0,0,0,511]), dict(length=3),dict(type=1),
                       dict(phases=5),dict(index=-1),dict(length=0),dict(scale=256),dict(scale=True)]:
            with self.subTest(change=change), self.assertRaises(ValueError):
                rows = copy.deepcopy(self.rows)
                rows[1]['buses'][0].update(change)
                summarize(rows)

    def test_reset(self):
        for change in [dict(sampleMs=0),dict(shows=0),dict(ageMs=3001),dict(supported=False),dict(buses=[])]:
            with self.subTest(change=change),self.assertRaises(ValueError):
                rows = copy.deepcopy(self.rows)
                rows[1].update(change)
                summarize(rows)
