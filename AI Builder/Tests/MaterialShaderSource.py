"""Resolve the same flat local modules as Shader::readModules for offline shader tests."""
import re


def lighting_source(root):
    directory = root / 'Assets/Shaders/Raster'
    text = (directory / 'StandardLighting.glsl').read_text(encoding='utf-8')
    return re.sub(r'^#include "Materials/([A-Za-z0-9_.]+[.]glsl)"$',
                  lambda m: (directory / 'Materials' / m[1]).read_text(encoding='utf-8').rstrip(),
                  text, flags=re.MULTILINE)
