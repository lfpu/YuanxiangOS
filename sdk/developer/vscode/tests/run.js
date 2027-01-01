'use strict';
const assert = require('node:assert/strict');
const vscode = require('vscode');
const fs = require('node:fs');
const path = require('node:path');

async function run() {
    // Use the real clangd extension for configuration integration testing.
    const extension = vscode.extensions.getExtension('yuanxiangos-local.yuanxiangos-developer');
    assert.ok(extension, 'YuanxiangOS extension must be available');
    await extension.activate();
    assert.ok(extension.isActive, 'Extension activation failed');
    const commands = await vscode.commands.getCommands(true);
    for (const command of ['selectSdk', 'doctor', 'new', 'buildRelease', 'buildDebug', 'clean', 'inspect', 'configureEditor']) {
        assert.ok(commands.includes('yuanxiangos.' + command), 'Missing command: ' + command);
    }
    const sdk = process.env.YUANXIANGOS_SDK_ROOT;
    assert.ok(sdk, 'SDK path missing');
    await vscode.workspace.getConfiguration('yuanxiangos').update('sdkPath', sdk, vscode.ConfigurationTarget.Global);
    const folder = vscode.workspace.workspaceFolders[0];
    const root = folder.uri.fsPath;
    const artifact = path.join(root, '.yuanxiangos-build', 'Release', 'applications', 'EditorSmoke.xap');
    assert.ok(!fs.existsSync(artifact), 'Test artifact must not exist before build');
    await vscode.commands.executeCommand('yuanxiangos.buildRelease');
    assert.ok(fs.existsSync(artifact), 'VS Code build command did not produce application');
    assert.ok(fs.existsSync(path.join(root, '.yuanxiangos-build', 'Release', 'compile_commands.json')), 'Compilation database missing');
    // Editor integration requires the real Marketplace extension. Record it independently.
    const clangdExtension = vscode.extensions.getExtension('llvm-vs-code-extensions.vscode-clangd');
    const buildEvidence = { activation: true, commands: 8, build: true, artifactBytes: fs.statSync(artifact).size, compilationDatabase: true, clangdIntegration: clangdExtension ? 'PENDING' : 'NOT_RUN' };
    fs.writeFileSync(path.join(root, 'extension-build-acceptance.json'), JSON.stringify(buildEvidence, null, 2));
    if (!clangdExtension) return;
    await vscode.commands.executeCommand('yuanxiangos.configureEditor');
    assert.equal(vscode.workspace.getConfiguration('clangd', folder.uri).get('path'), path.join(sdk, 'toolchain', 'bin', 'clangd.exe'));
    const evidence = { activation: true, commands: 8, build: true, artifactBytes: fs.statSync(artifact).size, compilationDatabase: true, clangdPath: vscode.workspace.getConfiguration('clangd', folder.uri).get('path') };
    fs.writeFileSync(path.join(root, 'extension-acceptance.json'), JSON.stringify(evidence, null, 2));
    console.log('[PASS] Extension activation, command registration, actual build task and clangd configuration');
}

module.exports = { run };
