"""Verify localized MSVC dependencies without opening an engine window."""
import argparse
import pathlib
import subprocess
import tempfile
import time


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cmake', default='cmake')
    parser.add_argument('--ninja', default='ninja')
    args = parser.parse_args()
    launcher = pathlib.Path(__file__).resolve().parents[2] / 'cmake/MsvcDeps.cmake'
    with tempfile.TemporaryDirectory(prefix="engine deps' test ") as temp:
        root = pathlib.Path(temp)
        source, build = root / 'source', root / 'build'
        source.mkdir()
        used = source / '依赖.h'
        used.write_text('#define VALUE 1\n', encoding='utf-8')
        unused = source / 'unused.h'
        unused.write_text('// unused\n', encoding='utf-8')
        (source / 'a.h').write_text('#include "依赖.h"\nint a(){return VALUE;}\n', encoding='utf-8')
        (source / 'b.h').write_text('int b(){return 2;}\n', encoding='utf-8')
        (source / 'CMakeLists.txt').write_text(
            'cmake_minimum_required(VERSION 3.24)\nproject(DepsTest CXX)\n'
            f'list(PREPEND CMAKE_CXX_COMPILER_LAUNCHER "${{CMAKE_COMMAND}}" -P "{launcher.as_posix()}" --)\n'
            'set(CMAKE_CL_SHOWINCLUDES_PREFIX "Note: including file:")\n'
            'set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "Note: including file:")\n'
            'set_source_files_properties(a.h b.h PROPERTIES LANGUAGE CXX HEADER_FILE_ONLY FALSE)\n'
            'add_library(Objects OBJECT a.h b.h)\ntarget_compile_options(Objects PRIVATE /utf-8)\n', encoding='utf-8')

        def run(*command, success=True):
            result = subprocess.run(command, capture_output=True, encoding='utf-8', errors='replace')
            if (result.returncode == 0) != success:
                raise RuntimeError(result.stdout + result.stderr)
            return result.stdout + result.stderr

        def compile(success=True):
            return run(args.cmake, '--build', str(build), success=success)

        run(args.cmake, '-S', str(source), '-B', str(build), '-G', 'Ninja',
            f'-DCMAKE_MAKE_PROGRAM={args.ninja}', '-DCMAKE_CXX_COMPILER=cl')
        initial = compile()
        a = build / 'CMakeFiles/Objects.dir/a.h.obj'
        b = build / 'CMakeFiles/Objects.dir/b.h.obj'
        stamp_a, stamp_b = a.stat().st_mtime_ns, b.stat().st_mtime_ns
        deps = run(args.ninja, '-C', str(build), '-t', 'deps', 'CMakeFiles/Objects.dir/a.h.obj')
        assert used.name in deps, 'Localized header dependency was not recorded:\n' + initial + '\n' + deps
        assert 'no work to do' in compile()
        time.sleep(1.1)
        unused.write_text('// changed unused\n', encoding='utf-8')
        assert 'no work to do' in compile(), 'Unused header triggered a rebuild'
        used.write_text('#define VALUE 3\n', encoding='utf-8')
        compile()
        assert a.stat().st_mtime_ns != stamp_a, 'Used header did not rebuild its consumer'
        assert b.stat().st_mtime_ns == stamp_b, 'Unrelated object was rebuilt'
        assert 'no work to do' in compile()
        time.sleep(1.1)
        used.write_text('#error dependency regression intentional failure\n', encoding='utf-8')
        assert 'error' in compile(success=False).lower(), 'Compiler diagnostic was lost'
    print('PASS localized/Unicode dependencies, no-op, unused header, used header, unrelated object, compiler failure')


if __name__ == '__main__':
    main()
