"""Exercise explicitly authorized local COM1 management via loopback QEMU."""
import re
import socket
import time


class SerialConsole:
    def __init__(self, connection, process):
        self.connection = connection
        self.process = process
        self.text = ''

    def receive(self):
        assert self.process.poll() is None, 'Guest exited unexpectedly'
        try:
            data = self.connection.recv(8192)
        except socket.timeout:
            return
        if not data:
            raise RuntimeError('Serial connection closed')
        self.text += data.decode('ascii', errors='replace')
        assert len(self.text) < 4 * 1024 * 1024, 'Unexpected serial output volume'

    def wait(self, marker, baseline=0, timeout=30):
        deadline = time.monotonic() + timeout
        while marker not in self.text[baseline:]:
            if time.monotonic() >= deadline:
                raise RuntimeError('Missing serial marker: ' + marker + '\n' + self.text[-4096:])
            self.receive()
        return self.text[baseline:]

    def send(self, text):
        # COM1 is polled rather than interrupt-driven. Pace input to avoid
        # overflowing the hardware FIFO during bounded scheduler quanta.
        for byte in text.encode('ascii'):
            self.connection.sendall(bytes((byte,)))
            time.sleep(0.035)

    def command(self, text):
        baseline = len(self.text)
        self.send(text + '\r')
        self.wait('yuanxiangos-admin> ', baseline)
        return self.text[baseline:]

    def drain(self, seconds):
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            self.receive()


def audit_records(text):
    records = []
    for line in text.splitlines():
        if re.fullmatch(r'\d+\s+\d+\s+\d+\s+\d+\s+\d+\s+\d+\s+-?\d+', line.strip()):
            records.append(tuple(map(int, line.split())))
    assert records, 'Audit record list is empty'
    assert len(records) <= 64
    for previous, current in zip(records, records[1:]):
        assert previous[0] + 1 == current[0], (previous, current)
        assert previous[1] <= current[1], (previous, current)
    return records


def exercise_local(console, ssh, client):
    console.wait('[SERIAL-MGMT] LOCAL ADMIN ENABLED')
    console.wait('yuanxiangos-admin> ')
    result = console.command('server status')
    assert 'Server status (sequential observations)' in result, result
    assert 'Free pages:' in result and 'Processes:' in result, result
    assert 'Services: 6' in result and 'Network: up' in result, result
    assert 'http: Stopped unconfigured disabled' in result, result
    for name in ('ssh', 'network', 'logging', 'identity', 'watchdog', 'http'):
        assert name + ': ' in result, result
    assert '[SERIAL-MGMT] COMMAND PASS' in result, result
    result = console.command('server stop ssh')
    assert 'Usage: server status' in result, result
    assert '[SERIAL-MGMT] COMMAND REJECTED' in result, result
    result = console.command('service list')
    assert '1 ssh' in result and '[SERIAL-MGMT] COMMAND PASS' in result, result
    result = console.command('service status ssh')
    assert 'State: Running' in result and 'Enabled: yes' in result, result
    original = re.search(r'PID: (\d+)', result)
    assert original and int(original.group(1)) > 0
    remote = ssh(client, 'yuanxiangos', 'service stop ssh')
    assert remote.returncode != 0 and 'permission denied' in remote.stdout, remote.stdout
    assert ssh(client, 'yuanxiangos', 'version').returncode == 0
    result = console.command('service stop ssh')
    assert '[SERIAL-MGMT] COMMAND PASS' in result, result
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        result = console.command('service status ssh')
        if 'State: Stopped' in result and 'PID: 0' in result:
            break
        time.sleep(0.3)
    else:
        raise RuntimeError('Serial stop did not retire SSH process')
    assert 'Enabled: no' in result
    for _ in range(3):
        assert ssh(client, 'yuanxiangos', 'version').returncode != 0
        assert console.process.poll() is None
    result = console.command('service start ssh')
    assert '[SERIAL-MGMT] COMMAND PASS' in result, result
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        result = ssh(client, 'yuanxiangos', 'version')
        if result.returncode == 0 and 'YuanxiangOS' in result.stdout:
            break
        time.sleep(0.5)
    else:
        raise RuntimeError('SSH did not restart after local serial request')
    result = console.command('service status ssh')
    assert 'State: Running' in result and 'Enabled: yes' in result, result
    restarted = re.search(r'PID: (\d+)', result)
    assert restarted and int(restarted.group(1)) > 0
    assert restarted.group(1) != original.group(1), 'Old SSH PID was reused unexpectedly'
    result = console.command('audit')
    assert '[SERIAL-MGMT] AUDIT END' in result, result
    assert '[SERIAL-MGMT] OUTPUT TRUNCATED' not in result
    records = audit_records(result)
    assert any(r[2] == 3 and r[3] == 4 and r[4] == 0 and r[5] == 1 and r[6] == 0 for r in records), 'Missing accepted local stop audit'
    assert any(r[2] == 3 and r[3] == 3 and r[4] == 0 and r[5] == 1 and r[6] == 0 for r in records), 'Missing accepted local start audit'
    assert any(r[2] == 2 and r[4] > 0 and r[6] == -13 for r in records), 'Missing remote permission rejection audit'
    print('[PASS] Headless local serial service stop/restart, strict SSH host identity, new PID and management audit', flush=True)


def exercise_disabled(console, ssh, client, conflict=False):
    expected = '[SERIAL-MGMT] POLICY REJECTED' if conflict else '[SERIAL-MGMT] DISABLED'
    console.wait(expected)
    baseline = len(console.text)
    console.send('server status\rservice stop ssh\rservice list\raudit\r')
    console.drain(2)
    text = console.text[baseline:]
    assert 'yuanxiangos-admin> ' not in text
    assert '[SERIAL-MGMT] COMMAND PASS' not in text
    assert '[SERIAL-MGMT] AUDIT END' not in text
    assert ssh(client, 'yuanxiangos', 'version').returncode == 0
    print('[PASS] Serial management policy blocks input and leaves SSH operational', flush=True)
