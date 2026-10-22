"""Check continuity and moment preservation of terrain stochastic blending."""
import math
import random
import unittest


def pattern(x,y):
    a,b=x-.57735026919*y,1.15470053838*y
    ix,iy=math.floor(a),math.floor(b);a,b=a-ix,b-iy
    if a+b<1:
        cells=[(ix,iy),(ix+1,iy),(ix,iy+1)];w=[1-a-b,a,b]
    else:
        cells=[(ix+1,iy+1),(ix,iy+1),(ix+1,iy)];w=[a+b-1,1-a,1-b]
    w=[v*v for v in w];total=sum(w);w=[v/total for v in w]
    return cells,w,1/math.sqrt(sum(v*v for v in w))


class PatternTests(unittest.TestCase):
    def test_convex_weights_and_bounded_compensation(self):
        for x in range(-50,51):
            for y in range(-30,31):
                _,w,k=pattern(x*.13,y*.17)
                self.assertAlmostEqual(sum(w),1)
                self.assertGreaterEqual(min(w),0)
                self.assertGreaterEqual(k,1-1e-12)
                self.assertLessEqual(k,math.sqrt(3)+1e-12)

    def test_mean_and_variance_do_not_depend_on_cell_position(self):
        # Independent equal-variance inputs: exact mean and variance, no random tolerance.
        for x,y in [(0,0),(.13,.27),(.5,.5),(17.31,-42.7)]:
            _,w,k=pattern(x,y)
            mean=0.62
            self.assertAlmostEqual(mean+sum(v*(mean-mean) for v in w)*k,mean)
            self.assertAlmostEqual(sum((v*k)**2 for v in w),1)

    def test_random_samples_keep_contrast(self):
        rng=random.Random(173)
        for x,y in [(0,0),(.13,.27),(.5,.5)]:
            _,w,k=pattern(x,y)
            values=[sum(v*rng.gauss(0,1) for v in w)*k for _ in range(20000)]
            mean=sum(values)/len(values)
            variance=sum((v-mean)**2 for v in values)/len(values)
            self.assertLess(abs(mean),.03)
            self.assertLess(abs(variance-1),.04)

    def test_shared_edges_have_identical_contributions(self):
        def contributions(x,y):
            cells,w,k=pattern(x,y)
            return {cell:weight*k for cell,weight in zip(cells,w)}
        # Inverse skew maps grid coordinates back to texture space.
        for ix in range(-4,5):
            for iy in range(-4,5):
                for f in [.13,.4,.83]:
                    for a,b,da,db in [(ix,iy+f,1e-7,0),(ix+f,iy,0,1e-7),(ix+f,iy+1-f,1e-7,1e-7)]:
                        def inv(u,v):return u+.5*v,v/1.15470053838
                        left=contributions(*inv(a-da,b-db));right=contributions(*inv(a+da,b+db))
                        for cell in set(left)|set(right):
                            self.assertLess(abs(left.get(cell,0)-right.get(cell,0)),3e-6)

    def test_rotated_normal_gradient_matches_height(self):
        # For h(R*uv), the world slope is transpose(R)*gradient(h).
        for angle in [0,math.pi/2,math.pi,3*math.pi/2]:
            c,s=math.cos(angle),math.sin(angle)
            x,y=.31,.57
            def height(x,y):return math.sin(c*x-s*y)+.3*math.cos(s*x+c*y)
            qx,qy=c*x-s*y,s*x+c*y
            gx,gy=math.cos(qx),-.3*math.sin(qy)
            expected=(c*gx+s*gy,-s*gx+c*gy)
            e=1e-5
            self.assertAlmostEqual(expected[0],(height(x+e,y)-height(x-e,y))/(2*e),places=8)
            self.assertAlmostEqual(expected[1],(height(x,y+e)-height(x,y-e))/(2*e),places=8)


if __name__=='__main__':unittest.main()
