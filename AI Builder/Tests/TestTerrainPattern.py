"""Check stochastic terrain patch continuity and rotated normal transforms without a GPU."""
import math
import unittest


def weights(x,y):
    a,b=math.floor(x),math.floor(y);u,v=x-a,y-b
    if u+v<1:points=[(a,b),(a+1,b),(a,b+1)];values=[1-u-v,u,v]
    else:points=[(a+1,b+1),(a,b+1),(a+1,b)];values=[u+v-1,1-u,1-v]
    values=[max(w,0)**8 for w in values];total=sum(values)
    return {p:w/total for p,w in zip(points,values) if w>0}


class PatternTests(unittest.TestCase):
    def test_normalized_nonnegative_weights(self):
        for x in range(-41,42):
            for y in range(-41,42):
                w=weights(x/7,y/11)
                self.assertAlmostEqual(sum(w.values()),1)
                self.assertTrue(all(0<=v<=1 for v in w.values()))

    def test_shared_edges_and_negative_coordinates(self):
        def close(a,b):
            self.assertLess(sum(abs(a.get(k,0)-b.get(k,0)) for k in a.keys()|b.keys()),.0001)
        e=1e-7
        for cell in range(-12,13):
            for t in [.01,.17,.49,.5,.83,.99]:
                close(weights(cell-e,t),weights(cell+e,t))
                close(weights(t,cell-e),weights(t,cell+e))
                close(weights(cell+t,1-t-e),weights(cell+t,1-t+e))

    def test_rotated_normals_use_inverse_rotation(self):
        n=(.3,-.4)
        for scale in [.85,1,1.15]:
            for turn in range(4):
                c,s=math.cos(turn*math.pi/2)*scale,math.sin(turn*math.pi/2)*scale
                mapped=(c*n[0]-s*n[1],s*n[0]+c*n[1])
                restored=((c*mapped[0]+s*mapped[1])/(scale*scale),(-s*mapped[0]+c*mapped[1])/(scale*scale))
                self.assertAlmostEqual(restored[0],n[0]);self.assertAlmostEqual(restored[1],n[1])

if __name__=='__main__':unittest.main()
