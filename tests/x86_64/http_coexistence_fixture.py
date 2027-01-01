"""Verify independent HTTP and SSH listener ownership and service reclamation."""
import re
import time
from test_http_service_qemu import health, exchange
from serial_management_fixture import audit_records


def wait_state(console, name, state, timeout=30):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = console.command('service status ' + name)
        if 'State: ' + state in result:
            match = re.search(r'PID: (\d+)', result)
            assert match, result
            pid = int(match.group(1))
            assert (pid > 0) == (state == 'Running'), result
            return pid
        if state == 'Running' and 'State: Failed' in result:
            raise AssertionError(name + ' startup failed: ' + repr(result))
        time.sleep(0.2)
    raise AssertionError(name + ' did not reach ' + state + '; last observed status: ' + repr(result))


def no_http(port):
    try:
        response = exchange(port, [b'GET /health HTTP/1.0\r\n\r\n'])
    except (ConnectionAbortedError, ConnectionResetError, ConnectionRefusedError, BrokenPipeError):
        response = b''
    assert not response, response


def exercise_http_coexistence(console, process, ssh, client, port):
    console.wait('[SERIAL-MGMT] LOCAL ADMIN ENABLED')
    console.wait('yuanxiangos-admin> ')
    original_ssh = wait_state(console, 'ssh', 'Running')
    original_http = wait_state(console, 'http', 'Running')
    assert original_ssh != original_http
    status = console.command('server status')
    assert 'Services: 6' in status, status
    assert 'http: Running configured enabled' in status, status
    assert 'ssh: Running configured enabled' in status, status
    health(port)
    for command in ('service stop http', 'service start http', 'service status http', 'server status'):
        result = ssh(client, 'yuanxiangos', command)
        assert result.returncode != 0 and 'permission denied' in result.stdout, result.stdout
    assert wait_state(console, 'http', 'Running') == original_http
    assert wait_state(console, 'ssh', 'Running') == original_ssh
    for _ in range(3):
        result = console.command('service stop http')
        assert 'Service stop requested.' in result, result
        wait_state(console, 'http', 'Stopped')
        no_http(port)
        assert ssh(client, 'yuanxiangos', 'version').returncode == 0
        assert wait_state(console, 'ssh', 'Running') == original_ssh
        result = console.command('service start http')
        assert 'Service start requested.' in result, result
        restarted = wait_state(console, 'http', 'Running')
        assert restarted != original_http
        original_http = restarted
        health(port)
        assert process.poll() is None
    result = console.command('service stop ssh')
    assert 'Service stop requested.' in result, result
    wait_state(console, 'ssh', 'Stopped')
    assert ssh(client, 'yuanxiangos', 'version').returncode != 0
    for _ in range(8):
        health(port)
    assert wait_state(console, 'http', 'Running') == original_http
    result = console.command('service start ssh')
    assert 'Service start requested.' in result, result
    assert wait_state(console, 'ssh', 'Running') != original_ssh
    deadline = time.monotonic() + 30
    while time.monotonic() < deadline:
        result = ssh(client, 'yuanxiangos', 'version')
        if result.returncode == 0 and 'YuanxiangOS' in result.stdout:
            break
        time.sleep(0.3)
    else:
        raise AssertionError('SSH service or pinned host identity was not restored')
    assert wait_state(console, 'http', 'Running') == original_http
    health(port)
    result = console.command('audit')
    records = audit_records(result)
    assert any(r[2] == 3 and r[3] == 4 and r[5] == 6 and r[6] == 0 for r in records)
    assert any(r[2] == 3 and r[3] == 3 and r[5] == 6 and r[6] == 0 for r in records)
    assert process.poll() is None
    print('[PASS] Independent HTTP and SSH listener ownership, remote denial, three HTTP restarts, SSH restart, preserved peer service PID, pinned host identity and accepted HTTP audit', flush=True)
