"""Verify preparation and execution AP fixtures remain isolated from deployment."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def digest(path):
    return hashlib.sha256(path.read_bytes()).digest()


def main():
    normal = ROOT / 'build/x86_64/kernel.bin'
    fixture = ROOT / 'build/ap-startup/x86_64/kernel.bin'
    work = ROOT / 'build/runtime-acceptance/ap-startup'
    execution = work / 'execute'
    prepare_cfg = work / 'desktop.cfg'
    execute_cfg = execution / 'desktop.cfg'
    prepare_iso = work / 'desktop.iso'
    execute_iso = execution / 'desktop.iso'
    timeout_work = work / 'timeout'
    timeout_cfg = timeout_work / 'desktop.cfg'
    timeout_iso = timeout_work / 'desktop.iso'
    multi_kernel = ROOT / 'build/ap-multi/x86_64/kernel.bin'
    multi_work = work / 'multi-prepare'
    multi_cfg = multi_work / 'desktop.cfg'
    multi_iso = multi_work / 'desktop.iso'
    memory_work = work / 'multi-memory'
    memory_cfg = memory_work / 'desktop.cfg'
    memory_iso = memory_work / 'desktop.iso'
    context_work = work / 'multi-context'
    context_cfg = context_work / 'desktop.cfg'
    context_iso = context_work / 'desktop.iso'
    protected = [prepare_iso, execute_iso, timeout_iso, normal, fixture,
                 multi_kernel, multi_iso, multi_work / 'headless.iso',
                 memory_iso, memory_work / 'headless.iso',
                 context_iso, context_work / 'headless.iso',
                 work / 'multi-execute/desktop.iso', work / 'multi-execute/headless.iso',
                 work / 'multi-timeout/desktop.iso', work / 'multi-timeout/headless.iso']
    multi_timeout_cfg = work / 'multi-timeout/desktop.cfg'
    multi_timeout_iso = work / 'multi-timeout/desktop.iso'
    assert b'[AP-MULTI-TIMEOUT]' not in normal.read_bytes()
    assert b'[AP-MULTI-TIMEOUT]' not in fixture.read_bytes()
    assert b'[AP-MULTI-TIMEOUT] REAL PIT DEADLINE PASS; ALL PUBLISHED RESOURCES RETAINED' in multi_kernel.read_bytes()
    multi_execute_cfg = work / 'multi-execute/desktop.cfg'
    multi_execute_iso = work / 'multi-execute/desktop.iso'
    assert b'[AP-MULTI-EXECUTE]' not in normal.read_bytes()
    assert b'[AP-MULTI-EXECUTE]' not in fixture.read_bytes()
    assert b'[AP-MULTI-EXECUTE] ALL TARGET APS PARKED; BSP SCHEDULER RETAINED' in multi_kernel.read_bytes()
    assert b'[AP-MULTI-CONTEXT]' not in normal.read_bytes()
    assert b'[AP-MULTI-CONTEXT]' not in fixture.read_bytes()
    assert b'[AP-MULTI-CONTEXT] INDEPENDENT CONTEXTS VERIFIED' in multi_kernel.read_bytes()
    assert b'[AP-MULTI-MEMORY]' not in normal.read_bytes()
    assert b'[AP-MULTI-MEMORY]' not in fixture.read_bytes()
    assert b'[AP-MULTI-MEMORY] INDEPENDENT WRITE RESTORE PASS' in multi_kernel.read_bytes()
    assert b'[AP-MULTI-PREPARE]' not in normal.read_bytes()
    assert b'[AP-MULTI-PREPARE]' not in fixture.read_bytes()
    assert b'[AP-MULTI-PREPARE] ALL SEVEN LOADER PAGES VERIFIED; READ ONLY' in multi_kernel.read_bytes()
    hashes = {path: digest(path) for path in protected}
    binary = fixture.read_bytes()
    assert b'[AP-STARTUP-FIXTURE]' not in normal.read_bytes()
    assert b'[AP-EXECUTE]' not in normal.read_bytes()
    assert b'[AP-EXECUTE] ONE AP PARKED; BSP SCHEDULER RETAINED' in binary
    auth = ['--allow-ap-startup']
    execute_auth = auth + ['--allow-ap-execute']
    token = 'yuanxiangos.ap_startup=execute'
    original = execute_cfg.read_text(encoding='utf-8')
    assert original.count(token) == 2
    with tempfile.TemporaryDirectory(prefix='ap-package-policy-', dir=work) as directory:
        temporary = Path(directory)
        output = temporary / 'forbidden.iso'
        copied = temporary / 'kernel.bin'
        copied.write_bytes(binary)
        configs = {}
        mutations = {
            'missing': original.replace(token, ''),
            'partial': original.replace(token, '', 1),
            'duplicate': original.replace(token, token + ' ' + token, 1),
            'conflict': original.replace(token, token + ' yuanxiangos.ap_startup=fixture', 1),
            'invalid': original.replace(token, 'yuanxiangos.ap_startup=invalid'),
            'without-apic': original.replace('yuanxiangos.irq=apic', 'yuanxiangos.irq=pic'),
            'without-runtime-probe': original.replace('yuanxiangos.runtime_probe=1', ''),
            'conflicting-fault': original.replace(token, token + ' yuanxiangos.watchdogfault=stall')
        }
        for name, content in mutations.items():
            path = temporary / (name + '.cfg')
            path.write_text(content, encoding='utf-8')
            configs[name] = path
        cases = [
            ('fixture without authorization', fixture, prepare_cfg, output, [], 'without explicit acceptance authorization'),
            ('execute authorization alone', fixture, execute_cfg, output, ['--allow-ap-execute'], 'requires isolated AP startup authorization'),
            ('production kernel with preparation authorization', normal, prepare_cfg, output, auth, 'Invalid isolated AP startup kernel'),
            ('production kernel with execution authorization', normal, execute_cfg, output, execute_auth, 'AP execution entry missing'),
            ('copied fixture kernel', copied, execute_cfg, output, execute_auth, 'Invalid isolated AP startup kernel'),
            ('preparation outside dedicated directory', fixture, prepare_cfg, output, auth, 'dedicated acceptance directory'),
            ('execution outside dedicated directory', fixture, execute_cfg, output, execute_auth, 'dedicated acceptance directory'),
            ('execute output in preparation directory', fixture, execute_cfg, prepare_iso, execute_auth, 'dedicated acceptance directory'),
            ('prepare output in execution directory', fixture, prepare_cfg, execute_iso, auth, 'dedicated acceptance directory'),
            ('invalid execution filename', fixture, execute_cfg, execution / 'forbidden.iso', execute_auth, 'dedicated acceptance directory'),
            ('execution token without execution authorization', fixture, execute_cfg, prepare_iso, auth, 'explicit authorization in both boot entries'),
            ('preparation token in execution image', fixture, prepare_cfg, execute_iso, execute_auth, 'explicit authorization in both boot entries'),
            ('production kernel with preparation token', normal, prepare_cfg, output, [], 'forbidden in normal images'),
            ('production kernel with execution token', normal, execute_cfg, output, [], 'forbidden in normal images'),
            ('wrong architecture', fixture, execute_cfg, output, execute_auth + ['--arch', 'i386'], 'Invalid isolated AP startup kernel'),
            ('conflicting SSH fixture', fixture, execute_cfg, output, execute_auth + ['--allow-test-fixture'], 'conflicting authorization'),
            ('conflicting MSI fixture', fixture, execute_cfg, output, execute_auth + ['--allow-msi-probe'], 'conflicting authorization'),
            ('conflicting watchdog fixture', fixture, execute_cfg, output, execute_auth + ['--allow-watchdog-fault'], 'conflicting authorization'),
            ('conflicting block write fixture', fixture, execute_cfg, output, execute_auth + ['--allow-block-write'], 'conflicting authorization')
        ]
        for name in ('missing', 'partial', 'duplicate', 'conflict', 'invalid'):
            cases.append((name + ' boot authorization', fixture, configs[name], execute_iso, execute_auth, 'explicit authorization in both boot entries'))
        for name in ('without-apic', 'without-runtime-probe'):
            cases.append((name, fixture, configs[name], execute_iso, execute_auth, 'requires APIC and runtime probe'))
        cases.append(('conflicting boot fault', fixture, configs['conflicting-fault'], execute_iso, execute_auth, 'Conflicting AP startup boot authorization'))
        timeout_auth = execute_auth + ['--allow-ap-timeout']
        cases.extend([
            ('timeout authorization alone', fixture, timeout_cfg, output, ['--allow-ap-timeout'], 'requires isolated AP startup and execution authorization'),
            ('timeout authorization without execute', fixture, timeout_cfg, output, auth + ['--allow-ap-timeout'], 'requires isolated AP startup and execution authorization'),
            ('timeout authorization without startup', fixture, timeout_cfg, output, ['--allow-ap-execute', '--allow-ap-timeout'], 'requires isolated AP startup and execution authorization'),
            ('production kernel with timeout authorization', normal, timeout_cfg, output, timeout_auth, 'AP timeout test entry missing'),
            ('timeout token without timeout authorization', fixture, timeout_cfg, execute_iso, execute_auth, 'explicit authorization in both boot entries'),
            ('timeout token with prepare authorization', fixture, timeout_cfg, prepare_iso, auth, 'explicit authorization in both boot entries'),
            ('execute token with timeout authorization', fixture, execute_cfg, timeout_iso, timeout_auth, 'explicit authorization in both boot entries'),
            ('prepare token with timeout authorization', fixture, prepare_cfg, timeout_iso, timeout_auth, 'explicit authorization in both boot entries'),
            ('timeout output in execute directory', fixture, timeout_cfg, execute_iso, timeout_auth, 'dedicated acceptance directory'),
            ('timeout output in prepare directory', fixture, timeout_cfg, prepare_iso, timeout_auth, 'dedicated acceptance directory'),
            ('execute output in timeout directory', fixture, execute_cfg, timeout_iso, execute_auth, 'dedicated acceptance directory'),
            ('production kernel with timeout token', normal, timeout_cfg, output, [], 'forbidden in normal images')
        ])
        timeout_original = timeout_cfg.read_text(encoding='utf-8')
        timeout_token = 'yuanxiangos.ap_startup=timeout'
        assert timeout_original.count(timeout_token) == 2
        for name, content in {
            'timeout-missing': timeout_original.replace(timeout_token, ''),
            'timeout-partial': timeout_original.replace(timeout_token, '', 1),
            'timeout-duplicate': timeout_original.replace(timeout_token, timeout_token + ' ' + timeout_token, 1),
            'timeout-conflict': timeout_original.replace(timeout_token, timeout_token + ' yuanxiangos.ap_startup=execute', 1)
        }.items():
            config = temporary / (name + '.cfg')
            config.write_text(content, encoding='utf-8')
            cases.append((name, fixture, config, timeout_iso, timeout_auth, 'explicit authorization in both boot entries'))
        multi_auth = auth + ['--allow-ap-multi-prepare']
        multi_marker_error = 'requires matching explicit multi-prepare authorization'
        multi_conflict_error = 'requires startup authorization and forbids execution or timeout authorization'
        multi_copy = temporary / 'multi-kernel.bin'
        multi_copy.write_bytes(multi_kernel.read_bytes())
        cases.extend([
            ('multi kernel without authorization', multi_kernel, multi_cfg, output, [], multi_marker_error),
            ('multi kernel with single preparation authorization', multi_kernel, multi_cfg, output, auth, multi_marker_error),
            ('multi kernel with single execution authorization', multi_kernel, multi_cfg, output, execute_auth, multi_marker_error),
            ('multi authorization alone', multi_kernel, multi_cfg, output, ['--allow-ap-multi-prepare'], multi_conflict_error),
            ('multi authorization with execute', multi_kernel, multi_cfg, output, multi_auth + ['--allow-ap-execute'], multi_conflict_error),
            ('multi authorization with timeout', multi_kernel, multi_cfg, output, multi_auth + ['--allow-ap-timeout'], multi_conflict_error),
            ('multi authorization with execute and timeout', multi_kernel, multi_cfg, output, multi_auth + ['--allow-ap-execute', '--allow-ap-timeout'], multi_conflict_error),
            ('production kernel with multi authorization', normal, multi_cfg, output, multi_auth, multi_marker_error),
            ('single kernel with multi authorization', fixture, multi_cfg, output, multi_auth, multi_marker_error),
            ('copied multi kernel', multi_copy, multi_cfg, multi_iso, multi_auth, 'Invalid isolated AP startup kernel'),
            ('multi output outside acceptance directory', multi_kernel, multi_cfg, output, multi_auth, 'dedicated acceptance directory'),
            ('multi output in preparation directory', multi_kernel, multi_cfg, prepare_iso, multi_auth, 'dedicated acceptance directory'),
            ('multi output in execution directory', multi_kernel, multi_cfg, execute_iso, multi_auth, 'dedicated acceptance directory'),
            ('multi output in timeout directory', multi_kernel, multi_cfg, timeout_iso, multi_auth, 'dedicated acceptance directory'),
            ('single fixture output in multi directory', fixture, prepare_cfg, multi_iso, auth, 'dedicated acceptance directory'),
            ('multi wrong architecture', multi_kernel, multi_cfg, multi_iso, multi_auth + ['--arch', 'i386'], 'Invalid isolated AP startup kernel'),
            ('multi conflicting watchdog fixture', multi_kernel, multi_cfg, multi_iso, multi_auth + ['--allow-watchdog-fault'], 'conflicting authorization'),
            ('multi conflicting writable block fixture', multi_kernel, multi_cfg, multi_iso, multi_auth + ['--allow-block-write'], 'conflicting authorization'),
            ('multi preparation token mismatch', multi_kernel, prepare_cfg, multi_iso, multi_auth, 'explicit authorization in both boot entries'),
            ('multi execution token mismatch', multi_kernel, execute_cfg, multi_iso, multi_auth, 'explicit authorization in both boot entries'),
            ('multi timeout token mismatch', multi_kernel, timeout_cfg, multi_iso, multi_auth, 'explicit authorization in both boot entries'),
            ('production kernel with multi token', normal, multi_cfg, output, [], 'forbidden in normal images')
        ])
        multi_original = multi_cfg.read_text(encoding='utf-8')
        multi_token = 'yuanxiangos.ap_startup=multi-prepare'
        assert multi_original.count(multi_token) == 2
        for name, content, expected in [
            ('multi-missing', multi_original.replace(multi_token, ''), 'explicit authorization in both boot entries'),
            ('multi-partial', multi_original.replace(multi_token, '', 1), 'explicit authorization in both boot entries'),
            ('multi-duplicate', multi_original.replace(multi_token, multi_token + ' ' + multi_token, 1), 'explicit authorization in both boot entries'),
            ('multi-conflict', multi_original.replace(multi_token, multi_token + ' yuanxiangos.ap_startup=execute', 1), 'explicit authorization in both boot entries'),
            ('multi-malformed', multi_original.replace(multi_token, multi_token + '-invalid'), 'explicit authorization in both boot entries'),
            ('multi-without-apic', multi_original.replace('yuanxiangos.irq=apic', 'yuanxiangos.irq=pic'), 'requires APIC and runtime probe'),
            ('multi-without-runtime-probe', multi_original.replace('yuanxiangos.runtime_probe=1', ''), 'requires APIC and runtime probe'),
            ('multi-conflicting-fault', multi_original.replace(multi_token, multi_token + ' yuanxiangos.watchdogfault=stall'), 'Conflicting AP startup boot authorization')
        ]:
            config = temporary / (name + '.cfg')
            config.write_text(content, encoding='utf-8')
            cases.append((name, multi_kernel, config, multi_iso, multi_auth, expected))
        memory_flag = '--allow-ap-multi-memory'
        memory_auth = multi_auth + [memory_flag]
        memory_required = 'Multi-AP memory acceptance requires startup and multi-prepare authorization'
        cases.extend([
            ('memory authorization alone', multi_kernel, memory_cfg, output, [memory_flag], multi_marker_error),
            ('memory authorization without multi-prepare', multi_kernel, memory_cfg, output, auth + [memory_flag], multi_marker_error),
            ('memory authorization without startup', multi_kernel, memory_cfg, output, ['--allow-ap-multi-prepare', memory_flag], multi_conflict_error),
            ('memory authorization with production kernel', normal, memory_cfg, output, memory_auth, multi_marker_error),
            ('memory authorization with single-AP kernel', fixture, memory_cfg, output, memory_auth, multi_marker_error),
            ('memory authorization with execute', multi_kernel, memory_cfg, output, memory_auth + ['--allow-ap-execute'], multi_conflict_error),
            ('memory authorization with timeout', multi_kernel, memory_cfg, output, memory_auth + ['--allow-ap-timeout'], multi_conflict_error),
            ('production kernel with memory flag alone', normal, memory_cfg, output, [memory_flag], memory_required),
            ('memory output in prepare directory', multi_kernel, memory_cfg, multi_iso, memory_auth, 'dedicated acceptance directory'),
            ('prepare output in memory directory', multi_kernel, multi_cfg, memory_iso, multi_auth, 'dedicated acceptance directory'),
            ('memory token without memory authorization', multi_kernel, memory_cfg, multi_iso, multi_auth, 'explicit authorization in both boot entries'),
            ('prepare token with memory authorization', multi_kernel, multi_cfg, memory_iso, memory_auth, 'explicit authorization in both boot entries'),
            ('execute token with memory authorization', multi_kernel, execute_cfg, memory_iso, memory_auth, 'explicit authorization in both boot entries'),
            ('timeout token with memory authorization', multi_kernel, timeout_cfg, memory_iso, memory_auth, 'explicit authorization in both boot entries'),
            ('memory output outside acceptance directory', multi_kernel, memory_cfg, output, memory_auth, 'dedicated acceptance directory'),
            ('copied multi-memory kernel', multi_copy, memory_cfg, memory_iso, memory_auth, 'Invalid isolated AP startup kernel'),
            ('production kernel with memory token', normal, memory_cfg, output, [], 'forbidden in normal images')
        ])
        memory_original = memory_cfg.read_text(encoding='utf-8')
        memory_token = 'yuanxiangos.ap_startup=multi-memory'
        assert memory_original.count(memory_token) == 2
        for name, content, expected in [
            ('memory-missing', memory_original.replace(memory_token, ''), 'explicit authorization in both boot entries'),
            ('memory-partial', memory_original.replace(memory_token, '', 1), 'explicit authorization in both boot entries'),
            ('memory-duplicate', memory_original.replace(memory_token, memory_token + ' ' + memory_token, 1), 'explicit authorization in both boot entries'),
            ('memory-conflict-prepare', memory_original.replace(memory_token, memory_token + ' yuanxiangos.ap_startup=multi-prepare', 1), 'explicit authorization in both boot entries'),
            ('memory-conflict-execute', memory_original.replace(memory_token, memory_token + ' yuanxiangos.ap_startup=execute', 1), 'explicit authorization in both boot entries'),
            ('memory-malformed', memory_original.replace(memory_token, memory_token + '-invalid'), 'explicit authorization in both boot entries'),
            ('memory-without-apic', memory_original.replace('yuanxiangos.irq=apic', 'yuanxiangos.irq=pic'), 'requires APIC and runtime probe'),
            ('memory-without-runtime-probe', memory_original.replace('yuanxiangos.runtime_probe=1', ''), 'requires APIC and runtime probe')
        ]:
            config = temporary / (name + '.cfg')
            config.write_text(content, encoding='utf-8')
            cases.append((name, multi_kernel, config, memory_iso, memory_auth, expected))
        context_flag = '--allow-ap-multi-context'
        context_auth = memory_auth + [context_flag]
        context_required = 'Multi-AP context acceptance requires startup, multi-prepare and multi-memory authorization'
        cases.extend([
            ('context authorization alone', multi_kernel, context_cfg, output, [context_flag], multi_marker_error),
            ('context authorization without memory', multi_kernel, context_cfg, output, multi_auth + [context_flag], context_required),
            ('context authorization without startup', multi_kernel, context_cfg, output, ['--allow-ap-multi-prepare', memory_flag, context_flag], multi_conflict_error),
            ('context authorization without multi-prepare', multi_kernel, context_cfg, output, auth + [memory_flag, context_flag], multi_marker_error),
            ('production kernel with context flag alone', normal, context_cfg, output, [context_flag], context_required),
            ('production kernel with context authorization', normal, context_cfg, output, context_auth, multi_marker_error),
            ('single kernel with context authorization', fixture, context_cfg, output, context_auth, multi_marker_error),
            ('context authorization with execute', multi_kernel, context_cfg, output, context_auth + ['--allow-ap-execute'], multi_conflict_error),
            ('context authorization with timeout', multi_kernel, context_cfg, output, context_auth + ['--allow-ap-timeout'], multi_conflict_error),
            ('context output in memory directory', multi_kernel, context_cfg, memory_iso, context_auth, 'dedicated acceptance directory'),
            ('context output in prepare directory', multi_kernel, context_cfg, multi_iso, context_auth, 'dedicated acceptance directory'),
            ('memory output in context directory', multi_kernel, memory_cfg, context_iso, memory_auth, 'dedicated acceptance directory'),
            ('context token without context authorization', multi_kernel, context_cfg, memory_iso, memory_auth, 'explicit authorization in both boot entries'),
            ('memory token with context authorization', multi_kernel, memory_cfg, context_iso, context_auth, 'explicit authorization in both boot entries'),
            ('prepare token with context authorization', multi_kernel, multi_cfg, context_iso, context_auth, 'explicit authorization in both boot entries'),
            ('execute token with context authorization', multi_kernel, execute_cfg, context_iso, context_auth, 'explicit authorization in both boot entries'),
            ('timeout token with context authorization', multi_kernel, timeout_cfg, context_iso, context_auth, 'explicit authorization in both boot entries'),
            ('context output outside acceptance directory', multi_kernel, context_cfg, output, context_auth, 'dedicated acceptance directory'),
            ('copied context kernel', multi_copy, context_cfg, context_iso, context_auth, 'Invalid isolated AP startup kernel'),
            ('production kernel with context token', normal, context_cfg, output, [], 'forbidden in normal images')
        ])
        context_original = context_cfg.read_text(encoding='utf-8')
        context_token = 'yuanxiangos.ap_startup=multi-context'
        assert context_original.count(context_token) == 2
        for name, content, expected in [
            ('context-missing', context_original.replace(context_token, ''), 'explicit authorization in both boot entries'),
            ('context-partial', context_original.replace(context_token, '', 1), 'explicit authorization in both boot entries'),
            ('context-duplicate', context_original.replace(context_token, context_token + ' ' + context_token, 1), 'explicit authorization in both boot entries'),
            ('context-conflicting-memory', context_original.replace(context_token, context_token + ' yuanxiangos.ap_startup=multi-memory', 1), 'explicit authorization in both boot entries'),
            ('context-conflicting-execute', context_original.replace(context_token, context_token + ' yuanxiangos.ap_startup=execute', 1), 'explicit authorization in both boot entries'),
            ('context-malformed', context_original.replace(context_token, context_token + '-invalid'), 'explicit authorization in both boot entries'),
            ('context-without-apic', context_original.replace('yuanxiangos.irq=apic', 'yuanxiangos.irq=pic'), 'requires APIC and runtime probe'),
            ('context-without-runtime-probe', context_original.replace('yuanxiangos.runtime_probe=1', ''), 'requires APIC and runtime probe'),
            ('context-conflicting-fault', context_original.replace(context_token, context_token + ' yuanxiangos.watchdogfault=stall'), 'Conflicting AP startup boot authorization')
        ]:
            config = temporary / (name + '.cfg')
            config.write_text(content, encoding='utf-8')
            cases.append((name, multi_kernel, config, context_iso, context_auth, expected))
        multi_execute_flag = '--allow-ap-multi-execute'
        multi_execute_auth = context_auth + [multi_execute_flag]
        execute_required = 'Multi-AP execution requires startup, multi-prepare, multi-memory and multi-context authorization'
        cases.extend([
            ('multi-execute flag alone', multi_kernel, multi_execute_cfg, output, [multi_execute_flag], multi_marker_error),
            ('multi-execute without context', multi_kernel, multi_execute_cfg, output, memory_auth + [multi_execute_flag], execute_required),
            ('multi-execute without memory', multi_kernel, multi_execute_cfg, output, multi_auth + [context_flag, multi_execute_flag], execute_required),
            ('multi-execute without startup', multi_kernel, multi_execute_cfg, output, multi_execute_auth[1:], multi_conflict_error),
            ('multi-execute without multi-prepare', multi_kernel, multi_execute_cfg, output, auth + [memory_flag, context_flag, multi_execute_flag], multi_marker_error),
            ('production with multi-execute flag alone', normal, multi_execute_cfg, output, [multi_execute_flag], execute_required),
            ('production with multi-execute authorization', normal, multi_execute_cfg, output, multi_execute_auth, multi_marker_error),
            ('single kernel with multi-execute authorization', fixture, multi_execute_cfg, output, multi_execute_auth, multi_marker_error),
            ('multi-execute conflicting single execute', multi_kernel, multi_execute_cfg, output, multi_execute_auth + ['--allow-ap-execute'], multi_conflict_error),
            ('multi-execute conflicting timeout', multi_kernel, multi_execute_cfg, output, multi_execute_auth + ['--allow-ap-timeout'], multi_conflict_error),
            ('multi-execute conflicting block write', multi_kernel, multi_execute_cfg, multi_execute_iso, multi_execute_auth + ['--allow-block-write'], 'conflicting authorization'),
            ('multi-execute conflicting watchdog', multi_kernel, multi_execute_cfg, multi_execute_iso, multi_execute_auth + ['--allow-watchdog-fault'], 'conflicting authorization'),
            ('multi-execute wrong architecture', multi_kernel, multi_execute_cfg, multi_execute_iso, multi_execute_auth + ['--arch', 'i386'], 'Invalid isolated AP startup kernel'),
            ('multi-execute copied kernel', multi_copy, multi_execute_cfg, multi_execute_iso, multi_execute_auth, 'Invalid isolated AP startup kernel'),
            ('multi-execute outside dedicated directory', multi_kernel, multi_execute_cfg, output, multi_execute_auth, 'dedicated acceptance directory'),
            ('multi-execute output in context directory', multi_kernel, multi_execute_cfg, context_iso, multi_execute_auth, 'dedicated acceptance directory'),
            ('multi-execute output in memory directory', multi_kernel, multi_execute_cfg, memory_iso, multi_execute_auth, 'dedicated acceptance directory'),
            ('multi-execute output in prepare directory', multi_kernel, multi_execute_cfg, multi_iso, multi_execute_auth, 'dedicated acceptance directory'),
            ('context output in multi-execute directory', multi_kernel, context_cfg, multi_execute_iso, context_auth, 'dedicated acceptance directory'),
            ('multi-execute token without authorization', multi_kernel, multi_execute_cfg, context_iso, context_auth, 'explicit authorization in both boot entries'),
            ('production with multi-execute token', normal, multi_execute_cfg, output, [], 'forbidden in normal images')
        ])
        for name, config in [('prepare', multi_cfg), ('memory', memory_cfg), ('context', context_cfg), ('single-execute', execute_cfg), ('timeout', timeout_cfg)]:
            cases.append(('multi-execute wrong token ' + name, multi_kernel, config, multi_execute_iso, multi_execute_auth, 'explicit authorization in both boot entries'))
        multi_execute_original = multi_execute_cfg.read_text(encoding='utf-8')
        multi_execute_token = 'yuanxiangos.ap_startup=multi-execute'
        assert multi_execute_original.count(multi_execute_token) == 2
        for name, content, expected in [
            ('multi-execute-missing', multi_execute_original.replace(multi_execute_token, ''), 'explicit authorization in both boot entries'),
            ('multi-execute-partial', multi_execute_original.replace(multi_execute_token, '', 1), 'explicit authorization in both boot entries'),
            ('multi-execute-duplicate', multi_execute_original.replace(multi_execute_token, multi_execute_token + ' ' + multi_execute_token, 1), 'explicit authorization in both boot entries'),
            ('multi-execute-conflicting-context', multi_execute_original.replace(multi_execute_token, multi_execute_token + ' yuanxiangos.ap_startup=multi-context', 1), 'explicit authorization in both boot entries'),
            ('multi-execute-conflicting-timeout', multi_execute_original.replace(multi_execute_token, multi_execute_token + ' yuanxiangos.ap_startup=timeout', 1), 'explicit authorization in both boot entries'),
            ('multi-execute-malformed', multi_execute_original.replace(multi_execute_token, multi_execute_token + '-invalid'), 'explicit authorization in both boot entries'),
            ('multi-execute-without-apic', multi_execute_original.replace('yuanxiangos.irq=apic', 'yuanxiangos.irq=pic'), 'requires APIC and runtime probe'),
            ('multi-execute-without-runtime-probe', multi_execute_original.replace('yuanxiangos.runtime_probe=1', ''), 'requires APIC and runtime probe'),
            ('multi-execute-conflicting-fault', multi_execute_original.replace(multi_execute_token, multi_execute_token + ' yuanxiangos.watchdogfault=stall'), 'Conflicting AP startup boot authorization')
        ]:
            config = temporary / (name + '.cfg')
            config.write_text(content, encoding='utf-8')
            cases.append((name, multi_kernel, config, multi_execute_iso, multi_execute_auth, expected))
        multi_timeout_flag = '--allow-ap-multi-timeout'
        multi_timeout_auth = multi_execute_auth + [multi_timeout_flag]
        multi_timeout_required = 'Multi-AP timeout requires all multi-AP preparation and execution authorizations'
        cases.extend([
            ('multi-timeout flag alone', multi_kernel, multi_timeout_cfg, output, [multi_timeout_flag], multi_marker_error),
            ('production with multi-timeout flag alone', normal, multi_timeout_cfg, output, [multi_timeout_flag], multi_timeout_required),
            ('production with multi-timeout authorization', normal, multi_timeout_cfg, output, multi_timeout_auth, multi_marker_error),
            ('single kernel with multi-timeout authorization', fixture, multi_timeout_cfg, output, multi_timeout_auth, multi_marker_error),
            ('multi-timeout conflicting single execute', multi_kernel, multi_timeout_cfg, output, multi_timeout_auth + ['--allow-ap-execute'], multi_conflict_error),
            ('multi-timeout conflicting single timeout', multi_kernel, multi_timeout_cfg, output, multi_timeout_auth + ['--allow-ap-timeout'], multi_conflict_error),
            ('multi-timeout copied kernel', multi_copy, multi_timeout_cfg, multi_timeout_iso, multi_timeout_auth, 'Invalid isolated AP startup kernel'),
            ('multi-timeout wrong architecture', multi_kernel, multi_timeout_cfg, multi_timeout_iso, multi_timeout_auth + ['--arch', 'i386'], 'Invalid isolated AP startup kernel'),
            ('multi-timeout conflicting watchdog', multi_kernel, multi_timeout_cfg, multi_timeout_iso, multi_timeout_auth + ['--allow-watchdog-fault'], 'conflicting authorization'),
            ('multi-timeout conflicting block write', multi_kernel, multi_timeout_cfg, multi_timeout_iso, multi_timeout_auth + ['--allow-block-write'], 'conflicting authorization'),
            ('multi-timeout outside acceptance directory', multi_kernel, multi_timeout_cfg, output, multi_timeout_auth, 'dedicated acceptance directory'),
            ('multi-execute output in multi-timeout directory', multi_kernel, multi_execute_cfg, multi_timeout_iso, multi_execute_auth, 'dedicated acceptance directory'),
            ('multi-timeout token without timeout authorization', multi_kernel, multi_timeout_cfg, multi_execute_iso, multi_execute_auth, 'explicit authorization in both boot entries'),
            ('production with multi-timeout token', normal, multi_timeout_cfg, output, [], 'forbidden in normal images')
        ])
        for prerequisite in multi_execute_auth:
            expected = multi_marker_error if prerequisite == '--allow-ap-multi-prepare' else multi_conflict_error if prerequisite == '--allow-ap-startup' else multi_timeout_required
            options = [flag for flag in multi_timeout_auth if flag != prerequisite]
            cases.append(('multi-timeout missing ' + prerequisite, multi_kernel, multi_timeout_cfg, output, options, expected))
        for name, config, target in [('prepare', multi_cfg, multi_iso), ('memory', memory_cfg, memory_iso), ('context', context_cfg, context_iso), ('execute', multi_execute_cfg, multi_execute_iso), ('single-timeout', timeout_cfg, timeout_iso)]:
            cases.append(('multi-timeout wrong token ' + name, multi_kernel, config, multi_timeout_iso, multi_timeout_auth, 'explicit authorization in both boot entries'))
            cases.append(('multi-timeout wrong output ' + name, multi_kernel, multi_timeout_cfg, target, multi_timeout_auth, 'dedicated acceptance directory'))
        multi_timeout_original = multi_timeout_cfg.read_text(encoding='utf-8')
        multi_timeout_token = 'yuanxiangos.ap_startup=multi-timeout'
        assert multi_timeout_original.count(multi_timeout_token) == 2
        for name, content, expected in [
            ('multi-timeout-missing', multi_timeout_original.replace(multi_timeout_token, ''), 'explicit authorization in both boot entries'),
            ('multi-timeout-partial', multi_timeout_original.replace(multi_timeout_token, '', 1), 'explicit authorization in both boot entries'),
            ('multi-timeout-duplicate', multi_timeout_original.replace(multi_timeout_token, multi_timeout_token + ' ' + multi_timeout_token, 1), 'explicit authorization in both boot entries'),
            ('multi-timeout-conflicting-execute', multi_timeout_original.replace(multi_timeout_token, multi_timeout_token + ' yuanxiangos.ap_startup=multi-execute', 1), 'explicit authorization in both boot entries'),
            ('multi-timeout-malformed', multi_timeout_original.replace(multi_timeout_token, multi_timeout_token + '-invalid'), 'explicit authorization in both boot entries'),
            ('multi-timeout-without-apic', multi_timeout_original.replace('yuanxiangos.irq=apic', 'yuanxiangos.irq=pic'), 'requires APIC and runtime probe'),
            ('multi-timeout-without-runtime-probe', multi_timeout_original.replace('yuanxiangos.runtime_probe=1', ''), 'requires APIC and runtime probe'),
            ('multi-timeout-conflicting-fault', multi_timeout_original.replace(multi_timeout_token, multi_timeout_token + ' yuanxiangos.watchdogfault=stall'), 'Conflicting AP startup boot authorization')
        ]:
            config = temporary / (name + '.cfg')
            config.write_text(content, encoding='utf-8')
            cases.append((name, multi_kernel, config, multi_timeout_iso, multi_timeout_auth, expected))
        for name, kernel, config, target, options, expected in cases:
            if target not in protected:
                assert not target.exists(), target
            command = [sys.executable, str(ROOT / 'sdk/build/package_iso.py'),
                       '--arch', 'x86_64', '--kernel', str(kernel),
                       '--grub', str(config), '--output', str(target)]
            result = subprocess.run(command + options, cwd=ROOT, capture_output=True,
                                    text=True, timeout=30)
            assert result.returncode == 2, (name, result.returncode, result.stderr)
            assert expected in result.stderr, (name, result.stderr)
            if target not in protected:
                assert not target.exists(), (name, 'Unexpected ISO creation')
            assert all(digest(path) == hashes[path] for path in protected), name
            print('[PASS]', name, flush=True)
        print(f'[PASS] AP startup packaging isolation {len(cases)}/{len(cases)}', flush=True)


if __name__ == '__main__':
    main()
