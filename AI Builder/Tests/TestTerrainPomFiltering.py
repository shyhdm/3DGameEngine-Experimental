"""POM differential and distance-transition math; no graphics window."""
import math
import unittest

def dot(a,b):return sum(x*y for x,y in zip(a,b))
def gradient(base,ray,dr,depth,g):
    denominator=1+dot(g,ray)
    if denominator<=.05 or not all(map(math.isfinite,g)):return base
    b=[base[i]-depth*dr[i] for i in range(2)]
    result=[b[i]-ray[i]*dot(g,b)/denominator for i in range(2)]
    if not all(map(math.isfinite,result)):return base
    old=math.hypot(*base);new=math.hypot(*result)
    if old<=1e-10 or new<=1e-10:return base
    scale=min(max(new,old*.25),old*8)/new
    t=min(max((denominator-.05)/.15,0),1);confidence=t*t*(3-2*t)
    filtered=tuple(base[i]*(1-confidence)+result[i]*scale*confidence for i in range(2))
    return base if math.hypot(*filtered)<old*.25 else filtered

def fade(distance):
    t=min(max((distance-30)/50,0),1)
    return 1-t*t*(3-2*t)

def fade_state(origin,low,high):
    nearest=math.sqrt(sum((origin[i]-min(max(origin[i],low[i]),high[i]))**2 for i in range(3)))
    furthest=math.sqrt(sum(max(abs(low[i]-origin[i]),abs(high[i]-origin[i]))**2 for i in range(3)))
    mode=0 if nearest>=80 else 1 if furthest<=30 else 2
    return mode,tuple(origin) if mode==2 else (0,0,0)

class FilteringTests(unittest.TestCase):
    def test_differential_matches_independent_intersections(self):
        for g in [(0,0),(.4,-.2),(-.3,.2)]:
            base=(.4,.3);ray=(.2,.1);db=(.002,.0003);dr=(.0004,-.0002)
            def solve(t):
                uv=[base[i]+db[i]*t for i in range(2)]
                r=[ray[i]+dr[i]*t for i in range(2)]
                depth=(.25+dot(g,uv))/(1+dot(g,r))
                return [uv[i]-r[i]*depth for i in range(2)],depth
            _,depth=solve(0);expected=gradient(db,ray,dr,depth,g)
            left,_=solve(-1e-4);right,_=solve(1e-4)
            for i in range(2):self.assertAlmostEqual(expected[i],(right[i]-left[i])/2e-4,places=9)

    def test_zero_height_keeps_original_footprint(self):
        self.assertEqual(gradient((.002,.001),(0,0),(0,0),0,(.3,-.2)),(.002,.001))

    def test_discontinuity_and_nonfinite_slopes_use_base(self):
        base=(.002,.001)
        for g in [(-1,0),(-2,0),(float('nan'),0),(float('inf'),0)]:
            self.assertEqual(gradient(base,(1,0),(.2,0),.5,g),base)

    def test_blending_opposite_differentials_cannot_collapse_filter(self):
        base=(.002,0)
        self.assertEqual(gradient(base,(1,0),(.0045,0),.5,(-.875,0)),base)

    def test_grazing_footprint_is_bounded(self):
        base=(.002,.001);size=math.hypot(*base)
        for slope in [.051,.1,.15,.2,.3,1,5,100]:
            result=gradient(base,(1,0),(.1,.05),.9,(slope-1,0))
            self.assertTrue(all(map(math.isfinite,result)))
            self.assertLessEqual(math.hypot(*result),size*8+1e-10)

    def test_trace_budget_only_grows_for_long_spans(self):
        def budget(base,span,footprint,grazing):
            required=math.ceil(span/max(2*footprint,1e-6))
            limit=min(96 if grazing else 32,math.ceil(base*1.5))
            return max(base,min(max(required,8),limit))
        self.assertEqual(budget(20,.01,.001,False),20)
        self.assertEqual(budget(20,.1,.001,False),30)
        self.assertEqual(budget(20,10,.001,False),30)
        self.assertEqual(budget(60,10,.001,True),90)
        self.assertEqual(budget(60,0,.001,True),60)

    def test_camera_and_shadow_share_distance_curve(self):
        values=[fade(i) for i in range(101)]
        self.assertEqual(values[:31],[1]*31)
        self.assertEqual(values[80:],[0]*21)
        self.assertTrue(all(a>=b for a,b in zip(values,values[1:])))
        self.assertAlmostEqual(fade(55),.5)

    def test_near_and_far_cache_reuse_but_teleport_invalidates(self):
        low=(-4,0,-4);high=(4,0,4)
        self.assertEqual(fade_state((0,2,0),low,high),fade_state((.25,2,0),low,high))
        self.assertEqual(fade_state((100,2,0),low,high),fade_state((101,2,0),low,high))
        self.assertNotEqual(fade_state((0,2,0),low,high),fade_state((100,2,0),low,high))
        self.assertNotEqual(fade_state((40,2,0),low,high),fade_state((40.25,2,0),low,high))

if __name__=='__main__':unittest.main()
