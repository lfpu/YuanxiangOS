"""Build a disposable CPU-load application without changing production apps."""
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/yuanxiang-desktop-refinement/load-fixture'


def main():
    source = WORK / 'source'
    source.mkdir(parents=True, exist_ok=True)
    original = (ROOT / 'apps/stdio_probe/probe.cpp').read_text(encoding='utf-8')
    anchor = "        if (scenario[0] == 'L') {"
    assert original.count(anchor) == 1
    text = original.replace(anchor, "        if (scenario[0] == 'Z') {\n            for (;;) asm volatile(\"pause\" ::: \"memory\");\n        }\n" + anchor)
    (source / 'probe.cpp').write_text(text, encoding='utf-8')
    (source / 'Makefile').write_text('SDK = ' + str(ROOT / 'sdk') + '\nOUT = ' + str(WORK / 'applications') + '\nAPP_NAME = StdioProbe\nSOURCES = probe.cpp\ninclude $(SDK)/build/user_app.mk\n', encoding='utf-8')
    subprocess.run(['make', '-C', str(source), 'ARCH=x86_64'], check=True)
    candidate = WORK / 'applications/x86_64/StdioProbe.gapp'
    assert candidate.is_file()
    base = WORK.parent
    apps = sorted((base / 'applications').glob('*.gapp'))
    assert len(apps) == 9
    shutil.copyfile(base / 'desktop.cfg', WORK / 'desktop.cfg')
    subprocess.run(['python3', str(ROOT / 'sdk/build/package_iso.py'), '--arch', 'x86_64', '--kernel', str(base / 'kernel/kernel.bin'), '--grub', str(WORK / 'desktop.cfg'), '--output', str(WORK / 'desktop.iso'), '--efi-image', str(ROOT / 'build/toolchain/efi.img'), *map(str, apps), str(candidate)], cwd=ROOT, check=True)
    print('PASS: disposable CPU-load fixture packaged; production source and images unchanged')


if __name__ == '__main__':
    main()
