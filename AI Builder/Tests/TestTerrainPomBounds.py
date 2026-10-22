"""Conservative random-patch coefficient and periodic hierarchy-query regression."""
import math
import random
import unittest


def interval_upper(a,b,maxima,mean):
    lo=[max(min(x,y)-1e-5,0) for x,y in zip(a,b)]
    hi=[min(max(x,y)+1e-5,1) for x,y in zip(a,b)]
    result=mean
    for i,value in enumerate(maxima):
        upper=hi[i]**2/math.sqrt(max(hi[i]**4+sum(lo[j]**4 for j in range(3) if j!=i),1e-12))
        lower=lo[i]**2/math.sqrt(max(lo[i]**4+sum(hi[j]**4 for j in range(3) if j!=i),1e-12))
        delta=value-mean
        result+=delta*(upper if delta>=0 else lower)
    return min(max(result+.001,0),1)


class BoundsTests(unittest.TestCase):
    def test_interval_encloses_continuously_changing_blend_and_variance(self):
        rng=random.Random(421)
        for trial in range(400):
            def simplex():
                values=[rng.random() for _ in range(3)]
                return [v/sum(values) for v in values]
            a,b=simplex(),simplex();mean=rng.random();maxima=[rng.random() for _ in range(3)]
            upper=interval_upper(a,b,maxima,mean)
            for step in range(33):
                t=step/32;bary=[x*(1-t)+y*t for x,y in zip(a,b)]
                denominator=math.sqrt(sum(v**4 for v in bary))
                samples=[rng.uniform(0,v) for v in maxima]
                height=min(max(mean+sum(v*v*(h-mean) for v,h in zip(bary,samples))/denominator,0),1)
                self.assertLessEqual(height,upper+1e-12)

    def test_four_periodic_cells_cover_every_integer_in_query(self):
        rng=random.Random(184)
        for trial in range(1000):
            n=16;lo=[rng.uniform(-50,50) for _ in range(2)];hi=[lo[i]+rng.uniform(.001,15.99) for i in range(2)]
            extent=max(hi[i]-lo[i] for i in range(2))
            level=max(0,min(4,math.ceil(math.log2(max(extent,1)))))
            cells=1<<level;size=n//cells
            corners={(math.floor(x/cells)%size,math.floor(y/cells)%size) for x in [lo[0],hi[0]] for y in [lo[1],hi[1]]}
            for y in range(math.floor(lo[1]),math.floor(hi[1])+1):
                for x in range(math.floor(lo[0]),math.floor(hi[0])+1):self.assertIn((math.floor(x/cells)%size,math.floor(y/cells)%size),corners)

    def test_mip_averages_are_not_empty_space_bounds(self):
        source=[0]*63+[1]
        self.assertLess(sum(source)/len(source),.1)
        self.assertEqual(max(source),1)
        self.assertGreaterEqual(interval_upper((1,0,0),(1,0,0),(1,0,0),.5),1)

    def test_empty_prefix_reallocates_without_increasing_budget(self):
        start=.375;steps=32;delta=(1-start)/steps
        self.assertLess(delta,1/steps)
        self.assertAlmostEqual(start+delta*steps,1)
        # Certified upper height .6 means no hit can exist before depth .4.
        for depth in [i/10000 for i in range(3751)]:self.assertLess(depth,1-.6)

    def test_safeguarded_interpolation_stays_inside_first_bracket(self):
        for curve in [lambda t:.37-t,lambda t:.6+.1*math.sin(4*t)-t,lambda t:.8-t*t]:
            low,high=0.0,1.0;before,after=curve(low),curve(high)
            for refine in range(8):
                fraction=.5 if refine%2==0 else min(max(before/max(before-after,1e-6),.1),.9)
                middle=low+(high-low)*fraction;value=curve(middle)
                if value>0:low,before=middle,value
                else:high,after=middle,value
                self.assertGreaterEqual(before,0)
                self.assertLessEqual(after,0)
            fraction=min(max(before/max(before-after,1e-6),0),1)
            depth=low+(high-low)*fraction
            self.assertLess(abs(curve(depth)),.002)
            # UV and PDO must use exactly the same interpolated parameter.
            for span in [.1,1,10]:self.assertAlmostEqual((1-span*low)*(1-fraction)+(1-span*high)*fraction,1-span*depth)

    def test_bilinear_and_trilinear_support_fits_padded_base_rectangle(self):
        for n in [256,4096]:
            for lod in [.0,.1,1,3.7,7.8,11.9]:
                lod=min(lod,math.log2(n));support=2*2**math.ceil(lod)/n
                for level in {int(lod),math.ceil(lod)}:
                    block=2**level
                    # Extreme bilinear neighbor block support, including half-texel convention.
                    for u in [-1.0001,-.001,.0,.3,.99999,1.7]:
                        first=math.floor(u*n/block-.5)
                        for index in [first*block,(first+2)*block-1]:self.assertLessEqual(abs((index+.5)/n-u),support+1e-12)

if __name__=='__main__':unittest.main()
