"""Collect version-matched third-party notices for SDK release review."""
import argparse
import hashlib
import json
import shutil
import urllib.request
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--nuget', required=True, type=Path)
    parser.add_argument('--cmake', required=True, type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    sources = []

    def save(relative, data, source):
        target = output / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
        sources.append({'file': relative, 'source': str(source), 'sha256': hashlib.sha256(data).hexdigest()})

    def download(relative, url):
        with urllib.request.urlopen(url, timeout=30) as response:
            data = response.read(2 * 1024 * 1024 + 1)
        if not data or len(data) > 2 * 1024 * 1024 or b'<html' in data[:512].lower():
            raise ValueError('Unexpected license response: ' + url)
        save(relative, data, url)

    llvm = 'https://raw.githubusercontent.com/llvm/llvm-project/llvmorg-23.1.7/'
    for component in ('llvm', 'clang', 'clang-tools-extra', 'lld', 'compiler-rt'):
        download('LLVM/' + component + '-LICENSE.TXT', llvm + component + '/LICENSE.TXT')
    download('Ninja/COPYING', 'https://raw.githubusercontent.com/ninja-build/ninja/v1.13.2/COPYING')
    runtime = args.nuget / 'microsoft.netcore.app.runtime.win-x64/8.0.34'
    for name in ('LICENSE.TXT', 'THIRD-PARTY-NOTICES.TXT'):
        path = runtime / name
        save('dotnet/' + name, path.read_bytes(), path)
    cmake = args.cmake / 'doc/cmake'
    for path in cmake.rglob('*'):
        if path.is_file() and path.name.lower().startswith(('license', 'copying', 'copyright', 'notice')) and path.suffix.lower() != '.html':
            relative = path.relative_to(cmake).as_posix()
            if relative.startswith('html/'):
                continue
            save('CMake/' + relative, path.read_bytes(), path)
    if not (output / 'CMake/LICENSE.rst').is_file():
        raise ValueError('CMake primary license missing')
    (output / 'sources.json').write_text(json.dumps(sources, indent=2) + '\n', encoding='utf-8')
    print(f'[PASS] Collected {len(sources)} version-matched notice files for release review')
    print('[NOTICE] Collection is not a complete redistribution compliance determination or license grant.')


if __name__ == '__main__':
    main()
