"""NumPy offline regressions for deterministic environment diffuse integration."""
from pathlib import Path
import sys
import struct
import tempfile
import unittest
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'UtilitiesTools'))
import PrefilterEnvironment as prefilter


class DiffuseTests(unittest.TestCase):
    def test_constant_and_partial_cells(self):
        for h, w in ((7, 13), (65, 131), (128, 256)):
            image = np.broadcast_to([.25, 1., 20.], (h, w, 3))
            normals = np.concatenate([prefilter.directions(face, 4) for face in range(6)])
            result = prefilter.diffuse_convolution(image, normals)
            np.testing.assert_allclose(result, np.broadcast_to([.25, 1., 20.], result.shape), rtol=1e-6)

    def test_linear_environment_has_analytic_cosine_integral(self):
        h, w = 128, 256
        theta = (np.arange(h)+.5)*np.pi/h
        phi = ((np.arange(w)+.5)/w-.5)*2*np.pi
        field = 1 + .5*np.sin(theta)[:, None]*np.cos(phi)
        image = np.repeat(field[:, :, None], 3, axis=2)
        normals = np.concatenate([prefilter.directions(face, 8) for face in range(6)])
        result = prefilter.diffuse_convolution(image, normals)
        np.testing.assert_allclose(result[:, 0], 1+normals[:, 0]/3, atol=2e-4)

    def test_bright_texel_energy_is_not_dropped(self):
        h, w = 128, 256
        image = np.zeros((h, w, 3)); image[h//2, w//2] = 10000
        result = prefilter.diffuse_convolution(image, np.array([[1., 0, 0], [-1., 0, 0]]))
        expected = 10000*(np.cos((h//2)*np.pi/h)-np.cos((h//2+1)*np.pi/h))*(2*np.pi/w)/np.pi
        self.assertAlmostEqual(float(result[0, 0])/expected, 1., delta=.003)
        self.assertEqual(float(result[1, 0]), 0.)

    def test_no_sampling_frame_pole_discontinuity(self):
        image = np.zeros((128, 256, 3)); image[38, 53] = 10000
        n = np.array([[np.sqrt(1-z*z), 0, z] for z in (.9989999, .9990001)])
        result = prefilter.diffuse_convolution(image, n)
        self.assertLess(float(np.max(np.abs(result[0]-result[1]))), 1e-4)

    def test_diffuse_replacement_preserves_tail_and_rejects_corruption(self):
        header = struct.pack('<4s5I', b'EIBL', 1, 128, 8, 32, 128)
        diffuse_bytes = 6*32*32*3*4
        tail_size = sum(6*(128>>i)**2*3*4 for i in range(8)) + 128*128*2*4
        tail = (bytes(range(256))*(tail_size//256+1))[:tail_size]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)/'test.ibl'
            path.write_bytes(header+bytes(diffuse_bytes)+tail)
            prefilter.replace_diffuse(np.ones((8, 16, 3)), path)
            changed = path.read_bytes()
            self.assertEqual(changed[:24], header)
            self.assertEqual(changed[24+diffuse_bytes:], tail)
            np.testing.assert_equal(np.frombuffer(changed[24:24+diffuse_bytes], dtype='<f4'), 1.)
            path.write_bytes(b'invalid')
            with self.assertRaises(ValueError):
                prefilter.replace_diffuse(np.ones((8, 16, 3)), path)
            self.assertEqual(path.read_bytes(), b'invalid')


if __name__ == '__main__':
    unittest.main()
