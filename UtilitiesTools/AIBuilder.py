"""Plan change-based tests, inspect prerequisites, and explicitly run a plan.

Examples (from the repository root):
  python UtilitiesTools/AIBuilder.py plan --path src/Rendering/ShadowMap.h
  python UtilitiesTools/AIBuilder.py plan --query 阴影模糊
  python UtilitiesTools/AIBuilder.py doctor --feature shadows
  python UtilitiesTools/AIBuilder.py run --feature ai-navigation

No subcommand configures CMake, changes quality settings, or relaunches the host.
"""
from pathlib import Path
import argparse
import csv
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
NAV = ROOT / 'AI Builder/Navigation'
CODE_EXTENSIONS = {'.h', '.hpp', '.inl', '.cpp', '.glsl', '.comp', '.hlsl',
                   '.vert', '.frag', '.lua', '.cmake', '.py', '.ps1'}


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8'))


def normalized_path(value):
    candidate = Path(value)
    path = (ROOT / candidate).resolve()
    if not path.is_relative_to(ROOT.resolve()):
        raise ValueError('Path is outside the repository: ' + str(value))
    return path.relative_to(ROOT.resolve()).as_posix()


def git_changes(base='HEAD'):
    def git(*args):
        result = subprocess.run(['git', '-C', str(ROOT), *args], capture_output=True, check=True)
        return [os.fsdecode(item).replace('\\', '/') for item in result.stdout.split(b'\0') if item]
    return sorted(set(git('diff', '--name-only', '--no-renames', '-z', base, '--') +
                      git('ls-files', '--others', '--exclude-standard', '-z')))


def path_matches(path, indexed):
    if path == indexed:
        return True
    return (ROOT / indexed).is_dir() and path.startswith(indexed.rstrip('/') + '/')


def make_plan(paths, features, index, catalog, query=None):
    """Association-based suggestions; not a C++ dependency graph."""
    all_features = index['features']
    by_id = {item['id']: item for item in all_features}
    unknown = set(features) - by_id.keys()
    if unknown:
        raise ValueError('Unknown feature: ' + ', '.join(sorted(unknown)))
    query_matches = set()
    if query:
        query = query.casefold()
        for item in all_features:
            terms = [item['id'], item['title'], *item['keywords']]
            if any(query in term.casefold() or len(term) > 1 and term.casefold() in query for term in terms):
                query_matches.add(item['id'])
        if not query_matches:
            raise ValueError('No feature matches this query. Search source and extend the index.')
    expanded = set(features) | query_matches
    global_changes = [p for p in paths if p in {'CMakeLists.txt', 'CMakePresets.json', 'vcpkg.json'} or p.startswith('cmake/')]
    if global_changes:
        expanded.update(by_id)
    sources = {entry['path']: entry['target'] for entry in catalog['sources']}
    declarations = {entry['name']: entry['target'] for entry in catalog['ctest_declarations']}
    selected, unmatched = [], []
    matched_paths = set()
    for item in all_features:
        known = item['entry'] + item['related'] + item['test_files']
        matches = [p for p in paths if any(path_matches(p, ref) for ref in known)]
        matched_paths.update(matches)
        if not matches and item['id'] not in expanded:
            continue
        full = item['id'] in expanded or any(p not in item['test_files'] for p in matches)
        names = item['ctest'] if full else [name for name in item['ctest']
                    if declarations.get(name) in {sources.get(p) for p in matches}]
        script_refs = item.get('script_tests', [])
        eligible = [s for s in script_refs if full or s['path'] in matches]
        scripts = [s for s in eligible if s['kind'] == 'python-stdlib']
        manual = [p for p in item['test_files'] if p.endswith(('.py', '.ps1'))
                  and (full or p in matches) and p not in {s['path'] for s in scripts}]
        selected.append(dict(id=item['id'], title=item['title'], matched_paths=matches,
                             reason='build configuration affects all indexed features' if global_changes else
                             'explicit feature/query' if item['id'] in expanded else 'indexed path association',
                             entry=item['entry'], related=item['related'], ctest=names,
                             script_tests=scripts, manual_scripts=manual,
                             cmake_options=item['cmake_options']))
    unmatched = [p for p in paths if p not in matched_paths and
                 (Path(p).suffix.lower() in CODE_EXTENSIONS or p in {'CMakeLists.txt', 'CMakePresets.json', 'vcpkg.json'})]
    tests = sorted({name for item in selected for name in item['ctest']})
    targets = sorted({declarations[name] for name in tests if name in declarations})
    known_targets = {source['target'] for source in catalog['sources']}
    unresolved = [target for target in targets if target not in known_targets]
    scripts = {s['path']: s for item in selected for s in item['script_tests']}
    return dict(schema_version=1, selection='indexed associations, not exhaustive dependency analysis',
                changed_paths=paths, features=selected, ctest=tests,
                build_targets=[target for target in targets if target in known_targets],
                unresolved_targets=unresolved, script_tests=list(scripts.values()),
                manual_scripts=sorted({p for item in selected for p in item['manual_scripts']}),
                unmapped_code=unmatched,
                suggested_cmake_options=sorted({option for item in selected for option in item['cmake_options']}))


def cache_values(build):
    cache = build / 'CMakeCache.txt'
    if not cache.is_file():
        return {}
    return dict(re.findall(r'^([^/#\n][^:\n]*):[^=\n]+=(.*)$', cache.read_text(encoding='utf-8'), re.M))


def find_tool(name, cached=None, sibling=None):
    for candidate in (cached, str(Path(sibling).with_name(name + '.exe')) if sibling and os.name == 'nt' else
                      str(Path(sibling).with_name(name)) if sibling else None, shutil.which(name)):
        if candidate and Path(candidate).is_file():
            return str(Path(candidate))
    return None


def running_builds():
    """Conservative process-name check; does not inspect or terminate other apps."""
    if os.name == 'nt':
        result = subprocess.run(['tasklist', '/FO', 'CSV', '/NH'], capture_output=True, check=True,
                                text=True, errors='replace', timeout=15)
        names = {row[0].casefold() for row in csv.reader(result.stdout.splitlines()) if row}
    else:
        result = subprocess.run(['ps', '-eo', 'comm='], capture_output=True, check=True, text=True, timeout=15)
        names = {Path(line.strip()).name for line in result.stdout.splitlines()}
    return sorted(names & {'ninja.exe', 'cl.exe', 'cmake.exe', 'msbuild.exe', 'ninja', 'cmake', 'make'})


def configured_tests(build):
    """Read CTest declarations without executing CTest or touching its log files."""
    result = set()
    seen = set()
    def visit(folder):
        file = folder / 'CTestTestfile.cmake'
        if file in seen or not file.is_file():
            return
        seen.add(file)
        text = file.read_text(encoding='utf-8')
        for name in re.findall(r'add_test\(\[=\[(.*?)\]=\]', text):
            result.add(name)
        for child in re.findall(r'subdirs\("([^"\n]+)"\)', text):
            path = (folder / child).resolve()
            if path.is_relative_to(build.resolve()):
                visit(path)
    visit(build)
    return result


def preflight(plan, build):
    checks = []
    def add(name, ok, detail, blocking=True):
        checks.append(dict(name=name, status='ok' if ok else 'error' if blocking else 'warning', detail=detail))
    add('mapped-code', not plan['unmapped_code'], ', '.join(plan['unmapped_code']) or 'All changed code has indexed associations.')
    add('test-targets', not plan['unresolved_targets'], ', '.join(plan['unresolved_targets']) or 'Selected CTest targets resolve.')
    add('test-selection', bool(plan['ctest'] or plan['script_tests']), 'No executable tests selected.' if not (plan['ctest'] or plan['script_tests']) else 'Tests selected.')
    for script in plan['script_tests']:
        path = ROOT / script['path']
        add('script:' + script['path'], script['kind'] == 'python-stdlib' and path.is_file(),
            'Only registered standard-library Python tests run automatically.')
    cache = cache_values(build)
    cmake = find_tool('cmake', cache.get('CMAKE_COMMAND'))
    ctest = find_tool('ctest', sibling=cmake)
    if plan['ctest']:
        add('platform', os.name == 'nt', 'The current engine C++ configuration requires Windows x64.')
        add('cmake', bool(cmake), cmake or 'CMake not found. Initialize the Visual Studio x64 developer environment.')
        add('ctest', bool(ctest), ctest or 'CTest not found.')
        add('build-cache', bool(cache), str(build / 'CMakeCache.txt'))
        home = cache.get('CMAKE_HOME_DIRECTORY')
        add('cache-project', bool(home) and Path(home).resolve() == ROOT.resolve(), home or 'Missing CMAKE_HOME_DIRECTORY; configure the project first.')
        enabled = configured_tests(build)
        missing = sorted(set(plan['ctest']) - enabled)
        add('enabled-tests', not missing, ', '.join(missing) if missing else 'Selected tests are configured. CTest declarations do not prove executables are current.')
        add('ninja', bool(find_tool('ninja', cache.get('CMAKE_MAKE_PROGRAM'))), cache.get('CMAKE_MAKE_PROGRAM', 'Ninja not found.'))
        compiler = shutil.which('cl')
        add('compiler-environment', bool(compiler and os.environ.get('INCLUDE') and os.environ.get('LIB')),
            compiler or 'Run from Visual Studio x64 Native Tools / Developer PowerShell; cl, INCLUDE and LIB are required.')
        physx = Path(cache['PHYSX_ROOT']) if cache.get('PHYSX_ROOT') else None
        binary = Path(cache['PHYSX_BINARY_DIR']) if cache.get('PHYSX_BINARY_DIR') else None
        required = [binary / (component + '_64.' + suffix)
                    for component in ('PhysXFoundation', 'PhysXCommon', 'PhysX', 'PhysXCooking')
                    for suffix in ('dll', 'lib')] if binary else []
        if binary:
            required.append(binary / 'PhysXGpu_64.dll')
        add('physx', bool(physx and (physx/'include/PxPhysicsAPI.h').is_file() and binary and all(p.is_file() for p in required)),
            str(physx) if physx else 'Configure PHYSX_ROOT and PHYSX_BINARY_DIR.')
        vulkan = cache.get('Vulkan_GLSLANG_VALIDATOR_EXECUTABLE')
        add('vulkan-sdk', bool(vulkan and Path(vulkan).is_file()), vulkan or 'No cached Vulkan validator; raster-only builds may not need it.', blocking=False)
    try:
        busy = running_builds()
        add('build-processes', not busy, ', '.join(busy) if busy else 'No known compiler/build processes detected (system-wide conservative check).')
    except (OSError, subprocess.SubprocessError) as error:
        add('build-processes', False, 'Cannot verify active builds: ' + str(error))
    if plan['manual_scripts']:
        add('manual-scripts', False, 'Not executed automatically: ' + ', '.join(plan['manual_scripts']) + '. Inspect SDK/GPU prerequisites in each script.', blocking=False)
    add('gpu-runtime', False, 'GPU/driver/CUDA compatibility and shared GPU load require runtime validation; no GPU suitability claim is made.', blocking=False) if plan['ctest'] else None
    return dict(ok=all(c['status'] != 'error' for c in checks), checks=checks, cmake=cmake, ctest=ctest)


def run_plan(plan, build, report_dir, jobs=2):
    # Serialize this tool's runners. The host does not share this lock; process
    # checks are still required and cannot promise atomic exclusion with it.
    lock = ROOT / 'out/ai-builder-run.lock'
    lock.parent.mkdir(parents=True, exist_ok=True)
    try:
        descriptor = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    except FileExistsError:
        raise ValueError('Another AI Builder run owns ' + str(lock) + '. Verify the owner before removing a stale lock.')
    try:
        with os.fdopen(descriptor, 'w', encoding='utf-8') as output:
            output.write(str(os.getpid()))
        return execute_plan(plan, build, report_dir, jobs)
    finally:
        lock.unlink()


def execute_plan(plan, build, report_dir, jobs=2):
    environment = preflight(plan, build)
    report = dict(schema_version=1, status='blocked', plan=plan, environment=environment,
                  started_utc=datetime.datetime.now(datetime.timezone.utc).isoformat(), steps=[],
                  not_executed=plan['manual_scripts'])
    report_dir.mkdir(parents=True, exist_ok=False)
    report_file = report_dir / 'result.json'
    def save():
        report_file.write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    save()
    if not environment['ok']:
        return 2, report_file
    # Close the gap between planning and execution with another process check.
    busy = running_builds()
    if busy:
        report['blocked_reason'] = 'Build started after preflight: ' + ', '.join(busy)
        save()
        return 2, report_file
    commands = []
    if plan['build_targets']:
        commands.append(('build', [environment['cmake'], '--build', str(build), '--target', *plan['build_targets'], '-j', str(jobs)]))
    if plan['ctest']:
        pattern = '^(' + '|'.join(re.escape(name) for name in plan['ctest']) + ')$'
        commands.append(('ctest', [environment['ctest'], '--test-dir', str(build), '-R', pattern,
                                  '--no-tests=error', '--output-on-failure', '--output-junit', str(report_dir/'ctest.xml')]))
    commands += [('python-' + str(i), [sys.executable, str(ROOT/script['path'])])
                 for i, script in enumerate(plan['script_tests'])]
    report['status'] = 'running'
    save()
    for name, command in commands:
        log = report_dir / (name + '.log')
        started = time.monotonic()
        print('Running ' + name + '; log: ' + str(log), flush=True)
        try:
            with log.open('w', encoding='utf-8') as output:
                result = subprocess.run(command, cwd=ROOT, stdout=output, stderr=subprocess.STDOUT,
                                        env={**os.environ, 'PYTHONUTF8': '1'})
            code = result.returncode
        except OSError as error:
            log.write_text(str(error), encoding='utf-8')
            code = 127
        report['steps'].append(dict(name=name, command=command, exit_code=code,
                                    seconds=round(time.monotonic()-started, 3), log=str(log)))
        if code:
            report['status'] = 'failed'
            save()
            return 1, report_file
        if name == 'ctest':
            # Fail closed if the generated tree or regex silently omitted a test.
            try:
                actual = {case.attrib['name'] for case in ET.parse(report_dir/'ctest.xml').iter('testcase')}
            except (OSError, ET.ParseError, KeyError):
                actual = set()
            missing = set(plan['ctest']) - actual
            if missing:
                report['status'] = 'failed'
                report['missing_results'] = sorted(missing)
                save()
                return 1, report_file
        save()
    report['status'] = 'passed'
    report['finished_utc'] = datetime.datetime.now(datetime.timezone.utc).isoformat()
    save()
    return 0, report_file


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['plan', 'doctor', 'run', 'live', 'live-status', 'live-inspect'])
    parser.add_argument('--path', action='append', default=[])
    parser.add_argument('--feature', action='append', default=[])
    parser.add_argument('--query')
    parser.add_argument('--base', default='HEAD', help='Git ref for automatic changed-file selection.')
    parser.add_argument('--build-dir', type=Path, default=ROOT/'out/build/windows-release')
    parser.add_argument('--report-dir', type=Path, help='New directory for execution logs and result.json.')
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--profile', type=Path, default=ROOT/'AI Builder/Profiles/ssr-room.json')
    parser.add_argument('--pid', type=int)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    if args.action in {'live', 'live-status', 'live-inspect'}:
        import LiveProbe
        if args.action == 'live-status':
            print(json.dumps(LiveProbe.discover(), ensure_ascii=False, indent=2))
            return 0
        if args.action == 'live-inspect':
            print(json.dumps(LiveProbe.inspect_scene(args.pid),ensure_ascii=False,indent=2))
            return 0
        stamp = datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
        lock = ROOT/'out/ai-builder-run.lock'
        lock.parent.mkdir(parents=True, exist_ok=True)
        try:
            descriptor = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
        except FileExistsError:
            raise ValueError('Another test runner owns ' + str(lock))
        try:
            with os.fdopen(descriptor, 'w') as owner:
                owner.write(str(os.getpid()))
            busy = running_builds()
            if busy:
                raise ValueError('Wait for active builds before live capture: ' + ', '.join(busy))
            return LiveProbe.run_profile(args.profile, args.report_dir or ROOT/'out/ai-builder-live'/stamp, args.pid)
        finally:
            lock.unlink()

    paths = [normalized_path(p) for p in args.path]
    if not (args.path or args.feature or args.query):
        paths = git_changes(args.base)
    index = read_json(NAV/'project-index.json')
    # Parse current CMake declarations, not a potentially stale generated catalog.
    import UpdateAIIndex
    catalog = UpdateAIIndex.test_catalog()
    errors = UpdateAIIndex.validate(index, catalog)
    if errors:
        raise ValueError('\n'.join(errors))
    plan = make_plan(sorted(set(paths)), args.feature, index, catalog, args.query)
    if args.action == 'plan':
        print(json.dumps(plan, ensure_ascii=False, indent=2))
        return 0
    build = args.build_dir.resolve()
    if args.action == 'doctor':
        result = preflight(plan, build)
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return 0 if result['ok'] else 2
    stamp = datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
    destination = (args.report_dir or ROOT/'out/ai-builder'/stamp).resolve()
    code, report = run_plan(plan, build, destination, args.jobs)
    print('Result: ' + str(report))
    return code


if __name__ == '__main__':
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.SubprocessError) as error:
        print('AI Builder error: ' + str(error), file=sys.stderr)
        sys.exit(2)
