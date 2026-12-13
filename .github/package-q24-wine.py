"""Package the entire Wine ABI closure from one Proton make build."""
import hashlib
import json
import os
from pathlib import Path
import stat
import subprocess
import sys

HERE = Path(__file__).resolve().parent
PINS = json.loads((HERE/'q24-coherent-pins.json').read_text())
EXPECTED = json.loads((HERE/'q24-wine-inventory.json').read_text())
# The ZLUDA bridge component owns nvcuda; Wine's stub must never ship over it.
BRIDGE_OWNED = {'files/lib/wine/i386-windows/nvcuda.dll', 'files/lib/wine/x86_64-windows/nvcuda.dll'}


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def require(test, message):
    if not test:
        raise ValueError(message)


def checkout(root):
    return subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD'],text=True).strip()


def wine_sources(build):
    root = HERE.parent
    source = checkout(root/'wine')
    require(source == PINS['checkout']['wine'], 'Wine checkout differs')
    patches = {name: sha for name,sha in PINS['patches'].items() if name.startswith('patches/wine/')}
    actual = {path.relative_to(root).as_posix(): digest(path) for path in (root/'patches/wine').glob('*.patch')}
    require(actual == patches, 'Wine patch set differs')
    sources = {name: digest(build/name) for name in PINS['effective_source'] if name.startswith('src-wine/')}
    require(sources == {name:sha for name,sha in PINS['effective_source'].items() if name.startswith('src-wine/')},
            'Compiled Wine sources differ from the reviewed files')
    return {'wine':source,'patches':patches,'effective_source':sources,
            'review_manifest_sha256':PINS['review_manifest_sha256']}


def inventory(root):
    tree = {}
    for name in EXPECTED['roots']:
        node = root/name
        paths = [node, *node.rglob('*')] if node.is_dir() else [node]
        for path in paths:
            rel = path.relative_to(root).as_posix()
            if rel in BRIDGE_OWNED:
                continue
            st = path.lstat()
            info = {'mode':stat.S_IMODE(st.st_mode)}
            if path.is_symlink():
                info.update(type='symlink',target=os.readlink(path))
            elif stat.S_ISDIR(st.st_mode):
                info.update(type='directory')
            elif stat.S_ISREG(st.st_mode):
                info.update(type='file',size=st.st_size,sha256=digest(path))
            else:
                raise ValueError(f'Unsupported Wine file type: {rel}')
            tree[rel] = info
    strip = {path: {key:value for key,value in row.items() if key in ('type','target')}
             for path,row in tree.items()}
    if strip != EXPECTED['nodes']:
        missing = sorted(EXPECTED['nodes'].keys() - strip.keys())
        extra = sorted(strip.keys() - EXPECTED['nodes'].keys())
        changed = sorted(path for path in strip.keys() & EXPECTED['nodes'].keys()
                         if strip[path] != EXPECTED['nodes'][path])
        raise ValueError(f'Wine inventory differs from B2c: missing={missing}, extra={extra}, changed={changed}')
    return tree


def main():
    build, output = map(Path,sys.argv[1:])
    out = build/'dist'
    sources = wine_sources(build)
    for name in EXPECTED['roots']:
        if not name.startswith('files/lib/wine/'):
            continue
        for path in (out/name).rglob('*'):
            if path.is_file() and not path.is_symlink():
                path.chmod(path.stat().st_mode & ~0o222)
    tree = inventory(out)
    archive = output/'wine-payload.tar.gz'
    excludes = [f'--exclude={name}' for name in sorted(BRIDGE_OWNED)]
    subprocess.run(['tar','-C',str(out),'-czf',str(archive),*excludes,'--',*EXPECTED['roots']],check=True)
    receipt = {'schema':1,'head':checkout(HERE.parent),'base':EXPECTED['base'],'sources':sources,
               'roots':EXPECTED['roots'],'excluded_bridge_owned':sorted(BRIDGE_OWNED),'files':tree,
               'baseline_inventory_sha256':digest(HERE/'q24-wine-inventory.json'),
               'archive':{'name':archive.name,'sha256':digest(archive),'bytes':archive.stat().st_size}}
    (output/'WINE-PAYLOAD.json').write_text(json.dumps(receipt,indent=2)+'\n')


if __name__ == '__main__':
    main()
