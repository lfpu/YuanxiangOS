"""Generate disposable WebManagement acceptance credentials, never deployment credentials."""
import hashlib
import secrets
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / 'build/phase73-web-fixture'


def main():
    cert = (ROOT / 'build/phase73-tls/fixtures/server-cert.der').read_bytes()
    key = (ROOT / 'build/phase73-tls/fixtures/server-key.der').read_bytes()
    if not 0 < len(cert) <= 2048 or not 0 < len(key) <= 512:
        raise ValueError('Invalid disposable certificate/key lengths')
    dates = subprocess.check_output(['openssl', 'x509', '-inform', 'DER', '-in',
        str(ROOT / 'build/phase73-tls/fixtures/server-cert.der'), '-noout', '-dates'],
        text=True).splitlines()
    values = dict(line.split('=', 1) for line in dates)
    before = datetime.strptime(values['notBefore'], '%b %d %H:%M:%S %Y GMT').replace(tzinfo=timezone.utc)
    after = datetime.strptime(values['notAfter'], '%b %d %H:%M:%S %Y GMT').replace(tzinfo=timezone.utc)
    epoch = int(before.timestamp()) + 60
    if epoch + 300 >= int(after.timestamp()):
        raise ValueError('Insufficient fixture certificate validity window')
    password = secrets.token_hex(24)
    salt = secrets.token_bytes(32)
    verifier = hashlib.pbkdf2_hmac('sha256', password.encode('ascii'), salt, 600000, 32)
    generated = WORK / 'generated'
    generated.mkdir(parents=True, exist_ok=True)
    def array(name, data):
        return 'inline constexpr uint8_t ' + name + '[] = {' + ','.join(f'0x{x:02x}' for x in data) + '};\n'
    header = '#pragma once\n#include <stdint.h>\nnamespace YuanxiangOS::Runtime::WebFixtureData {\n'
    header += f'inline constexpr uint64_t Epoch = {epoch}ULL;\n'
    header += array('Certificate', cert) + array('PrivateKey', key)
    header += array('Salt', salt) + array('Verifier', verifier) + '}\n'
    output = generated / 'web_fixture_configuration.h'
    output.write_text(header, encoding='ascii')
    output.chmod(0o600)
    secret = WORK / 'fixture-password.txt'
    secret.write_text(password, encoding='ascii')
    secret.chmod(0o600)
    print('[PASS] Disposable WebManagement fixture generated; secrets not printed')


if __name__ == '__main__':
    main()
