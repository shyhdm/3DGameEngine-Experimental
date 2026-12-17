"""Check the SDK and scene assets in an actual checkout, without a window."""
from pathlib import Path
import hashlib
import json
import re
import tarfile
import unittest
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]


class PortableCheckout(unittest.TestCase):
    def test_sdk(self):
        archive = ROOT/'ThirdParty/PhysX/PhysX-5.10.0-win64.tar.xz'
        cmake = (ROOT/'cmake/PhysX.cmake').read_text(encoding='utf8')
        self.assertIn(hashlib.sha256(archive.read_bytes()).hexdigest(), cmake)
        with tarfile.open(archive) as package:
            names = set(package.getnames())
        for name in ('PhysX', 'PhysXCommon', 'PhysXFoundation', 'PhysXCooking', 'PhysXGpu'):
            for ext in (['dll'] if name=='PhysXGpu' else ['lib','dll']):
                self.assertIn(f'physx/bin/win.x86_64.vc143.md/release/{name}_64.{ext}',names)
        self.assertIn('physx/include/PxPhysicsAPI.h',names)
        self.assertIn('blast/source/sdk/extensions/authoring/VHACD/public/VHACD.h',names)
        self.assertNotRegex(cmake, r'[A-Za-z]:/')

    def test_windows_entry_points(self):
        self.assertEqual({p.name for p in ROOT.glob('*.cmd')}, {'P.cmd'})
        for name in ('Build.cmd', 'Build.ps1'):
            self.assertFalse((ROOT/name).exists())
            self.assertTrue((ROOT/'UtilitiesTools'/name).is_file())

    def test_windows_bootstrap(self):
        import subprocess
        if not sys.platform.startswith('win'):
            self.skipTest('Requires Windows PowerShell')
        with tempfile.TemporaryDirectory() as scratch:
            root=Path(scratch)
            tools=root/'UtilitiesTools'
            tools.mkdir()
            terrain=root/'Assets/Textures/terrain'
            terrain.mkdir(parents=True)
            file=terrain/'bad.tex'
            file.write_bytes(b'not a git lfs pointer')
            restore=tools/'Restore-Terrain.ps1'
            restore.write_bytes((ROOT/'UtilitiesTools'/restore.name).read_bytes())
            proc=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(restore)],
                                capture_output=True)
            self.assertNotEqual(proc.returncode,0)
            self.assertIn(b'Invalid LFS pointer',proc.stderr)
            self.assertEqual(file.read_bytes(),b'not a git lfs pointer')

    def test_assets(self):
        scripts = ROOT/'Assets/Scripts'
        config = (scripts/'Config/Game.lua').read_text(encoding='utf8')
        scenes = re.findall(r'file\s*=\s*"([^"]+scene.json)"',config)
        self.assertTrue(scenes)
        for path in scenes:
            scene = scripts/path
            self.assertEqual(json.loads(scene.read_text(encoding='utf8'))['sceneGroup'],scene.parents[2].name)
        check = (ROOT/'cmake/CheckTerrainAssets.cmake').read_text(encoding='utf8')
        required = re.findall(r'"([^"/]+[.]tex)"',check)
        self.assertTrue(required)
        for name in required:
            self.assertGreater((ROOT/'Assets/Textures/terrain'/name).stat().st_size,1024)


if __name__ == '__main__':
    unittest.main()
