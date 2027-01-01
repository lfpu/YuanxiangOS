"""Assemble a relocatable Windows YuanxiangOS SDK development distribution."""
import argparse
import hashlib
import json
import shutil
import subprocess
import tempfile
from pathlib import Path
from export_sdk import export, HERE, ROOT
from release_content import forbidden


def cmake_ignore(directory, names):
    # Windows signing templates and private-key containers are not needed
    # for freestanding YuanxiangOS application builds.
    return [name for name in names if forbidden(name)]

LLVM_TOOLS = ('clang.exe', 'clang++.exe', 'clangd.exe', 'ld.lld.exe', 'llvm-ar.exe', 'llvm-nm.exe', 'llvm-objdump.exe')


def package(args):
    output = args.output.resolve()
    if output.exists():
        raise ValueError('Output already exists: ' + str(output))
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.sdk-package-', dir=output.parent) as tmp:
        stage = Path(tmp) / 'sdk'
        export(stage)
        (stage / 'bin').mkdir()
        shutil.copy2(args.cli, stage / 'bin/yuanxiangos.exe')
        llvm_bin = stage / 'toolchain/bin'
        llvm_bin.mkdir(parents=True)
        for name in LLVM_TOOLS:
            shutil.copy2(args.llvm / 'bin' / name, llvm_bin / name)
        # Ship the explicit native compiler tool set and builtin headers only.
        # Optional DLLs and Windows runtime libraries are not part of the
        # supported freestanding AMD64 ELF application development profile.
        for resource_version in sorted((args.llvm / 'lib/clang').iterdir()):
            if resource_version.is_dir() and (resource_version / 'include').is_dir():
                shutil.copytree(resource_version / 'include', stage / 'toolchain/lib/clang' / resource_version.name / 'include')
        if not (stage / 'toolchain/lib/clang').is_dir():
            raise ValueError('Clang builtin header resources missing')
        for directory in ('bin', 'share', 'doc'):
            source = args.cmake / directory
            if source.is_dir():
                shutil.copytree(source, stage / 'tools/cmake' / directory, ignore=cmake_ignore)
        (stage / 'tools/ninja').mkdir(parents=True)
        shutil.copy2(args.ninja, stage / 'tools/ninja/ninja.exe')
        (stage / 'extensions').mkdir()
        shutil.copy2(args.vsix, stage / 'extensions/yuanxiangos-developer-1.0.0.vsix')
        (stage / 'licenses').mkdir(exist_ok=True)
        if args.licenses:
            shutil.copytree(args.licenses, stage / 'licenses', dirs_exist_ok=True)
        for name in ('install.ps1', 'uninstall.ps1', 'environment.ps1'):
            shutil.copy2(HERE / 'installer' / name, stage / name)
        metadata = json.loads((stage / 'sdk.json').read_text(encoding='utf-8'))
        metadata['distributionStatus'] = 'development-only'
        metadata['components'] = {'llvm': '23.1.7', 'cmake': '4.3.1', 'ninja': '1.13.2', 'dotnetRuntime': '8.0.34', 'vscodeExtension': '1.0.0'}
        metadata['noticeCollectionIncluded'] = bool(args.licenses)
        metadata['redistributionApproved'] = False
        metadata['licensingPolicy'] = 'closed-source-os-free-sdk-open-application-ecosystem'
        metadata['sdkDevelopmentFee'] = 0
        metadata['applicationRoyaltyRequired'] = False
        metadata['applicationLicenseChoice'] = 'developer-controlled'
        metadata['publicReleaseReviewRequired'] = True
        (stage / 'sdk.json').write_text(json.dumps(metadata, indent=2) + '\n', encoding='utf-8')
        (stage / 'licenses/NOTICE.txt').write_text('Development package only. LLVM, CMake, Ninja and .NET redistribution notices must be reviewed before public release. No redistribution approval is implied.\n', encoding='utf-8')
        files = {p.relative_to(stage).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(stage.rglob('*')) if p.is_file() and p.name != 'distribution-files.json'}
        (stage / 'distribution-files.json').write_text(json.dumps(files, indent=2) + '\n', encoding='utf-8')
        import os
        env = dict(os.environ)
        env['YUANXIANGOS_SDK_ROOT'] = str(stage)
        subprocess.run([str(stage / 'bin/yuanxiangos.exe'), 'doctor'], cwd=stage, env=env, check=True)
        stage.rename(output)
    print('[PASS] Relocatable development SDK assembled: ' + str(output))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('output', 'cli', 'llvm', 'cmake', 'ninja', 'vsix'):
        parser.add_argument('--' + name, required=True, type=Path)
    parser.add_argument('--licenses', type=Path)
    package(parser.parse_args())


if __name__ == '__main__':
    main()
