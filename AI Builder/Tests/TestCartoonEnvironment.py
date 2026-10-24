"""Validate authored RGBE assets against their separate approved source images."""
from pathlib import Path
import sys,unittest,tempfile
import numpy as np
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'UtilitiesTools'))
import BuildCartoonEnvironment as build
from PrefilterEnvironment import read_hdr
class CartoonEnvironmentTests(unittest.TestCase):
    def test_actual_separate_sources(self):
        env=ROOT/'Assets/Environments/SpongeBob';values=[]
        for name in ('spongebob','spongebob-sky'):
            with self.subTest(name=name):
                source=env/(name+'-panorama.png' if name=='spongebob' else name+'.png')
                authored=build.radiance(source);actual=read_hdr(env/(name+'.hdr'))
                self.assertEqual(actual.shape,authored.shape)
                self.assertTrue(np.isfinite(actual).all());self.assertGreater(actual.max(),1);self.assertLessEqual(actual.max(),2)
                np.testing.assert_allclose(actual,authored,atol=1/64,rtol=0)
                np.testing.assert_array_equal(actual[:,0],actual[:,-1])
                np.testing.assert_array_equal(actual[0],np.broadcast_to(actual[0,0],actual[0].shape))
                np.testing.assert_array_equal(actual[-1],np.broadcast_to(actual[-1,0],actual[-1].shape))
                # Invert the shader's Reinhard+sRGB display path, away from boundary filtering.
                c=actual*.5;display=np.where(c<=.0031308,c*12.92,1.055*np.maximum(c,0)**(1/2.4)-.055)
                original=np.asarray(Image.open(source).convert('RGB'))/255
                if name=='spongebob-sky': # Only sky is displayed; RGBE shares an exponent across channels.
                    error=np.abs(display[20:-20,40:-40]-original[20:-20,40:-40]);self.assertLess(float(error.mean()),.005);self.assertLessEqual(float(error.max()),float(1.055*(1/128)**(1/2.4)-.055)+1e-6) # RGBE peak=2 gives a 1/64 radiance quantum, or 1/128 before display.
                values.append(actual)
        self.assertEqual(len(values),2)
        self.assertGreater(float(np.abs(values[0]-values[1]).mean()),.1)
    def test_reject_non_panorama(self):
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/'square.png';Image.new('RGB',(16,16)).save(path)
            with self.assertRaises(ValueError):build.radiance(path)
if __name__=='__main__':unittest.main()
