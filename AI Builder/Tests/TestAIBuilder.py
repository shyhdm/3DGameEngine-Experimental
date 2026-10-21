"""Isolated selection, preflight and execution tests; no engine window needed."""
from pathlib import Path
from unittest.mock import patch
import importlib.util
import json
import os
import subprocess
import tempfile
import unittest

root = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('ai_builder', root/'UtilitiesTools/AIBuilder.py')
builder = importlib.util.module_from_spec(spec)
spec.loader.exec_module(builder)


class BuilderTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='AI Builder tests with spaces ')
        self.addCleanup(self.temp.cleanup)
        self.repo = Path(self.temp.name)
        self.addCleanup(patch.stopall)
        patch.object(builder, 'ROOT', self.repo).start()
        def feature(ident, entry, file, tests):
            return dict(id=ident, title=ident, keywords=['阴影' if ident == 'shadows' else ident],
                        entry=[entry], related=[], test_files=[file], ctest=tests,
                        cmake_options=['ENGINE_BUILD_TESTS'])
        self.index = dict(features=[
            feature('shadows', 'src/Shadow.h', 'AI Builder/Tests/ShadowTest.cpp', ['Graphics.Shadow', 'Graphics.ShadowTerrain']),
            feature('ao', 'src/AO.h', 'AI Builder/Tests/AOTest.cpp', ['Graphics.AO']),
            feature('navigation', 'UtilitiesTools/AIBuilder.py', 'AI Builder/Tests/TestHelper.py', [])])
        self.index['features'][2]['script_tests'] = [dict(path='AI Builder/Tests/TestHelper.py', kind='python-stdlib')]
        self.catalog = dict(sources=[dict(target='ShadowTests', path='AI Builder/Tests/ShadowTest.cpp'),
                                     dict(target='AOTests', path='AI Builder/Tests/AOTest.cpp')],
                            ctest_declarations=[dict(name='Graphics.Shadow', target='ShadowTests'),
                                                dict(name='Graphics.ShadowTerrain', target='ShadowTests'),
                                                dict(name='Graphics.AO', target='AOTests')])
        self.build = self.repo/'out/build with spaces'

    def plan(self, paths=(), features=(), query=None):
        return builder.make_plan(list(paths), list(features), self.index, self.catalog, query)

    def test_changed_source_selects_related_tests_only(self):
        plan = self.plan(['src/Shadow.h'])
        self.assertEqual(plan['ctest'], ['Graphics.Shadow', 'Graphics.ShadowTerrain'])
        self.assertEqual(plan['build_targets'], ['ShadowTests'])
        self.assertEqual(plan['unmapped_code'], [])

    def test_test_only_change_does_not_select_other_targets(self):
        self.index['features'][0]['test_files'].append('AI Builder/Tests/AOTest.cpp')
        plan = self.plan(['AI Builder/Tests/ShadowTest.cpp'])
        self.assertEqual(plan['build_targets'], ['ShadowTests'])

    def test_directory_association_and_new_unmapped_file(self):
        (self.repo/'src/Effects').mkdir(parents=True)
        self.index['features'][1]['related'] = ['src/Effects']
        plan = self.plan(['src/Effects/new.h', 'src/unindexed.h'])
        self.assertEqual(plan['ctest'], ['Graphics.AO'])
        self.assertEqual(plan['unmapped_code'], ['src/unindexed.h'])

    def test_shared_build_changes_expand_selection(self):
        plan = self.plan(['CMakeLists.txt'])
        self.assertEqual(set(plan['build_targets']), {'ShadowTests', 'AOTests'})

    def test_unicode_query_and_unknown_feature(self):
        self.assertEqual(self.plan(query='阴影模糊')['build_targets'], ['ShadowTests'])
        with self.assertRaises(ValueError):
            self.plan(features=['missing'])
        with self.assertRaises(ValueError):
            self.plan(query='nothing-matches')

    def test_unregistered_gpu_scripts_are_manual(self):
        self.index['features'][0]['test_files'].append('AI Builder/Tests/TestGPU.py')
        plan = self.plan(features=['shadows'])
        self.assertEqual(plan['manual_scripts'], ['AI Builder/Tests/TestGPU.py'])
        self.assertEqual(plan['script_tests'], [])

    def test_explicit_manual_registration_does_not_execute(self):
        self.index['features'][2]['script_tests'][0]['kind'] = 'manual'
        plan = self.plan(features=['navigation'])
        self.assertEqual(plan['script_tests'], [])
        self.assertEqual(plan['manual_scripts'], ['AI Builder/Tests/TestHelper.py'])

    def test_git_includes_staged_unstaged_untracked_deleted_and_spaces(self):
        def git(*args):
            return subprocess.run(['git', '-C', str(self.repo), *args], check=True, capture_output=True)
        git('init')
        for name in ('delete.h', 'staged.h', 'unstaged.h'):
            (self.repo/name).write_text('old')
        git('add', '.')
        git('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-m', 'fixture')
        (self.repo/'delete.h').unlink()
        (self.repo/'staged.h').write_text('new')
        git('add', 'staged.h')
        (self.repo/'unstaged.h').write_text('new')
        (self.repo/'space 阴影.h').write_text('new')
        self.assertEqual(set(builder.git_changes()), {'delete.h', 'staged.h', 'unstaged.h', 'space 阴影.h'})

    def test_configured_tests_read_does_not_run_ctest(self):
        self.build.mkdir(parents=True)
        (self.build/'CTestTestfile.cmake').write_text('add_test([=[Graphics.Shadow]=] "test.exe")\nsubdirs("child")', encoding='utf-8')
        (self.build/'child').mkdir()
        (self.build/'child/CTestTestfile.cmake').write_text('add_test([=[Child.Test]=] "test.exe")', encoding='utf-8')
        self.assertEqual(builder.configured_tests(self.build), {'Graphics.Shadow', 'Child.Test'})

    def test_preflight_rejects_missing_cache_disabled_tests_and_busy_build(self):
        with patch.object(builder, 'running_builds', return_value=['ninja.exe']):
            result = builder.preflight(self.plan(features=['shadows']), self.build)
        errors = {item['name'] for item in result['checks'] if item['status'] == 'error'}
        self.assertTrue({'build-cache', 'cache-project', 'enabled-tests', 'build-processes'} <= errors)
        self.assertFalse(result['ok'])

    def test_python_only_run_needs_no_cmake_and_records_failure(self):
        script = self.repo/'AI Builder/Tests/TestHelper.py'
        script.parent.mkdir(parents=True)
        script.write_text('raise SystemExit(3)')
        with patch.object(builder, 'running_builds', return_value=[]):
            plan = self.plan(features=['navigation'])
            self.assertTrue(builder.preflight(plan, self.build)['ok'])
            code, path = builder.run_plan(plan, self.build, self.repo/'reports with spaces')
        self.assertEqual(code, 1)
        report = json.loads(path.read_text(encoding='utf-8'))
        self.assertEqual(report['status'], 'failed')
        self.assertEqual(report['steps'][0]['exit_code'], 3)
        self.assertFalse((self.repo/'out/ai-builder-run.lock').exists())

    def test_blocked_run_never_launches_build(self):
        with patch.object(builder, 'running_builds', return_value=['ninja.exe']), patch.object(builder.subprocess, 'run') as command:
            code, path = builder.run_plan(self.plan(features=['shadows']), self.build, self.repo/'blocked')
        self.assertEqual(code, 2)
        self.assertEqual(json.loads(path.read_text(encoding='utf-8'))['status'], 'blocked')
        command.assert_not_called()

    def test_exclusive_runner_lock(self):
        lock = self.repo/'out/ai-builder-run.lock'
        lock.parent.mkdir()
        lock.write_text('another owner')
        with self.assertRaises(ValueError):
            builder.run_plan(self.plan(features=['navigation']), self.build, self.repo/'unused')
        self.assertEqual(lock.read_text(), 'another owner')

    def test_ctest_regex_is_exact_and_report_cannot_omit_tests(self):
        plan = self.plan(features=['shadows'])
        calls = []
        def fake_run(command, **kwargs):
            calls.append(command)
            return subprocess.CompletedProcess(command, 0)
        with patch.object(builder, 'preflight', return_value=dict(ok=True, cmake='cmake', ctest='ctest')), patch.object(builder, 'running_builds', return_value=[]), patch.object(builder.subprocess, 'run', side_effect=fake_run):
            code, path = builder.run_plan(plan, self.build, self.repo/'ctest fixture')
        self.assertEqual(code, 1)  # Exit zero without the selected tests' results is not a pass.
        pattern = calls[1][calls[1].index('-R')+1]
        self.assertTrue(pattern.startswith('^(') and '?:' not in pattern and pattern.endswith(')$'))
        self.assertEqual(set(json.loads(path.read_text(encoding='utf-8'))['missing_results']), set(plan['ctest']))

    def test_path_escape_is_rejected(self):
        with self.assertRaises(ValueError):
            builder.normalized_path('../outside.cpp')


if __name__ == '__main__':
    unittest.main()
