"""Generate bounded AMD64 Ring3 negative-authorization program for Web fixture only."""
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUTPUT = ROOT / 'build/phase73-web-fixture/generated/web_ownership_probe.h'


def main():
    code = bytearray()
    failures = []

    def emit(data):
        code.extend(data)

    def immediate(opcode, value):
        emit(bytes([opcode]) + struct.pack('<I', value))

    def expect_denied():
        emit(bytes.fromhex('83 f8 f3 0f 85'))  # cmp eax,-13; jne rel32
        failures.append(len(code))
        emit(bytes(4))

    def call(number, length):
        immediate(0xb8, number)
        emit(bytes.fromhex('48 89 e3'))  # mov rbx,rsp: valid private destination
        immediate(0xb9, length)
        emit(bytes.fromhex('31 d2 31 f6 31 ff cd 80'))
        expect_denied()

    # Reserve 4096 bytes of valid mapped private user stack.
    emit(bytes.fromhex('48 81 ec 00 10 00 00'))
    call(68, 2656)  # WebGetConfiguration
    call(69, 24)    # WebObserveTime
    # ServiceInspect with valid argument sizes, but no granted capability.
    immediate(0xb8, 52)
    immediate(0xbb, 1)
    emit(bytes.fromhex('48 89 e1'))  # mov rcx,rsp
    immediate(0xba, 32)
    emit(bytes.fromhex('31 f6 31 ff cd 80'))
    expect_denied()
    # ServiceControl with invalid service ID: must reject by capability first.
    immediate(0xb8, 53)
    immediate(0xbb, 0)
    emit(bytes.fromhex('31 c9 31 d2 31 f6 31 ff cd 80'))
    expect_denied()
    # Allocate an ordinary owner-local socket, but do not grant listen authority.
    immediate(0xb8, 33)  # SocketOpen
    emit(bytes.fromhex('cd 80 85 c0 0f 8e'))  # test eax,eax; jle failure
    failures.append(len(code))
    emit(bytes(4))
    emit(bytes.fromhex('41 89 c4'))  # mov r12d,eax: preserve socket handle
    immediate(0xb8, 40)  # SocketListen
    emit(bytes.fromhex('44 89 e3'))  # mov ebx,r12d
    immediate(0xb9, 8443)
    emit(bytes.fromhex('31 d2 31 f6 31 ff cd 80'))
    expect_denied()
    immediate(0xb8, 38)  # SocketClose
    emit(bytes.fromhex('44 89 e3 31 c9 31 d2 31 f6 31 ff cd 80'))
    emit(bytes.fromhex('85 c0 0f 85'))  # test eax,eax; jne failure
    failures.append(len(code))
    emit(bytes(4))
    # Exit success only after all real CPL3 syscall denials.
    immediate(0xb8, 1)
    immediate(0xbb, 0)
    emit(bytes.fromhex('cd 80 0f 0b'))
    failure = len(code)
    immediate(0xb8, 1)
    immediate(0xbb, 97)
    emit(bytes.fromhex('cd 80 0f 0b'))
    for offset in failures:
        struct.pack_into('<i', code, offset, failure - offset - 4)
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    content = '#pragma once\n#include <stdint.h>\nnamespace YuanxiangOS::Runtime::WebOwnershipProbe {\n'

    content += 'inline constexpr uint8_t Program[] = {' + ','.join(f'0x{byte:02x}' for byte in code) + '};\n}\n'
    OUTPUT.write_text(content, encoding='ascii')
    (OUTPUT.parent / 'web_ownership_probe.bin').write_bytes(code)
    print('[PASS] Generated bounded Ring3 ownership probe:', len(code), 'bytes')


if __name__ == '__main__':
    main()
