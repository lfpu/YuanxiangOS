'use strict';
const vscode = require('vscode');
const fs = require('fs');
const path = require('path');
const childProcess = require('child_process');

function discoverSdk() {
    const root = vscode.workspace.getConfiguration('yuanxiangos').get('sdkPath') || process.env.YUANXIANGOS_SDK_ROOT;
    if (!root) throw new Error('YuanxiangOS SDK not configured. Run YuanxiangOS: Select SDK.');
    const absolute = path.resolve(root);
    const executable = path.join(absolute, 'bin', 'yuanxiangos.exe');
    const metadata = JSON.parse(fs.readFileSync(path.join(absolute, 'sdk.json'), 'utf8'));
    if (metadata.architecture !== 'x86_64' || metadata.abiVersion !== 262144 || metadata.manifestVersion !== 2 || metadata.manifestSize !== 320 || !fs.existsSync(executable)) {
        throw new Error('Incompatible or incomplete YuanxiangOS SDK.');
    }
    return { root: absolute, executable, version: metadata.version };
}

async function selectProject() {
    const folders = (vscode.workspace.workspaceFolders || []).filter(folder => folder.uri.scheme === 'file' && fs.existsSync(path.join(folder.uri.fsPath, 'yuanxiangos.toml')));
    if (!folders.length) throw new Error('Open a YuanxiangOS application folder containing yuanxiangos.toml.');
    if (folders.length === 1) return folders[0];
    const choice = await vscode.window.showQuickPick(folders.map(folder => ({ label: folder.name, description: folder.uri.fsPath, folder })), { placeHolder: 'Select YuanxiangOS project' });
    return choice && choice.folder;
}

function activate(context) {
    const output = vscode.window.createOutputChannel('YuanxiangOS');
    const status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left, 90);
    const activeProjects = new Set();
    const children = new Set();
    status.command = 'yuanxiangos.selectSdk';
    context.subscriptions.push(output, status, { dispose() { for (const child of children) child.kill(); } });

    function refresh() {
        try {
            const sdk = discoverSdk();
            status.text = `$(tools) YuanxiangOS ${sdk.version}`;
            status.tooltip = sdk.root;
        } catch (error) {
            status.text = '$(warning) YuanxiangOS SDK';
            status.tooltip = error.message;
        }
        if ((vscode.workspace.workspaceFolders || []).some(folder => fs.existsSync(path.join(folder.uri.fsPath, 'yuanxiangos.toml')))) status.show();
        else status.hide();
    }

    function register(name, handler) {
        context.subscriptions.push(vscode.commands.registerCommand('yuanxiangos.' + name, async () => {
            try {
                if (process.platform !== 'win32') throw new Error('YuanxiangOS Developer SDK 1.0 requires Windows.');
                if (!vscode.workspace.isTrusted) throw new Error('Trust this workspace before running build tools.');
                await handler();
            } catch (error) {
                output.appendLine(String(error.message || error));
                vscode.window.showErrorMessage(String(error.message || error));
            }
        }));
    }

    function run(args, cwd, sdk = discoverSdk()) {
        output.show(true);
        output.appendLine(`\n> yuanxiangos ${args.join(' ')}`);
        return new Promise((resolve, reject) => {
            const child = childProcess.spawn(sdk.executable, args, { cwd, shell: false, windowsHide: true, env: { ...process.env, YUANXIANGOS_SDK_ROOT: sdk.root } });
            children.add(child);
            child.stdout.on('data', data => output.append(data.toString()));
            child.stderr.on('data', data => output.append(data.toString()));
            child.on('error', error => { children.delete(child); reject(error); });
            child.on('close', code => { children.delete(child); if (code === 0) resolve(); else reject(new Error(`YuanxiangOS command failed: ${code}`)); });
        });
    }

    async function task(args, title) {
        const folder = await selectProject();
        if (!folder) return;
        const sdk = discoverSdk();
        const key = folder.uri.fsPath.toLowerCase();
        if (activeProjects.has(key)) throw new Error('A YuanxiangOS build or clean task is already running for this project.');
        activeProjects.add(key);
        const execution = new vscode.ProcessExecution(sdk.executable, args, { cwd: folder.uri.fsPath, env: { YUANXIANGOS_SDK_ROOT: sdk.root } });
        const buildTask = new vscode.Task({ type: 'yuanxiangos', operation: title }, folder, title, 'YuanxiangOS', execution, args[0] === 'build' ? ['$gcc'] : []);
        buildTask.presentationOptions = { reveal: vscode.TaskRevealKind.Always, clear: true };
        if (args[0] === 'build') buildTask.group = vscode.TaskGroup.Build;
        try {
            await new Promise((resolve, reject) => {
                const subscription = vscode.tasks.onDidEndTaskProcess(event => {
                    if (event.execution.task !== buildTask && (event.execution.task.name !== title || event.execution.task.scope !== folder)) return;
                    subscription.dispose();
                    if (event.exitCode === 0) resolve();
                    else reject(new Error(`${title} failed or was cancelled.`));
                });
                vscode.tasks.executeTask(buildTask).then(undefined, error => { subscription.dispose(); reject(error); });
            });
            vscode.window.setStatusBarMessage(`YuanxiangOS: ${title} completed`, 4000);
        } finally { activeProjects.delete(key); }
    }

    register('selectSdk', async () => {
        const selected = await vscode.window.showOpenDialog({ canSelectFolders: true, canSelectFiles: false, canSelectMany: false, openLabel: 'Select YuanxiangOS SDK' });
        if (!selected) return;
        const root = selected[0].fsPath;
        const metadata = JSON.parse(fs.readFileSync(path.join(root, 'sdk.json'), 'utf8'));
        if (metadata.abiVersion !== 262144 || metadata.manifestVersion !== 2 || !fs.existsSync(path.join(root, 'bin', 'yuanxiangos.exe'))) throw new Error('Selected folder is not a compatible YuanxiangOS SDK.');
        await vscode.workspace.getConfiguration('yuanxiangos').update('sdkPath', root, vscode.ConfigurationTarget.Global);
        refresh();
    });
    register('doctor', async () => { const sdk = discoverSdk(); await run(['doctor'], sdk.root, sdk); });
    register('new', async () => {
        const type = await vscode.window.showQuickPick(['cli', 'gui', 'dual-mode', 'service'], { placeHolder: 'Application type' });
        if (!type) return;
        if (type === 'service') {
            const accept = await vscode.window.showWarningMessage('Service applications require explicit supervisor authorization. Compiling one does not grant permission to run or listen.', 'Continue');
            if (!accept) return;
        }
        const name = await vscode.window.showInputBox({ prompt: 'Application name', validateInput: value => /^[A-Za-z][A-Za-z0-9_-]{0,30}$/.test(value) ? null : 'Use 1-31 ASCII letters, digits, hyphens or underscores; start with a letter.' });
        if (!name) return;
        const id = await vscode.window.showInputBox({ prompt: 'Choose an application ID unique on the target system', validateInput: value => /^\d+$/.test(value) && Number(value) >= 4 && Number(value) <= 2147483647 ? null : 'Application ID must be 4-2147483647.' });
        if (!id) return;
        const location = await vscode.window.showOpenDialog({ canSelectFolders: true, canSelectFiles: false, canSelectMany: false, openLabel: 'Create project here' });
        if (!location) return;
        await run(['new', name, '--type', type, '--id', id], location[0].fsPath);
        await vscode.commands.executeCommand('vscode.openFolder', vscode.Uri.file(path.join(location[0].fsPath, name)), { forceNewWindow: true });
    });
    register('buildRelease', () => task(['build', '--release'], 'Build Release'));
    register('buildDebug', () => task(['build', '--debug'], 'Build Debug'));
    register('clean', () => task(['clean'], 'Clean'));
    register('inspect', async () => {
        const files = await vscode.window.showOpenDialog({ canSelectMany: false, filters: { 'YuanxiangOS Application': ['xap'] } });
        if (!files) return;
        await run(['inspect', files[0].fsPath], path.dirname(files[0].fsPath));
    });
    register('configureEditor', async () => {
        const folder = await selectProject();
        if (!folder) return;
        const sdk = discoverSdk();
        if (!vscode.extensions.getExtension('llvm-vs-code-extensions.vscode-clangd')) {
            throw new Error('Install the LLVM clangd extension (llvm-vs-code-extensions.vscode-clangd) before configuring the editor. YuanxiangOS build commands remain available without it.');
        }
        const clangd = path.join(sdk.root, 'toolchain', 'bin', 'clangd.exe');
        if (!fs.existsSync(clangd)) throw new Error('Bundled clangd is missing.');
        await vscode.workspace.getConfiguration('clangd', folder.uri).update('path', clangd, vscode.ConfigurationTarget.WorkspaceFolder);
        vscode.window.showInformationMessage('YuanxiangOS clangd configured. Build Release once to generate compile_commands.json. Restart clangd if needed.');
    });
    context.subscriptions.push(vscode.workspace.onDidChangeConfiguration(refresh), vscode.workspace.onDidChangeWorkspaceFolders(refresh));
    refresh();
}

module.exports = { activate };
