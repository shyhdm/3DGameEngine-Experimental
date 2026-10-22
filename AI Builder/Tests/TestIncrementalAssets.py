"""No-window regression for per-file runtime asset synchronization."""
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
    module = pathlib.Path(__file__).resolve().parents[2] / 'cmake/RuntimeAssets.cmake'
    with tempfile.TemporaryDirectory(prefix="engine assets' test ") as temp:
        root = pathlib.Path(temp)
        source, build = root / 'source', root / 'build'
        source.mkdir()
        assets = source / 'assets'
        (assets / 'nested folder').mkdir(parents=True)
        first, second = assets / 'one.txt', assets / 'nested folder/two.txt'
        first.write_text('one', encoding='utf-8')
        second.write_text('two', encoding='utf-8')
        (source / 'seed.txt').write_text('generated', encoding='utf-8')
        (source / 'CMakeLists.txt').write_text(
            'cmake_minimum_required(VERSION 3.24)\nproject(AssetTest NONE)\n'
            f'include("{module.as_posix()}")\n'
            'set(generated "${CMAKE_CURRENT_SOURCE_DIR}/assets/generated.txt")\n'
            'add_custom_command(OUTPUT "${generated}" COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/seed.txt" "${generated}" DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/seed.txt")\n'
            'engine_sync_assets(RuntimeAssets "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${CMAKE_CURRENT_BINARY_DIR}/bin/assets" "${generated}")\n', encoding='utf-8')

        def run(*command):
            result = subprocess.run(command, capture_output=True, text=True)
            if result.returncode:
                raise RuntimeError(result.stdout + result.stderr)
            return result.stdout

        def sync():
            return run(args.cmake, '--build', str(build), '--target', 'RuntimeAssets')

        run(args.cmake, '-S', str(source), '-B', str(build), '-G', 'Ninja',
            f'-DCMAKE_MAKE_PROGRAM={args.ninja}')
        sync()
        dest = build / 'bin/assets'
        copied_first, copied_second = dest / 'one.txt', dest / 'nested folder/two.txt'
        assert copied_first.read_text() == 'one'
        assert copied_second.read_text() == 'two'
        assert (dest / 'generated.txt').read_text() == 'generated', 'Generated asset missing on first build'
        stamp = copied_second.stat().st_mtime_ns
        assert 'no work to do' in sync()
        time.sleep(1.1)
        first.write_text('updated', encoding='utf-8')
        sync()
        assert copied_first.read_text() == 'updated'
        assert copied_second.stat().st_mtime_ns == stamp, 'Unchanged asset was recopied'
        assert 'no work to do' in sync()
        added = assets / "new's file.txt"
        added.write_text('new', encoding='utf-8')
        sync()
        assert (dest / added.name).read_text() == 'new', 'New asset not discovered'
        copied_first.unlink()
        sync()
        assert copied_first.read_text() == 'updated', 'Missing deployed asset not repaired'
        assert copied_second.stat().st_mtime_ns == stamp
        assert 'no work to do' in sync()
    print('PASS initial/generated sync, no-op, changed-only copy, new asset, missing output, spaces/apostrophes')


if __name__ == '__main__':
    main()
