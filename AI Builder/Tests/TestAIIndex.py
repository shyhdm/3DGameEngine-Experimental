"""Regression checks for navigation tooling; no engine/GPU/build dependency."""
from pathlib import Path
from contextlib import redirect_stdout
from unittest.mock import patch
import importlib.util
import io
import json
import tempfile
import unittest

root = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('ai_index', root/'UtilitiesTools/UpdateAIIndex.py')
index = importlib.util.module_from_spec(spec)
spec.loader.exec_module(index)


class IndexTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='AI index with spaces ')
        self.addCleanup(self.temp.cleanup)
        self.repo = Path(self.temp.name)
        self.nav = self.repo/'AI Builder/Navigation'
        self.nav.mkdir(parents=True)
        for path in ('src/a.h', 'AI Builder/Tests/SampleTests.h',
                     'AI Builder/README.md'):
            file = self.repo/path
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text('sample\n', encoding='utf-8')
        (self.repo/'CMakeLists.txt').write_text('''option(ENGINE_BUILD_SAMPLE_TESTS "sample" OFF)
foreach(_test Sample)
add_executable(SampleTarget "${ENGINE_TEST_SOURCE_DIR}/${_test}Tests.h")
endforeach()
add_test(NAME Sample.Test COMMAND SampleTarget)
''', encoding='utf-8')
        self.data = dict(features=[dict(id='sample', title='示例', keywords=['阴影'],
            entry=['src/a.h'], related=[], test_files=['AI Builder/Tests/SampleTests.h'],
            ctest=['Sample.Test'], cmake_options=['ENGINE_BUILD_SAMPLE_TESTS'], notes='')])
        self.save_index()
        self.addCleanup(patch.stopall)
        patch.object(index, 'ROOT', self.repo).start()
        patch.object(index, 'NAV', self.nav).start()

    def save_index(self):
        (self.nav/'project-index.json').write_text(json.dumps(self.data, ensure_ascii=False), encoding='utf-8')

    def run_mode(self, *args):
        output = io.StringIO()
        with patch('sys.argv', ['UpdateAIIndex.py', *args]), redirect_stdout(output):
            code = index.main()
        return code, output.getvalue()

    def test_refresh_idempotence_and_readonly_check(self):
        self.assertEqual(self.run_mode('--refresh')[0], 0)
        files = list(self.nav.iterdir())
        before = {p.name: (p.stat().st_mtime_ns, p.read_bytes()) for p in files}
        self.assertEqual(self.run_mode('--check')[0], 0)
        self.assertEqual(self.run_mode('--refresh')[0], 0)
        self.assertEqual(before, {p.name: (p.stat().st_mtime_ns, p.read_bytes()) for p in files})
        self.assertEqual(index.test_catalog()['ctest_declarations'][0]['target'], 'SampleTarget')
        self.assertEqual(index.test_catalog()['sources'],
                         [dict(target='SampleTarget', path='AI Builder/Tests/SampleTests.h')])

    def test_reject_cpp_implementation_but_allow_vendor_and_generated(self):
        for folder in ('src', 'Assets/Scripts/Scene/Test/Museum', 'AI Builder/Tests', 'UtilitiesTools'):
            with self.subTest(folder=folder):
                source = self.repo/folder/'Legacy.cpp'
                source.parent.mkdir(parents=True, exist_ok=True)
                source.write_text('int legacy;')
                code, output = self.run_mode('--refresh')
                self.assertEqual(code, 2)
                self.assertIn('must use .h', output)
                source.unlink()
        for folder in ('ThirdParty/Library', 'out/generated'):
            source = self.repo/folder/'Generated.cpp'
            source.parent.mkdir(parents=True, exist_ok=True)
            source.write_text('int vendor;')
        self.assertEqual(self.run_mode('--refresh')[0], 0)

    def test_added_changed_removed_source_detection(self):
        self.run_mode('--refresh')
        (self.repo/'src/a.h').write_text('changed', encoding='utf-8')
        (self.repo/'src/new.h').write_text('new', encoding='utf-8')
        code, output = self.run_mode('--check')
        self.assertEqual(code, 1)
        self.assertIn('CHANGED src/a.h', output)
        self.assertIn('ADDED src/new.h', output)
        self.run_mode('--refresh')
        (self.repo/'src/new.h').unlink()
        self.assertIn('REMOVED src/new.h', self.run_mode('--check')[1])

    def test_invalid_reference_blocks_refresh(self):
        for key, value in [('entry', 'src/missing.h'), ('ctest', 'Unknown.Test'),
                           ('cmake_options', 'ENGINE_BUILD_MISSING')]:
            with self.subTest(key=key):
                old = self.data['features'][0][key]
                self.data['features'][0][key] = [value]
                self.save_index()
                self.assertEqual(self.run_mode('--refresh')[0], 2)
                self.data['features'][0][key] = old
        self.assertFalse((self.nav/'source-manifest.json').exists())

    def test_unicode_query_and_no_match(self):
        code, output = self.run_mode('--find', '阴影')
        self.assertEqual(code, 0)
        self.assertEqual(json.loads(output)[0]['title'], '示例')
        self.assertEqual(self.run_mode('--find', 'no-such-feature')[0], 1)

    def test_manual_docs_and_newline_policy(self):
        self.run_mode('--refresh')
        (self.repo/'src/a.h').write_bytes(b'sample\r\n')
        self.assertEqual(self.run_mode('--check')[0], 0)
        (self.repo/'AI Builder/README.md').write_text('new instructions', encoding='utf-8')
        self.assertEqual(self.run_mode('--check')[0], 1)


if __name__ == '__main__':
    unittest.main()
