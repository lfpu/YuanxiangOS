"""Verify local service control with real GUI input and authenticated SSH."""
import socket
import time
from test_apic_input_qemu import Qmp, wait_marker, capture


def inventory(ssh, client):
    result = ssh(client, 'yuanxiangos', 'ps')
    assert result.returncode == 0, result.stderr
    rows = result.stdout.strip().splitlines()
    assert rows and rows[0].split() == ['PID', 'STATE', 'CPU', 'TICKS'], repr(rows)
    processes = set()
    for row in rows[1:]:
        fields = row.split()
        if not fields:
            continue
        assert len(fields) == 3 and all(field.isdecimal() for field in fields), repr(row)
        pid = int(fields[0])
        assert pid > 0 and pid not in processes, repr(row)
        processes.add(pid)
    # The ps command executes in its own transient SSH ShellWorker.
    # At the instant of QueryProcesses it is the sole Running process.
    running = [int(row.split()[0]) for row in rows[1:]
               if row.strip() and int(row.split()[1]) == 2]
    assert len(running) == 1, ('Expected one running query worker', rows)
    processes.remove(running[0])
    return processes


def exercise_service_control(port, serial, process, ssh, client):
    original = inventory(ssh, client)
    assert len(original) == 1, original
    connection = socket.create_connection(('127.0.0.1', port), timeout=10)
    with connection:
        connection.settimeout(15)
        qmp = Qmp(connection)
        try:
            time.sleep(2)
            width, height = capture(qmp, 'service-control-desktop').size
            assert width >= 800 and height >= 600
            baseline = len(serial.read_text(errors='replace'))
            for _ in range(max(width, height) // 60 + 8):
                qmp.move(-60, -60)
                time.sleep(0.04)
            dx = (width - (12 + 5 * 76)) // 2 + 6 + 3 * 76 + 38
            dy = height - 48
            while dx or dy:
                sx = max(-60, min(60, dx))
                sy = max(-60, min(60, dy))
                qmp.move(sx, sy)
                dx -= sx
                dy -= sy
                time.sleep(0.04)
            time.sleep(0.3)
            qmp.button(True)
            time.sleep(0.15)
            qmp.button(False)
            wait_marker(serial, '[CAPABILITY] TRUSTED TERMINAL SERVICE MANAGEMENT GRANTED', process, baseline=baseline)
            wait_marker(serial, '[TERMINAL] CPL3 START PASS', process, baseline=baseline)
            wait_marker(serial, '[SDK] FIRST FRAME PASS', process, baseline=baseline)
            qmp.command('sshd status')
            wait_marker(serial, '[TERMINAL] SSH MANAGEMENT STATUS AUTHORIZED', process, baseline=baseline)
            opened = inventory(ssh, client)
            assert original < opened and len(opened) == 2, opened
            terminal_pid = next(iter(opened - original))
            baseline = len(serial.read_text(errors='replace'))
            qmp.command('service abi-test')
            wait_marker(serial, '[SERVICE-ABI] AUTHORIZED ARGUMENT VALIDATION PASS', process, baseline=baseline)
            assert '[SERVICE-ABI] AUTHORIZED ARGUMENT VALIDATION FAILED' not in serial.read_text(errors='replace')[baseline:]
            assert inventory(ssh, client) == opened, 'Invalid service requests changed process inventory'
            assert ssh(client, 'yuanxiangos', 'version').returncode == 0
            print('[PASS] Authorized service ABI argument and pointer validation without service mutation', flush=True)
            baseline = len(serial.read_text(errors='replace'))
            qmp.command('sshd stop')
            wait_marker(serial, '[TERMINAL] SSH STOP REQUEST ACCEPTED', process, baseline=baseline)
            # A successful request alone is insufficient: authenticated access
            # must actually become unavailable while the guest stays alive.
            deadline = time.monotonic() + 25
            while time.monotonic() < deadline:
                assert process.poll() is None
                result = ssh(client, 'yuanxiangos', 'version')
                if result.returncode != 0:
                    break
                time.sleep(0.5)
            else:
                raise RuntimeError('SSH remained accessible after stop')
            for _ in range(2):
                result = ssh(client, 'yuanxiangos', 'version')
                assert result.returncode != 0, 'SSH unexpectedly restarted while disabled'
                assert process.poll() is None
            baseline = len(serial.read_text(errors='replace'))
            qmp.command('sshd start')
            wait_marker(serial, '[TERMINAL] SSH START REQUEST ACCEPTED', process, baseline=baseline)
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                assert process.poll() is None
                result = ssh(client, 'yuanxiangos', 'version')
                if result.returncode == 0 and 'YuanxiangOS' in result.stdout:
                    break
                time.sleep(0.5)
            else:
                raise RuntimeError('SSH did not restart with its original trusted host identity')
            restarted = inventory(ssh, client)
            assert terminal_pid in restarted and len(restarted) == 2, restarted
            assert not (original & restarted), 'Old SSH process was not retired'
            # Repeat the lifecycle using the new generic service ABI.
            for command in ('server status', 'service list', 'service status ssh'):
                baseline = len(serial.read_text(errors='replace'))
                qmp.command(command)
                wait_marker(serial, '[TERMINAL] SERVICE COMMAND PASS', process, baseline=baseline)
            baseline = len(serial.read_text(errors='replace'))
            qmp.command('service stop ssh')
            wait_marker(serial, '[TERMINAL] SERVICE COMMAND PASS', process, baseline=baseline)
            deadline = time.monotonic() + 25
            while time.monotonic() < deadline:
                assert process.poll() is None
                result = ssh(client, 'yuanxiangos', 'version')
                if result.returncode != 0:
                    break
                time.sleep(0.5)
            else:
                raise RuntimeError('Generic service control did not stop SSH')
            for _ in range(2):
                assert ssh(client, 'yuanxiangos', 'version').returncode != 0
                assert process.poll() is None
            baseline = len(serial.read_text(errors='replace'))
            qmp.command('service status ssh')
            wait_marker(serial, '[TERMINAL] SERVICE COMMAND PASS', process, baseline=baseline)
            baseline = len(serial.read_text(errors='replace'))
            qmp.command('service start ssh')
            wait_marker(serial, '[TERMINAL] SERVICE COMMAND PASS', process, baseline=baseline)
            deadline = time.monotonic() + 30
            while time.monotonic() < deadline:
                assert process.poll() is None
                result = ssh(client, 'yuanxiangos', 'version')
                if result.returncode == 0 and 'YuanxiangOS' in result.stdout:
                    break
                time.sleep(0.5)
            else:
                raise RuntimeError('Generic service control did not restart SSH')
            generic_restarted = inventory(ssh, client)
            assert terminal_pid in generic_restarted and len(generic_restarted) == 2
            assert restarted & generic_restarted == {terminal_pid}, generic_restarted
            restarted = generic_restarted
            print('[PASS] Generic service ABI enumeration, inspection, stop, restart and process replacement', flush=True)
            # Exercise the actual graphical frontend through its private PTY.
            # Keep this after service lifecycle checks so the worker's expected
            # extra PID does not obscure the original service assertions.
            for command in ('version', 'pwd', 'cd /Documents', 'pwd', 'ls'):
                baseline = len(serial.read_text(errors='replace'))
                qmp.command(command)
                wait_marker(serial, '[TERMINAL] PTY WORKER COMMAND PASS', process, baseline=baseline)
            with_worker = inventory(ssh, client)
            assert restarted < with_worker and len(with_worker) == len(restarted) + 1, with_worker
            worker_pid = next(iter(with_worker - restarted))
            assert worker_pid != terminal_pid
            baseline = len(serial.read_text(errors='replace'))
            qmp.command('exit')
            wait_marker(serial, '[USERAPP] TERMINAL MEMORY RECLAIM PASS', process, baseline=baseline)
            wait_marker(serial, '[USERAPP] TERMINAL PROCESS RECLAIMED', process, baseline=baseline)
            final = inventory(ssh, client)
            assert final == restarted - {terminal_pid}, final
            assert terminal_pid not in final and worker_pid not in final
            print('[PASS] Pacific Terminal private PTY worker execution and frontend/worker reclamation', flush=True)
            print('[PASS] Trusted Terminal SSH status, stop, disabled persistence, restart, host identity and process reclamation', flush=True)
        finally:
            qmp.close()
