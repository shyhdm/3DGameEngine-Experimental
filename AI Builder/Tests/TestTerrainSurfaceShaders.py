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
from MaterialShaderSource import lighting_source
source = lighting_source(root)
passes = ['Lit', 'LitBasic', 'LitBasicPunctual', 'LitClassic', 'LitClassicPunctual',
          'Shadow', 'AODepth', 'AOOpaque', 'GIInputs', 'ReflectionInputs', 'AAInputs',
          'Wireframe', 'Scatter', 'ScatterDepth', 'RayInputs', 'ProbeDebug']
with tempfile.TemporaryDirectory(prefix='terrain-shaders-') as directory:
    modules=['COAT','SHEEN','SPECULAR','ANISOTROPY','FILM','GLASS','DIFFUSE','RETRO','VOLUME','IOR',
             'DIAMOND','JELLY','UNLIT','SHEEN DIFFUSE','GLASS VOLUME COAT SPECULAR','COAT ANISOTROPY FILM']
    for name in passes+modules:
        prefix='#define PASS_'+name.upper()+'\n'
        if name in modules:
            prefix='#define PASS_LIT\n#define ENGINE_SURFACE\n'+''.join('#define SURFACE_'+x+'\n' for x in name.split())
        for stage, define in [('vert', 'VERTEX_SHADER'), ('frag', 'FRAGMENT_SHADER')]:
            path = Path(directory) / (name + '.' + stage)
            path.write_text('#version 330 core\n#define ' + define + '\n' + prefix + source, encoding='utf-8')
            subprocess.run([validator, '-S', stage, str(path)], check=True)
        subprocess.run([validator, "-l", str(Path(directory)/(name+".vert")), str(Path(directory)/(name+".frag"))], check=True, stdout=subprocess.DEVNULL)
print('PASS: 16 lighting passes and 16 independent surface variants, vertex and fragment stages plus interface linking; no engine window created')
