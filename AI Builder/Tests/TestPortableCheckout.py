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

    @unittest.skipUnless(sys.platform.startswith('win'), 'Requires Windows PowerShell')
    def test_terrain_resume(self):
        import http.server
        import threading
        import subprocess
        import os
        data = bytes(range(256)) * 8192
        oid = hashlib.sha256(data).hexdigest()
        pointer = f'version https://git-lfs.github.com/spec/v1\noid sha256:{oid}\nsize {len(data)}\n'
        ranges = []
        class Server(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_POST(self):
                self.rfile.read(int(self.headers['Content-Length']))
                response = dict(transfer='basic', objects=[dict(oid=oid, size=len(data),
                    actions={'download': {'href': url + '/object'}})])
                self.send_response(200)
                self.send_header('Content-Type', 'application/vnd.git-lfs+json')
                self.end_headers()
                self.wfile.write(json.dumps(response).encode())

            def do_GET(self):
                offset = int(self.headers.get('Range', 'bytes=0-').split('=')[1].split('-')[0])
                ranges.append(offset)
                self.send_response(206 if offset else 200)
                if offset:
                    self.send_header('Content-Range', f'bytes {offset}-{len(data)-1}/{len(data)}')
                self.send_header('Content-Length', str(len(data)-offset))
                self.end_headers()
                # Drop the first response part way through to force an automatic retry.
                self.wfile.write(data[offset:len(data)//2] if len(ranges)==1 else data[offset:])

        with tempfile.TemporaryDirectory() as scratch, http.server.ThreadingHTTPServer(('127.0.0.1',0), Server) as server:
            root = Path(scratch)
            url = f'http://127.0.0.1:{server.server_port}'
            script = root/'UtilitiesTools/Restore-Terrain.ps1'
            script.parent.mkdir()
            script.write_bytes((ROOT/'UtilitiesTools'/script.name).read_bytes())
            tex = root/'Assets/Textures/terrain/sample.tex'
            tex.parent.mkdir(parents=True)
            tex.write_text(pointer, encoding='ascii')
            cache = root/'out/zip-lfs'
            subprocess.run(['git','init','-q',str(cache)],check=True)
            subprocess.run(['git','-C',str(cache),'config','lfs.url',url], check=True)
            partial = cache/'.git/lfs/incomplete'
            partial.mkdir(parents=True,exist_ok=True)
            (partial/(oid+'123456')).write_bytes(data[:len(data)//4])
            threading.Thread(target=server.serve_forever,daemon=True).start()
            try:
                proc = subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(script)],
                    env=dict(os.environ, GIT_TERMINAL_PROMPT='0', NO_PROXY='127.0.0.1'), capture_output=True,timeout=45)
            finally:
                server.shutdown()
            self.assertEqual(proc.returncode,0,proc.stderr)
            self.assertEqual(ranges,[len(data)//4,len(data)//2])
            self.assertTrue(tex.read_bytes()==data)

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
