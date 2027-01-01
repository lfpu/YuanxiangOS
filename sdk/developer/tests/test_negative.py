"""Negative host acceptance for the independently distributed YuanxiangOS CLI."""
import argparse
import os
import struct
import subprocess
import tempfile
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', required=True, type=Path)
    parser.add_argument('--cli', required=True, type=Path)
    args = parser.parse_args()
    sdk = args.sdk.resolve()
    cli = args.cli.resolve()
    env = dict(os.environ, YUANXIANGOS_SDK_ROOT=str(sdk))
    env['PATH'] = str(Path(os.environ['SystemRoot']) / 'System32')
    for name in ('CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'CPATH', 'LIBRARY_PATH'):
        env[name] = 'invalid-host-toolchain'
    passed = 0
    with tempfile.TemporaryDirectory(prefix='YuanxiangOS SDK Negative ') as directory:
        root = Path(directory) / '\u4e2d\u6587\u5de5\u7a0b'
        root.mkdir()
        def run(arguments, cwd=root, success=True):
            nonlocal passed
            result = subprocess.run([str(cli), *arguments], cwd=cwd, env=env, capture_output=True, text=True, errors='replace', timeout=90)
            if (result.returncode == 0) != success:
                raise AssertionError((arguments, result.returncode, result.stdout, result.stderr))
            passed += 1
            print('[PASS]', ' '.join(arguments), 'accepted' if success else 'rejected')
        run(['new', 'NegativeSmoke', '--type', 'cli', '--id', '14001'])
        project = root / 'NegativeSmoke'
        run(['build', '--release'], project)
        artifact = project / '.yuanxiangos-build/Release/applications/NegativeSmoke.xap'
        original = artifact.read_bytes()
        assert not list(artifact.parent.glob('*.gapp')), 'Legacy application output unexpectedly generated'
        run(['inspect', str(artifact)])
        archive = root / 'NegativeSmoke.zip'
        run(['pack', str(artifact), str(archive)])
        import zipfile
        import json
        import hashlib
        with zipfile.ZipFile(archive) as package:
            assert set(package.namelist()) == {'NegativeSmoke.xap', 'package.json'}
            assert package.read('NegativeSmoke.xap') == original
            metadata = json.loads(package.read('package.json'))
            assert metadata['file'] == 'NegativeSmoke.xap'
            assert metadata['sha256'] == hashlib.sha256(original).hexdigest()
            assert metadata['abi'] == '0x00040000'
        print('[PASS] XAP distribution archive preserves executable bytes and ABI')
        run(['new', 'NegativeSmoke', '--type', 'cli', '--id', '14001'], success=False)
        run(['new', '../Escape', '--type', 'cli', '--id', '14002'], success=False)
        run(['new', 'BadId', '--type', 'cli', '--id', '3'], success=False)
        run(['new', 'BadType', '--type', 'internal', '--id', '14002'], success=False)
        config = project / 'yuanxiangos.toml'
        original_config = config.read_text(encoding='utf-8')
        for bad in (original_config.replace('x86_64', 'i386'), original_config.replace('0x00040000', '0x00030000'), original_config.replace('manifest = 2', 'manifest = 1'), original_config.replace('max_arguments = 32', 'max_arguments = 33'), original_config + '\nmanifest = 2\n'):
            config.write_text(bad, encoding='utf-8')
            run(['build'], project, success=False)
        config.write_text(original_config, encoding='utf-8')
        phoff = struct.unpack_from('<Q', original, 32)[0]
        signature = struct.pack('<4I', 0x50504147, 2, 320, 262144)
        manifest = original.index(signature)
        mutations = (
            ('elf32', 4, '<B', 1), ('machine', 18, '<H', 3),
            ('et-dyn', 16, '<H', 3), ('entry', 24, '<Q', 0x100000),
            ('writable-executable', phoff + 4, '<I', 7),
            ('interpreter', phoff, '<I', 3),
            ('image-budget', phoff + 40, '<Q', 253 * 4096),
            ('outside-user-range', phoff + 16, '<Q', 0x8080000000),
            ('manifest-version', manifest + 4, '<I', 1),
            ('manifest-abi', manifest + 12, '<I', 0x30000),
            ('manifest-id', manifest + 16, '<I', 3),
            ('manifest-reserved', manifest + 156, '<I', 1),
            ('manifest-policy', manifest + 144, '<I', 3),
            ('manifest-mode', manifest + 140, '<I', 4),
            ('manifest-flags', manifest + 20, '<I', 1),
        )
        for name, offset, fmt, value in mutations:
            damaged = bytearray(original)
            struct.pack_into(fmt, damaged, offset, value)
            path = root / (name + '.xap')
            path.write_bytes(damaged)
            run(['inspect', str(path)], success=False)
        truncated = root / 'truncated.xap'
        truncated.write_bytes(original[:63])
        run(['inspect', str(truncated)], success=False)
        source = project / 'src/main.cpp'
        source.write_text(source.read_text(encoding='utf-8') + '\n#error intentional_failed_build\n', encoding='utf-8')
        run(['build'], project, success=False)
        if artifact.exists():
            raise AssertionError('Failed compilation left a publishable artifact')
        run(['clean'], project)
        if (project / '.yuanxiangos-build').exists() or not source.exists():
            raise AssertionError('Clean violated project preservation')
    print(f'[PASS] {passed} independent CLI positive/negative checks')


if __name__ == '__main__':
    main()
