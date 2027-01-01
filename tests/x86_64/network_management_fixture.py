"""Verify actual network infrastructure transitions through QEMU link control."""
import json
import socket
import time


class Qmp:
    def __init__(self, stream):
        self.stream = stream
        greeting = json.loads(stream.readline())
        assert 'QMP' in greeting, greeting
        self.execute('qmp_capabilities')

    def execute(self, command, arguments=None):
        request = {'execute': command}
        if arguments is not None:
            request['arguments'] = arguments
        self.stream.write((json.dumps(request) + '\r\n').encode('ascii'))
        self.stream.flush()
        while True:
            line = self.stream.readline()
            assert line, 'QMP connection closed'
            reply = json.loads(line)
            if 'event' in reply:
                continue
            assert 'return' in reply, reply
            return reply['return']


def wait_state(console, expected, timeout=30):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = console.command('service status network')
        if 'State: ' + expected in result:
            assert 'PID: 0' in result, result
            assert 'Enabled: yes' in result, result
            return result
        time.sleep(0.3)
    raise RuntimeError('Network state not reached: ' + expected + '\n' + result)


def exercise_network(console, qmp_port, ssh, client):
    console.wait('[SERIAL-MGMT] LOCAL ADMIN ENABLED')
    console.wait('yuanxiangos-admin> ')
    listing = console.command('service list')
    assert '1 ssh' in listing and '2 network' in listing, listing
    wait_state(console, 'Running')
    assert '3 logging' in listing and '4 identity' in listing and '5 watchdog' in listing, listing
    console.wait('[LOGGING-PROBE] A?????Z')
    for service in ('logging', 'identity', 'watchdog'):
        result = console.command('service status ' + service)
        assert 'State: Running' in result and 'PID: 0' in result, result
        for action in ('stop', 'start'):
            result = console.command('service ' + action + ' ' + service)
            assert '[SERIAL-MGMT] COMMAND REJECTED' in result, result
        result = console.command('service status ' + service)
        assert 'State: Running' in result and 'Enabled: yes' in result, result
    print('[PASS] Logging real syscall sanitization and Identity self-test; infrastructure control rejected', flush=True)
    for action in ('stop', 'start'):
        result = console.command('service ' + action + ' network')
        assert '[SERIAL-MGMT] COMMAND REJECTED' in result, result
        assert '[SERIAL-MGMT] COMMAND PASS' not in result, result
        wait_state(console, 'Running')
    with socket.create_connection(('127.0.0.1', qmp_port), timeout=10) as connection:
        with connection.makefile('rwb') as stream:
            qmp = Qmp(stream)
            qmp.execute('set_link', {'name': 'yuanxiangosnic', 'up': False})
            try:
                wait_state(console, 'Starting')
                result = ssh(client, 'yuanxiangos', 'version')
                assert result.returncode != 0, 'SSH unexpectedly available while link is down'
                assert console.process.poll() is None
            finally:
                qmp.execute('set_link', {'name': 'yuanxiangosnic', 'up': True})
            wait_state(console, 'Running')
    deadline = time.monotonic() + 45
    while time.monotonic() < deadline:
        result = ssh(client, 'yuanxiangos', 'version')
        if result.returncode == 0 and 'YuanxiangOS' in result.stdout:
            break
        time.sleep(0.5)
    else:
        raise RuntimeError('SSH failed to recover after network link restoration')
    for _ in range(3):
        result = ssh(client, 'yuanxiangos', 'version')
        assert result.returncode == 0 and 'YuanxiangOS' in result.stdout, result.stderr
    print('[PASS] Network Manager actual link down/up, infrastructure control rejection and authenticated SSH recovery', flush=True)
