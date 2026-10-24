"""Check boundary hills stay at the four map edges and form distinct smooth peaks."""
from pathlib import Path
import importlib.util,unittest,math
p=Path(__file__).resolve().parents[2]/'UtilitiesTools/GenerateBoundaryHills.py'
spec=importlib.util.spec_from_file_location('boundary_hills',p);hills=importlib.util.module_from_spec(spec);spec.loader.exec_module(hills)
class BoundaryTests(unittest.TestCase):
    def setUp(self):self.sides=hills.make_hills(33280,33280)
    def h(self,x,z):return hills.height(x,z,33280,33280,self.sides)
    def test_central_area_untouched(self):
        for x in range(-14000,14001,1000):
            for z in range(-14000,14001,1000):self.assertEqual(self.h(x,z),0)
    def test_all_four_sides_have_individual_peaks(self):
        for side,(_,row) in enumerate(self.sides):
            peaks=[]
            for hill in row[2:-2]:
                across=16640-hill['inset'];x,z=(across,hill['along']) if side==0 else (-across,hill['along']) if side==1 else (hill['along'],across) if side==2 else (hill['along'],-across)
                peak=self.h(x,z);peaks.append(peak);self.assertGreater(peak,(270,120,30)[hill['layer']]);self.assertLess(peak,655.35)
            self.assertGreater(max(peaks)-min(peaks),25)
    def test_heights_are_deterministic_and_slopes_are_bounded(self):
        self.assertEqual(self.sides,hills.make_hills(33280,33280))
        for x in range(-17000,17001,250):
            for z in (-16500,-15800,15800,16500):
                a=self.h(x,z);self.assertTrue(math.isfinite(a));self.assertGreaterEqual(a,0);self.assertLess(a,655.35)
                self.assertLess(abs(self.h(x+1,z)-a),3.0)
    def test_inner_foot_has_no_step(self):
        for side in range(4):
            x,z=(14540,0) if side==0 else (-14540,0) if side==1 else (0,14540) if side==2 else (0,-14540)
            self.assertEqual(self.h(x,z),0)
if __name__=='__main__':unittest.main()
