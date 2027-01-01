"""Conservative SDK content checks. These supplement, not replace, human review."""
import hashlib
import re
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
LLVM_TOOLS = {'clang.exe', 'clang++.exe', 'clangd.exe', 'ld.lld.exe', 'llvm-ar.exe', 'llvm-nm.exe', 'llvm-objdump.exe'}
ROOT_FILES = {'sdk.json', 'api-files.json', 'distribution-files.json', 'install.ps1', 'uninstall.ps1', 'environment.ps1'}
DOCS = {'DEVELOPER_SDK_1_0.md', 'QUICK_START.md', 'COMPONENTS.md', 'ACCEPTANCE.md', 'LICENSING_POLICY.md', 'COMPONENT_REVIEW.md'}
SECRET = re.compile(rb'-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----|gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{40,}|AKIA[A-Z0-9]{16}')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def hash_file(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def public_sources():
    names = [line.strip() for line in (HERE / 'public-headers.txt').read_text(encoding='utf-8').splitlines() if line.strip() and not line.startswith('#')]
    result = {'sysroot/include/yuanxiangos/' + name: ROOT / 'sdk/include/yuanxiangos' / name for name in names}
    result['linker/user_x86_64.ld'] = ROOT / 'sdk/linker/user_x86_64.ld'
    allowed = (
        'templates/cli/src/main.cpp', 'templates/gui/src/main.cpp',
        'templates/dual-mode/src/main.cpp', 'templates/service/src/main.cpp',
        'templates/common/.clangd', 'templates/common/.gitignore',
        'templates/common/CMakeLists.txt', 'templates/common/.vscode/tasks.json',
        'runtime/memory.cpp', 'cmake/YuanxiangOSApplication.cmake',
        'cmake/YuanxiangOSToolchain.cmake',
    )
    for name in allowed:
        result[name] = HERE / name
    return result


def forbidden(name):
    parts = name.lower().split('/')
    leaf = parts[-1]
    return any(part in {'.git', '.ssh', '__pycache__', 'node_modules', '.yuagent', '.antcode'} for part in parts) or leaf in {'.env', 'id_rsa', 'id_ed25519', 'authorized_keys', 'known_hosts', 'shadow', 'credentials.json'} or leaf.startswith('.env.') or Path(leaf).suffix in {'.iso', '.img', '.vhd', '.vhdx', '.pem', '.key', '.pfx', '.p12', '.ppk', '.pdb', '.pyc', '.xap', '.gapp'}


def inspect_vsix(path, license_path):
    expected = {'[Content_Types].xml', 'extension.vsixmanifest', 'extension/LICENSE.txt', 'extension/extension.js', 'extension/package.json', 'extension/readme.md'}
    with zipfile.ZipFile(path) as archive:
        names = [item.filename for item in archive.infolist() if not item.is_dir()]
        require(len(names) == len(set(names)) and set(names) == expected, 'Unexpected VSIX content')
        require(all(item.file_size <= 1024 * 1024 for item in archive.infolist()), 'Unexpected VSIX entry size')
        require(archive.read('extension/LICENSE.txt') == license_path.read_bytes(), 'VSIX license mismatch')
        import json
        metadata = json.loads(archive.read('extension/package.json'))
        require(metadata.get('license') == 'SEE LICENSE IN LICENSE.txt', 'VSIX has incorrect license metadata')
        require(not metadata.get('dependencies'), 'Unexpected VSIX runtime dependencies')
        require(archive.read('extension/extension.js') == (HERE / 'vscode/extension.js').read_bytes(), 'VSIX implementation differs from reviewed source')
        for name in names:
            require(not forbidden(name) and not SECRET.search(archive.read(name)), 'Suspicious VSIX content: ' + name)


def verify_content(root, inventory):
    sources = public_sources()
    required = set(sources) | ROOT_FILES | {'bin/yuanxiangos.exe', 'extensions/yuanxiangos-developer-1.0.0.vsix', 'tools/ninja/ninja.exe'} | {'toolchain/bin/' + name for name in LLVM_TOOLS}
    names = set(inventory) | {'distribution-files.json'}
    require(required <= names, 'Required public SDK files missing')
    for name in sorted(names):
        require(not forbidden(name), 'Forbidden SDK content: ' + name)
        parts = name.split('/')
        if name in sources:
            require(hash_file(root / name) == hash_file(sources[name]), 'Exported first-party source differs: ' + name)
        elif name in ROOT_FILES or name == 'bin/yuanxiangos.exe' or name == 'tools/ninja/ninja.exe' or name == 'extensions/yuanxiangos-developer-1.0.0.vsix':
            pass
        elif len(parts) == 2 and parts[0] == 'docs' and parts[1] in DOCS:
            pass
        elif len(parts) == 3 and parts[:2] == ['toolchain', 'bin'] and parts[2] in LLVM_TOOLS:
            pass
        elif len(parts) >= 6 and parts[:3] == ['toolchain', 'lib', 'clang'] and parts[4] == 'include' and re.fullmatch(r'[0-9]+(?:\.[0-9]+)*', parts[3]):
            require(Path(name).suffix.lower() not in {'.exe', '.dll', '.lib', '.a', '.obj', '.o'}, 'Unexpected Clang binary resource')
        elif len(parts) >= 4 and parts[:2] == ['tools', 'cmake'] and parts[2] in {'bin', 'share', 'doc'}:
            if parts[2] == 'bin':
                require(len(parts) == 4 and parts[3] in {'cmake.exe', 'cmake-gui.exe', 'cmcldeps.exe', 'cpack.exe', 'ctest.exe'}, 'Unexpected CMake executable')
        elif parts[0] == 'licenses':
            require(Path(name).suffix.lower() in {'', '.txt', '.json', '.rst', '.md'}, 'Unexpected license file type')
            require(not any(part.startswith('release-review') for part in parts), 'Private reviewer record must not be bundled')
        else:
            raise ValueError('Unexpected SDK path: ' + name)
        path = root / name
        if path.stat().st_size <= 8 * 1024 * 1024 and Path(name).suffix.lower() not in {'.exe', '.vsix', '.png', '.jpg', '.gif', '.ico', '.pdf', '.zip', '.gz'}:
            require(not SECRET.search(path.read_bytes()), 'Potential credential in SDK file: ' + name)
    inspect_vsix(root / 'extensions/yuanxiangos-developer-1.0.0.vsix', root / 'licenses/yuanxiangos/LICENSE-SDK.txt')
    return {'publicSourceFilesVerified': len(sources), 'contentPathsVerified': len(names), 'vsixLicenseVerified': True, 'credentialPatternScanPassed': True}
