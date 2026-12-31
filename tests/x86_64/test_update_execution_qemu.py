"""Real signed Ring3 execution across persistent A/B update fixture boots.

This is an executable lifecycle proof, not full OS kernel Secure Boot.
All writable media are newly created disposable regular files.
"""
import argparse
import hashlib
import shutil
import struct
import subprocess
import tempfile
import time
from pathlib import Path

from test_update_storage_qemu import (ROOT, WORK, SECTOR, DISK_BYTES, SIGNATURE,
    JOURNAL, A, B, RECOVERY, SLOT_BYTES, signature, commit)

DATA = WORK / 'execution'
P = '[UPDATE-EXECUTION-FIXTURE] '


def make_disk(path):
    data = bytearray(b'\xa5' * DISK_BYTES)
    data[SIGNATURE:SIGNATURE+SECTOR] = signature()
    data[JOURNAL:JOURNAL+32*SECTOR] = bytes(32*SECTOR)
    for offset, name in ((A, 'confirmed'), (RECOVERY, 'recovery')):
        image = (DATA / (name + '.elf')).read_bytes()
        data[offset:offset+len(image)] = image
    with path.open('xb') as stream:
        stream.write(data)
    return data


def state(revision, phase, attempts, pending=False, active=0):
    old = (DATA / 'confirmed.elf').read_bytes()
    new = (DATA / 'candidate.elf').read_bytes()
    confirmed_release = 42 if active else 41
    confirmed_digest = hashlib.sha256(new if active else old).digest()
    return struct.pack('<8sIBBHIIQQ32sQ32s', b'GRUPSTA1', 1, active, phase, 0,
                       attempts, 0, revision, confirmed_release, confirmed_digest,
                       42 if pending else 0, hashlib.sha256(new).digest() if pending else bytes(32))


def boot(qemu, firmware, mode, stage, disk, directory, label, required=(),
         readonly=False, failure=False, executed=None):
    resolved = disk.resolve()
    assert WORK.resolve() in resolved.parents and resolved.is_file() and not disk.is_symlink()
    assert resolved.stat().st_size == DISK_BYTES
    serial = directory / (label + '.log')
    serial.write_bytes(b'')
    iso = WORK / (mode + '-execution-' + stage + '.iso')
    assert iso.is_file()
    command = [qemu, '-machine', 'pc', '-cpu', 'max', '-m', '512', '-smp', '1',
               '-cdrom', str(iso), '-boot', 'd', '-display', 'none', '-monitor', 'none',
               '-serial', 'file:' + str(serial), '-nic', 'none', '-no-reboot', '-no-shutdown',
               '-drive', 'if=none,id=update0,format=raw,cache=directsync,file=' + str(resolved)
               + (',readonly=on' if readonly else ''),
               '-device', 'virtio-blk-pci-non-transitional,drive=update0']
    if mode == 'headless':
        command.extend(('-vga', 'none'))
    if firmware:
        variables = directory / (label + '-vars.fd')
        shutil.copyfile(firmware.parent / 'edk2-i386-vars.fd', variables)
        command.extend(('-drive', 'if=pflash,format=raw,unit=0,readonly=on,file=' + str(firmware),
                        '-drive', 'if=pflash,format=raw,unit=1,file=' + str(variables)))
    with (directory / (label + '-stderr.log')).open('wb') as stderr:
        process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=stderr)
        try:
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                text = serial.read_text(encoding='utf-8', errors='replace')
                if P + 'FAIL RESOURCE RETAINED' in text:
                    raise AssertionError(label + ': process resource leak')
                if P + 'FAIL' in text or P + 'PASS' in text:
                    break
                if process.poll() is not None:
                    raise RuntimeError(label + ': QEMU exited')
                time.sleep(0.2)
            else:
                raise TimeoutError(label + ': missing completion marker: ' + str(serial))
            assert (P + ('FAIL' if failure else 'PASS')) in text, (label, serial)
            assert (P + ('PASS' if failure else 'FAIL')) not in text, (label, serial)
            for marker in required:
                assert P + marker in text, (label, marker)
            assert '[UPDATE-FIXTURE] PASS' in text
            assert '[VIRTIO-BLK] MODERN PCI READY' in text
            assert '[RUNTIME] READY ' + mode.upper() in text
            assert not ('[BLOCK-WRITE-FIXTURE] AUTHORIZED' in text)
            for name in ('CONFIRMED', 'CANDIDATE', 'RECOVERY'):
                marker = '[UPDATE-EXECUTION] ' + name + ' CPL3 EXECUTED'
                assert text.count(marker) == (1 if executed == name else 0), (label, marker)
            if firmware:
                assert '[BOOT64] Firmware: UEFI x64' in text
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=10)
    print('PASS:', label, flush=True)


def run(qemu, firmware, mode):
    directory = Path(tempfile.mkdtemp(prefix='update-execution-', dir=WORK))
    print('Evidence directory:', directory, flush=True)
    disk = directory / 'fixture.raw'
    expected = make_disk(disk)
    def stage(name, label, markers=(), readonly=False, failure=False, executed=None):
        boot(qemu, firmware, mode, name, disk, directory, label,
             markers, readonly, failure, executed)
    def exact(label):
        assert disk.read_bytes() == expected, label + ': unexpected disk change'
    lifecycle = 'DISPATCH EXIT REAP PMM PASS'
    durable = 'ATTEMPT DURABLE BEFORE EXECUTION PASS'
    stage('initialize', 'initialize', ('SIGNED BASELINE INITIALIZED PASS',))
    commit(expected, 1, b'')
    commit(expected, 2, state(1, 0, 0))
    exact('initialize')
    stage('verify', 'confirmed-before-install', (lifecycle,), True, executed='CONFIRMED')
    exact('confirmed-before-install')
    stage('install', 'install', ('SIGNED ELF INSTALLED PASS',))
    commit(expected, 3, state(2, 1, 0, True))
    commit(expected, 4, state(3, 2, 2, True))
    new = (DATA / 'candidate.elf').read_bytes()
    padded = new + bytes((-len(new)) % SECTOR)
    expected[B:B+len(padded)] = padded
    exact('install')
    for attempt in (1, 2):
        label = 'trial-' + str(attempt)
        stage('trial', label, (durable, lifecycle), executed='CANDIDATE')
        commit(expected, 4+attempt, state(3+attempt, 3, 2-attempt, True))
        exact(label)
    stage('trial', 'trial-exhausted', ('EXHAUSTED EXECUTION DENIED PASS',))
    exact('trial-exhausted')
    stage('fallback', 'fallback', (lifecycle,), executed='CONFIRMED')
    commit(expected, 7, state(6, 0, 0))
    exact('fallback')
    stage('recover', 'recovery-not-needed', readonly=True, failure=True)
    exact('recovery-not-needed')
    expected[A+4096] ^= 1
    with disk.open('r+b') as stream:
        stream.seek(A+4096)
        stream.write(expected[A+4096:A+4097])
    stage('verify', 'tampered-confirmed-denied', readonly=True, failure=True)
    exact('tampered-confirmed-denied')
    stage('recover', 'signed-recovery', (lifecycle,), True, executed='RECOVERY')
    exact('signed-recovery')
    expected[RECOVERY+4096] ^= 1
    with disk.open('r+b') as stream:
        stream.seek(RECOVERY+4096)
        stream.write(expected[RECOVERY+4096:RECOVERY+4097])
    stage('recover', 'tampered-recovery-denied', readonly=True, failure=True)
    exact('tampered-recovery-denied')
    print('PASS: signed execution, bounded trials, rollback and independent recovery', flush=True)

    disk = directory / 'confirmation.raw'
    expected = make_disk(disk)
    stage('initialize', 'confirm-initialize', ('SIGNED BASELINE INITIALIZED PASS',))
    commit(expected, 1, b'')
    commit(expected, 2, state(1, 0, 0))
    exact('confirm-initialize')
    stage('install', 'confirm-install', ('SIGNED ELF INSTALLED PASS',))
    commit(expected, 3, state(2, 1, 0, True))
    commit(expected, 4, state(3, 2, 2, True))
    expected[B:B+len(padded)] = padded
    exact('confirm-install')
    stage('confirm', 'candidate-confirmation', (durable, lifecycle, 'EXECUTED CANDIDATE CONFIRMED PASS'), executed='CANDIDATE')
    commit(expected, 5, state(4, 3, 1, True))
    commit(expected, 6, state(5, 0, 0, active=1))
    exact('candidate-confirmation')
    stage('verify', 'confirmed-b-readonly', (lifecycle,), True, executed='CANDIDATE')
    exact('confirmed-b-readonly')
    print('PASS: confirmed executable survives separate boot; full-disk comparisons passed', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--firmware', type=Path)
    parser.add_argument('--mode', choices=('desktop', 'headless'), default='headless')
    args = parser.parse_args()
    if not Path(args.qemu).is_file():
        parser.error('QEMU executable not found')
    if args.firmware and not args.firmware.is_file():
        parser.error('Firmware not found')
    run(args.qemu, args.firmware, args.mode)


if __name__ == '__main__':
    main()
