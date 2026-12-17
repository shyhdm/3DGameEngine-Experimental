"""Validate terrain sampling in every standard lighting pass without creating a window."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
validator = shutil.which('glslangValidator')
if not validator:
    validator = str(Path(os.environ.get('VULKAN_SDK', 'C:/VulkanSDK/1.4.357.0')) / 'Bin/glslangValidator.exe')
source = (root / 'Assets/Shaders/Raster/StandardLighting.glsl').read_text(encoding='utf-8')
passes = ['Lit', 'LitBasic', 'LitBasicPunctual', 'LitClassic', 'LitClassicPunctual',
          'Shadow', 'AODepth', 'AOOpaque', 'GIInputs', 'ReflectionInputs', 'AAInputs',
          'Wireframe', 'Scatter', 'ScatterDepth', 'RayInputs', 'ProbeDebug']
with tempfile.TemporaryDirectory(prefix='terrain-shaders-') as directory:
    for name in passes:
        for stage, define in [('vert', 'VERTEX_SHADER'), ('frag', 'FRAGMENT_SHADER')]:
            path = Path(directory) / (name + '.' + stage)
            path.write_text('#version 330 core\n#define ' + define + '\n#define PASS_' + name.upper() + '\n' + source, encoding='utf-8')
            subprocess.run([validator, '-S', stage, str(path)], check=True)
        subprocess.run([validator, "-l", str(Path(directory)/(name+".vert")), str(Path(directory)/(name+".frag"))], check=True, stdout=subprocess.DEVNULL)
print('PASS: 16 lighting passes, vertex and fragment stages plus interface linking; no engine window created')
