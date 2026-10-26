"""Query and validate the engine's AI navigation; standard library only.

Run from any directory: python UtilitiesTools/UpdateAIIndex.py --check
After reviewing semantic index changes: --refresh
Query feature metadata (does not load the full manifest): --find 阴影
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import sys

if hasattr(sys.stdout, 'reconfigure'):
    sys.stdout.reconfigure(encoding='utf-8')

ROOT = Path(__file__).resolve().parents[1]
NAV = ROOT / 'AI Builder/Navigation'
EXTENSIONS = {'.h', '.hpp', '.inl', '.cpp', '.cmake', '.glsl', '.hlsl',
              '.comp', '.vert', '.frag', '.geom', '.lua', '.py', '.ps1', '.json'}
SCAN_DIRS = ('src', 'cmake', 'Assets/Shaders', 'Assets/Scripts',
             'UtilitiesTools', 'AI Builder/Tests', 'AI Builder/Profiles')
ROOT_FILES = ('CMakeLists.txt', 'CMakePresets.json', 'vcpkg.json', 'AGENTS.md')


def load(path):
    return json.loads(path.read_text(encoding='utf-8'))


def dump(data):
    return json.dumps(data, ensure_ascii=False, indent=2) + '\n'


def fingerprint(path):
    # Ignore checkout newline policy; hashes should survive Git CRLF conversion.
    return hashlib.sha256(path.read_bytes().replace(b'\r\n', b'\n')).hexdigest()


def snapshot():
    paths = {ROOT / p for p in ROOT_FILES if (ROOT / p).is_file()}
    for folder in SCAN_DIRS:
        paths.update(p for p in (ROOT / folder).rglob('*')
                     if p.is_file() and p.suffix.lower() in EXTENSIONS
                     and not {'__pycache__', 'Compiled'}.intersection(p.parts))
    return {p.relative_to(ROOT).as_posix(): fingerprint(p)
            for p in sorted(paths)}


def test_catalog():
    """Extract literal declarations, not a general CMake interpreter.

    Authoritative enabled tests still come from ctest -N. CMake foreach source
    templates are expanded only for their literal list of values.
    """
    cmake = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')
    declarations = []
    for match in re.finditer(r'add_test\(NAME\s+(\S+)\s+COMMAND\s+([^\s)]+)', cmake):
        declarations.append(dict(name=match[1], target=match[2],
                                 cmake_line=cmake.count('\n', 0, match.start()) + 1))
    templates = {}
    for match in re.finditer(r'foreach\((\w+)\s+([^()]+)\)', cmake):
        templates[match[1]] = match[2].split()
    sources = []
    for match in re.finditer(r'add_(?:executable|library)\(\s*(\S+)\s+(?:SHARED\s+)?"?\$\{ENGINE_TEST_SOURCE_DIR\}/([^"\s)]+)', cmake):
        pairs = [(match[1], match[2])]
        for variable, values in templates.items():
            token = '${' + variable + '}'
            if token in match[1] or token in match[2]:
                pairs = [(target.replace(token, value), file.replace(token, value))
                         for target, file in pairs for value in values]
        for target, file in pairs:
            sources.append(dict(target=target, path='AI Builder/Tests/' + file))
    return dict(schema_version=1,
                warning='CMake declarations only; not enabled-test or pass status. Use ctest -N for the selected build. Standalone scripts are not all registered.',
                files=sorted(p.relative_to(ROOT).as_posix()
                             for p in (ROOT / 'AI Builder/Tests').iterdir()
                             if p.suffix in {'.cpp', '.h', '.py', '.ps1'}),
                sources=[dict(target=target, path=path) for target, path in
                         sorted({(x['target'], x['path']) for x in sources})],
                ctest_declarations=declarations)


def validate(index, catalog):
    errors = []
    # Keep the project-owned header implementation rule enforceable at the entry.
    for folder in ('src', 'Assets/Scripts/Scene', 'AI Builder/Tests', 'UtilitiesTools'):
        for source in (ROOT / folder).rglob('*'):
            if source.is_file() and source.suffix.lower() in {'.cpp', '.cc', '.cxx'}:
                errors.append('Project-owned C++ implementation must use .h: ' + source.relative_to(ROOT).as_posix())
    ids = set()
    names = {test['name'] for test in catalog['ctest_declarations']}
    cmake = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')
    for item in index['features']:
        ident = item['id']
        if ident in ids:
            errors.append('Duplicate feature id: ' + ident)
        ids.add(ident)
        for key in ('entry', 'related', 'test_files'):
            for value in item[key]:
                path = ROOT / value
                if Path(value).is_absolute() or '..' in Path(value).parts or not path.exists():
                    errors.append(f'{ident}: invalid {key} path: {value}')
        for script in item.get('script_tests', []):
            path = script['path']
            if path not in item['test_files'] or not (ROOT / path).is_file():
                errors.append(f'{ident}: standalone script must exist in test_files: {path}')
            if script['kind'] not in {'python-stdlib', 'manual'}:
                errors.append(f'{ident}: unsupported standalone test kind: {script["kind"]}')
        for name in item['ctest']:
            if name not in names:
                errors.append(f'{ident}: unknown CTest name: {name}')
        for option in item['cmake_options']:
            if not re.search(r'option\(' + re.escape(option) + r'\b', cmake):
                errors.append(f'{ident}: unknown CMake option: {option}')
    for source in catalog['sources']:
        path = source['path']
        if not (ROOT / path).is_file():
            errors.append('Missing CMake test source: ' + path)
    return errors


def feature_map(index):
    lines = ['# 功能导航（自动生成）', '',
             '人工编辑 project-index.json 后刷新本表；路径相对于项目根目录。', '',
             '| 功能 / id | 关键词 | 首读入口 | 测试 |',
             '| --- | --- | --- | --- |']
    for item in index['features']:
        links = '<br>'.join(f'[`{p}`](../../{p.replace(" ", "%20")})' for p in item['entry'])
        tests = '<br>'.join(item['ctest']) or '见结构化索引中的脚本/说明'
        lines.append(f'| {item["title"]}<br>`{item["id"]}` | {"、".join(item["keywords"])} | {links} | {tests} |')
    lines.extend(['', '关联实现、着色器、测试文件、构建开关与限制见 project-index.json。', ''])
    return '\n'.join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--check', action='store_true')
    mode.add_argument('--refresh', action='store_true')
    mode.add_argument('--find', metavar='KEYWORD')
    args = parser.parse_args()
    index_path = NAV / 'project-index.json'
    index = load(index_path)
    if args.find:
        term = args.find.casefold()
        matches = [item for item in index['features']
                   if term in json.dumps(item, ensure_ascii=False).casefold()]
        print(dump(matches), end='')
        return 0 if matches else 1
    catalog = test_catalog()
    errors = validate(index, catalog)
    if errors:
        print('\n'.join(errors))
        return 2
    files = snapshot()
    # Manual docs are hashed separately so silently stale generated summaries fail.
    doc_paths = [p for p in (ROOT / 'AI Builder').rglob('*.md')
                 if p.name != 'Feature-Map.md']
    doc_paths.append(index_path)
    documents = {p.relative_to(ROOT).as_posix(): fingerprint(p)
                 for p in sorted(doc_paths)}
    manifest = dict(schema_version=1, algorithm='sha256-normalized-newlines', scan_dirs=list(SCAN_DIRS),
                    files=files, documents=documents,
                    semantic_review='Refresh certifies a snapshot, not semantic accuracy or test success.')
    outputs = {NAV / 'source-manifest.json': dump(manifest),
               NAV / 'test-catalog.json': dump(catalog),
               NAV / 'Feature-Map.md': feature_map(index)}
    if args.refresh:
        for path, content in outputs.items():
            if not path.exists() or path.read_text(encoding='utf-8') != content:
                path.write_text(content, encoding='utf-8', newline='\n')
        print(f'Refreshed: {len(index["features"])} features, {len(files)} source files, {len(catalog["files"])} test/fixture files. Review of feature descriptions is still required.')
        return 0
    old_path = NAV / 'source-manifest.json'
    old = load(old_path) if old_path.exists() else {}
    for section in ('files', 'documents'):
        current = manifest[section]
        previous = old.get(section, {})
        for path in sorted(current.keys() - previous.keys()):
            print('ADDED ' + path)
        for path in sorted(previous.keys() - current.keys()):
            print('REMOVED ' + path)
        for path in sorted(current.keys() & previous.keys()):
            if current[path] != previous[path]:
                print('CHANGED ' + path)
    stale = [str(p.relative_to(ROOT)) for p, content in outputs.items()
             if not p.exists() or p.read_text(encoding='utf-8') != content]
    if stale:
        print('STALE: ' + ', '.join(stale))
        print('Review source and semantic index changes, then run --refresh.')
        return 1
    print(f'OK: {len(index["features"])} features; paths, test references and {len(files)} source hashes match. This is not a test-pass claim.')
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print('Index error: ' + str(error), file=sys.stderr)
        sys.exit(2)
