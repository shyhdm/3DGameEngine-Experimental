"""Lossless .tex v1 bundles: ZIP64 container, manifest.json and encoded maps.

This is an offline asset container, not a GPU texture encoding. Existing PNG
bit depths are preserved. The renderer must read a map from the container
before decoding it; the current image loader does not open .tex directly.
"""
import argparse
import hashlib
import json
import zipfile
from pathlib import Path


def verify(package):
    with zipfile.ZipFile(package) as archive:
        manifest = json.loads(archive.read('manifest.json'))
        if manifest.get('format') != 'texture-bundle' or manifest.get('version') != 1:
            raise ValueError('Unsupported texture bundle')
        expected = {'manifest.json'}
        for asset in manifest['assets']:
            files = {f['relative']: f for f in asset['files']}
            if not set(asset['maps'].values()) <= files.keys():
                raise ValueError('Map references missing files')
            for relative, entry in files.items():
                name = asset['path'] + '/' + relative
                if name in expected:
                    raise ValueError('Duplicate bundle member')
                expected.add(name)
                h = hashlib.sha256()
                size = 0
                with archive.open(name) as stream:
                    for block in iter(lambda: stream.read(1024 * 1024), b''):
                        h.update(block)
                        size += len(block)
                if size != entry['size'] or h.hexdigest() != entry['sha256']:
                    raise ValueError('Corrupt map: ' + name)
        names = archive.namelist()
        if len(names) != len(expected) or set(names) != expected:
            raise ValueError('Unexpected or duplicate bundle members')
        return manifest


def pack(root, catalog, output):
    data = json.loads(catalog.read_text(encoding='utf-8'))
    data.update(format='texture-bundle', version=1)
    data['description'] = 'Lossless encoded source maps; not yet integrated with terrain painting or POM.'
    sources = []
    catalog_root = catalog.parent.resolve()
    for asset in data['assets']:
        base = (root / asset['path']).resolve()
        base.relative_to(catalog_root)
        asset['path'] = asset['id']
        for entry in asset['files']:
            source = (base / entry['relative']).resolve()
            source.relative_to(base)
            sources.append((source, asset['path'] + '/' + entry['relative']))
    # All source files must be accounted for before any source cleanup.
    actual = {p.resolve() for p in catalog_root.rglob('*') if p.is_file()}
    if actual != {p for p, _ in sources} | {catalog.resolve()}:
        raise ValueError('Unlisted source files; refusing incomplete bundle')
    output.mkdir(parents=True, exist_ok=True)
    for asset in data['assets']:
        destination = output / (asset['id'] + '.tex')
        if destination.exists():
            raise FileExistsError(destination)
        temporary = destination.with_suffix('.tex.part')
        single = dict(data, assets=[asset])
        with zipfile.ZipFile(temporary, 'x', compression=zipfile.ZIP_STORED, allowZip64=True) as archive:
            archive.writestr('manifest.json', json.dumps(single, ensure_ascii=False, indent=2).encode('utf-8'))
            for source, name in sources:
                if name.startswith(asset['path'] + '/'):
                    archive.write(source, name)
        verify(temporary)
        temporary.rename(destination)
        print(f"Verified {asset['id']}: {len(asset['files'])} files", flush=True)



if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify', type=Path)
    parser.add_argument('--root', type=Path)
    parser.add_argument('--catalog', type=Path)
    parser.add_argument('--output', type=Path, help='Directory for one .tex per material')
    args = parser.parse_args()
    if args.verify:
        print(f'Verified {len(verify(args.verify)["assets"])} materials')
    elif args.root and args.catalog and args.output:
        pack(args.root.resolve(), args.catalog.resolve(), args.output.resolve())
    else:
        parser.error('Use --verify or --root, --catalog and --output')
