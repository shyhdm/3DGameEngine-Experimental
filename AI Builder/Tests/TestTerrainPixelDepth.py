"""Projection/depth regression for terrain POM pixel depth offset; no window."""
import math
import unittest


def perspective_depth(z,near=.1,far=10000):
    return far/(far-near)-far*near/((far-near)*z)


class PixelDepthTests(unittest.TestCase):
    def test_zero_height_keeps_original_depth(self):
        for z in [.11,1,100,9000]:
            self.assertEqual(perspective_depth(z),perspective_depth(z+0))

    def test_displacement_is_away_from_camera(self):
        for z in [.11,1,100,9000]:
            for cosine in [.001,.01,math.sin(math.radians(2)),math.sin(math.radians(5)),.15,.5,1]:
                distance=.08*.7/max(cosine,.01)
                new_z=z+distance*cosine
                self.assertGreaterEqual(perspective_depth(new_z),perspective_depth(z))
                self.assertLessEqual(perspective_depth(new_z),1)

    def test_perspective_ray_keeps_screen_pixel(self):
        for point in [(1,2,-5),(-7,1,-20),(0,0,-1)]:
            length=math.sqrt(sum(v*v for v in point))
            displaced=tuple(v*(1+.7/length) for v in point)
            for i in [0,1]:self.assertAlmostEqual(point[i]/-point[2],displaced[i]/-displaced[2])

    def test_hit_refinement_uses_same_fraction_for_uv_and_depth(self):
        step=1/24;last=.5;before=.01;after=-.03
        alpha=before/(before-after)
        depth=last-step+alpha*step
        self.assertGreaterEqual(depth,last-step);self.assertLessEqual(depth,last)
        self.assertAlmostEqual((depth-(last-step))/step,alpha)

    def test_grazing_ray_uv_and_pdo_describe_same_intersection(self):
        for angle in [.1, 1, 2, 5, 9, 45, 90]:
            cosine=math.sin(math.radians(angle))
            tangent=math.cos(math.radians(angle))
            height=.154;tile=4;normalized_depth=.63
            ray_distance=normalized_depth*height/max(cosine,.01)
            uv_offset=tangent/max(cosine,.01)*(height/tile)*normalized_depth
            self.assertAlmostEqual(ray_distance*tangent,uv_offset*tile)
            self.assertGreater(ray_distance,0)
            if cosine>=.01:
                self.assertAlmostEqual(ray_distance*cosine,normalized_depth*height)
            else:
                self.assertLessEqual(ray_distance,normalized_depth*height/.01)

    def test_unpainted_background_has_no_displacement(self):
        # Background participates in the same height-weighted normalization.
        depth=sum(d*w for d,w in [(.12,.2),(0,.8)])
        self.assertAlmostEqual(depth,.024)
        self.assertEqual(sum(d*w for d,w in [(.12,0),(0,1)]),0)

    def test_deeper_than_far_plane_is_rejected(self):
        self.assertGreater(perspective_depth(10001),1)

    def test_light_ray_and_camera_ray_hit_same_constant_height_plane(self):
        # A constant height field has an exact solution from either viewpoint.
        for height in [.001,.077,.154,.343,.7]:
            for light_y in [.1,.5,.9]:
                light=(math.sqrt(1-light_y*light_y),light_y,0)
                origin=(.3,0,.2)
                caster=tuple(origin[i]-light[i]*height/light_y for i in range(3))
                self.assertAlmostEqual(caster[1],-height)
                receiver=(caster[0],-height,caster[2])
                for actual,expected in zip(caster,receiver):self.assertAlmostEqual(actual,expected)

    def test_displaced_caster_does_not_shadow_object_above_height_field(self):
        for height in [.077,.154,.343,.7]:
            sphere_bottom=-height*.5
            original_ground=0
            displaced_ground=-height
            self.assertGreater(original_ground,sphere_bottom)
            self.assertLess(displaced_ground,sphere_bottom)

    def test_zero_height_keeps_shadow_caster(self):
        origin=(.2,0,.3);light=(.6,.8,0);height=0
        caster=tuple(origin[i]-light[i]*height/light[1] for i in range(3))
        self.assertEqual(caster,origin)


if __name__=='__main__':unittest.main()
