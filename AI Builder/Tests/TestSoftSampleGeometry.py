"""Check embedded soft samples, welded topology and through-holes without a GPU."""
from collections import Counter
import json
import math
from pathlib import Path
import struct


def check(path, holes):
    raw = path.read_bytes()
    magic, version, size, n, kind = struct.unpack_from('<4sIII4s', raw)
    assert (magic, version, size, kind) == (b'glTF', 2, len(raw), b'JSON')
    doc = json.loads(raw[20:20+n])
    assert not any('uri' in e for e in doc['images'] + doc['buffers'])
    mat = doc['materials'][0]
    if path.name == 'Jelly.glb':
        assert mat['extras']['engineShadingModel'] == 'Jelly'
        assert len(doc['images']) == 2
        ext = mat['extensions']
        assert .9 < ext['KHR_materials_transmission']['transmissionFactor'] <= 1
        assert ext['KHR_materials_ior']['ior'] == 1.36
        volume = ext['KHR_materials_volume']
        assert min(volume['thicknessFactor'], volume['attenuationDistance']) > 0
        red, green, blue = volume['attenuationColor']
        assert 0 < red < green < blue <= 1
        assert min(ext['KHR_materials_volume_scatter']['multiscatterColor']) > 0
    else:
        assert len(doc['images']) == 3
        assert mat['occlusionTexture']['index'] == mat['pbrMetallicRoughness']['metallicRoughnessTexture']['index']
    def data(i):
        v = doc['bufferViews'][i]
        start = n+28+v['byteOffset']
        return raw[start:start+v['byteLength']]
    for im in doc['images']:
        assert data(im['bufferView']).startswith(bytes.fromhex('89504e470d0a1a0a'))

    # Welding by position is intentional: face UV seams duplicate vertices.
    verts = list(struct.iter_unpack('<3f', data(0)))
    assert all(math.isclose(math.hypot(*v), 1, abs_tol=1e-5) for v in struct.iter_unpack('<3f',data(1)))
    edges = Counter()
    count = 0
    for ids in struct.iter_unpack('<3H', data(3)):
        tri = [verts[i] for i in ids]
        assert len(set(tri)) == 3
        for i in range(3):
            edges[tri[i-1],tri[i]] += 1
        count += 1
    assert all(v == 1 and edges[b,a] == 1 for (a,b),v in edges.items())
    chi = len(set(verts))-len(edges)//2+count
    assert chi == 2-2*holes, chi
    if path.name == 'Sponge.glb':
        assert count == 14756, f'Unexpected sponge triangle count: {count}'
    print(path.name, len(verts), 'vertices', count, 'triangles', holes, 'handles')


if __name__ == '__main__':
    models = Path(__file__).resolve().parents[2]/'Assets/Models/SoftSamples'
    check(models/'Rubber.glb', 0)
    check(models/'Jelly.glb', 0)
    check(models/'Sponge.glb', 2)

