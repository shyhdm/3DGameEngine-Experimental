"""Check the baked linear RGB atlas and receiver layout without a GL context."""
from pathlib import Path
root = Path(__file__).resolve().parents[2]
data = (root/'Assets/Shaders/Raster/LocalCaustics.rgb').read_bytes()
side = 320
stride = side*4*3
assert len(data) == 4*side*stride

def tile(n):
    offset = n//4*side*stride + n%4*side*3
    return b''.join(data[i:i+side*3] for i in range(offset,offset+side*stride,stride))

cuts = [tile(i) for i in range(12)]
assert len(set(cuts)) == 12
for image in cuts:
    assert all(max(image[i::3]) > 40 for i in range(3))
    assert image[::3] != image[2::3]
gel = tile(12)
assert max(gel[::3]) > 150 and max(gel[1::3]) > 65
for image in cuts+[gel]:
    assert not any(image[:side*3]+image[-side*3:])
    for row in range(0,len(image),side*3):
        assert not any(image[row:row+3]+image[row+side*3-3:row+side*3])
print("PASS 12 distinct spectral maps, jelly flux and contact mask, black tile borders")
