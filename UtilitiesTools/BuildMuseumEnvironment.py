"""Encode the neutral matte gradient skybox and approved white museum interior IBL as separate linear HDR panoramas.

Lighting design follows GIA Reinitz et al. (2001): directed light and distinct
light/dark boundaries, rather than a uniformly bright diffuse hemisphere.
Requires NumPy and Pillow. Artwork is AI generated; HDR source energy is authored, not measured.
"""
from pathlib import Path
import argparse
import numpy as np


def encode_channel(values):
    data = bytearray()
    i = 0
    while i < len(values):
        run = 1
        while i+run < len(values) and run < 127 and values[i+run] == values[i]:
            run += 1
        if run >= 4:
            data.extend((128+run, int(values[i])))
            i += run
            continue
        start = i
        i += run
        while i < len(values) and i-start < 128:
            if i+3 < len(values) and values[i] == values[i+1] == values[i+2] == values[i+3]:
                break
            i += 1
        i = min(i, start+128)
        data.append(i-start)
        data.extend(values[start:i].tobytes())
    return data


def image_radiance(path, width, lighting):
    """Encode approved artwork as linear radiance, with authored emitter energy.

    The source is an AI-generated LDR panorama, not a measured bracketed HDRI.
    Bright compact ceiling features receive artistic (not measured) radiance.
    Visible sky and IBL intentionally use different user-approved generated panoramas.
    """
    from PIL import Image, ImageFilter
    image = Image.open(path).convert('RGB').resize((width, width//2), Image.Resampling.LANCZOS)
    srgb = np.asarray(image, dtype=np.float32)/255
    linear = np.where(srgb <= .04045, srgb/12.92, ((srgb+.055)/1.055)**2.4)
    if not lighting:
        # Inverse of the skybox's display Reinhard operator preserves the artwork.
        return np.minimum(linear/np.maximum(1-linear, .02), 50).astype(np.float32)
    gray = image.convert('L')
    luminance = np.asarray(gray, dtype=np.float32)/255
    local = np.asarray(gray.filter(ImageFilter.GaussianBlur(width/170)), dtype=np.float32)/255
    contrast = np.clip((luminance-local-.025)/.12, 0, 1)
    bright = np.clip((luminance-.78)/.18, 0, 1)
    # Restrict bright-source reconstruction to ceiling luminaires; windows,
    # white walls and floor reflections remain diffuse surroundings.
    elevation = np.clip((.43-(np.arange(width//2)+.5)/(width//2))/.05, 0, 1)[:, None]
    emitters = (contrast*bright*elevation)**1.5
    radiance = linear*1.8 + emitters[:, :, None]*85
    return np.maximum(radiance, .001).astype(np.float32)


def write_hdr(path, pixels):
    height, width = pixels.shape[:2]
    temporary = path.with_suffix('.hdr.tmp')
    with temporary.open('wb') as file:
        file.write(f'#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n'.encode())
        for colors in pixels:
            peak = colors.max(axis=-1)
            fraction, exponent = np.frexp(peak)
            scale = fraction*256/np.maximum(peak, 1e-30)
            rgbe = np.empty((width, 4), dtype=np.uint8)
            rgbe[:, :3] = np.clip(colors*scale[:, None], 0, 255).astype(np.uint8)
            rgbe[:, 3] = np.where(peak > 1e-30, exponent+128, 0).astype(np.uint8)
            file.write(bytes((2, 2, width >> 8, width & 255)))
            for channel in range(4):
                file.write(encode_channel(rgbe[:, channel]))
    temporary.replace(path)


def matte_sky(width):
    # Smooth world-height ramp, independent of longitude: continuous at the
    # seam and poles. Pure neutral gray/white, without grain or illumination.
    t = (1+np.cos((np.arange(width//2, dtype=np.float32)+.5)/(width//2)*np.pi))*.5
    srgb = .38+.56*(t*t*(3-2*t))
    linear = ((srgb+.055)/1.055)**2.4
    radiance = linear/(1-linear)
    pixels = np.broadcast_to(radiance[:, None, None], (width//2, width, 3)).copy()
    preview = np.broadcast_to((srgb*255+.5).astype(np.uint8)[:, None, None], pixels.shape).copy()
    return pixels, preview


def build(output, width=4096):
    import hashlib
    import json
    if width < 1024 or width > 4096 or width % 2:
        raise ValueError('Width must be even and within 1024..4096')
    output.mkdir(parents=True, exist_ok=True)
    metadata = {'legacy_provenance': 'AI-generated white museum lighting panorama with authored HDR emitters; procedural neutral matte gradient visible sky, not measured HDR photography',
                'width': width, 'height': width//2, 'assets': {}}
    for name, source, lighting in [('museum.hdr', 'museum-lighting-source.png', True),
                                    ('museum-sky.hdr', 'museum-sky-source.png', False)]:
        if lighting:
            pixels = image_radiance(output/source, width, True)
        else:
            from PIL import Image
            pixels, preview = matte_sky(width)
            Image.fromarray(preview).save(output/source)
        write_hdr(output/name, pixels)
        metadata['assets'][name] = {'source': source, 'source_sha256': hashlib.sha256((output/source).read_bytes()).hexdigest(),
                                   'peak': float(pixels.max()), 'mean': float(pixels.mean())}
        print(f'{name}: {width}x{width//2}, peak={pixels.max():.3f}, mean={pixels.mean():.3f}')
    # Rebuilding the archived pair must not overwrite the live HDRI credit.
    if (output/'provenance.json').exists():
        existing = json.loads((output/'provenance.json').read_text(encoding='utf-8'))
        for key in ('active', 'previous'):
            if key in existing:
                metadata[key] = existing[key]
    (output/'provenance.json').write_text(json.dumps(metadata, indent=2)+'\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=Path(__file__).resolve().parents[1]/'Assets/Environments/Museum')
    parser.add_argument('--width', type=int, default=4096)
    args = parser.parse_args()
    build(args.output, args.width)
