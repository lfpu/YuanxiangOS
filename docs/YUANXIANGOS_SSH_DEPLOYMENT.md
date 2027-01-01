# YuanxiangOS SSH Deployment Guide

## 1. Overview

The native AMD64 SSH service is included in standard BIOS and hybrid ISO builds. Networking and DHCP start automatically. SSH remains disabled unless an explicit deployment configuration is supplied.

The service runs in Ring 3, supports Ed25519 public-key authentication and provides the restricted gsh interactive terminal. The default guest listening port is 2222 and the username is yuanxiang.

## 2. Generate your client identity

Run the following command in an interactive Windows PowerShell terminal:

```powershell
ssh-keygen -t ed25519 -f "$env:USERPROFILE\.ssh\graphos_ed25519"
```

Choose a passphrase when prompted. Do not overwrite an existing identity. Keep the private key on Windows; only the .pub file is used for provisioning.

## 3. Provision the test deployment

From the YuanxiangOS project root:

```powershell
python sdk/build/provision_ssh.py --authorized-key "$env:USERPROFILE\.ssh\graphos_ed25519.pub" --name test --port 2222
```

This creates an independent server identity under build/ssh-deployment/test. Existing deployment credentials are never overwritten automatically.

Restrict access to this directory using Windows NTFS permissions. The configuration contains the host private key. Do not commit, upload, share or distribute this directory or its private ISO images.

## 4. Build the private ISO

For a BIOS VirtualBox VM:

```powershell
.\build.bat sshiso
```

Output: build/ssh-deployment/test/yuanxiangos-private.iso

For BIOS and UEFI support:

```powershell
.\build.bat sshhybridiso
```

Output: build/ssh-deployment/test/yuanxiangos-hybrid-private.iso

The regular build.bat grubiso command continues to generate the standard hybrid ISO without deployment credentials. It does not enable SSH automatically.

## 5. Configure VirtualBox

Power off the test VM before changing its optical image. Mount the private deployment ISO, retain NAT networking and Intel PRO/1000 MT Desktop (82540EM), and enable the virtual cable.

Add a TCP NAT port forwarding rule named YuanxiangOS-SSH:

- Host IP: 127.0.0.1
- Host port: 2222
- Guest IP: 10.0.2.15 (adjust if DHCP assigns a different address)
- Guest port: 2222

Do not bind the host port to all network interfaces for local development.

## 6. Start YuanxiangOS and connect

Wait for netstat to report Status: ready. The configured SSH service starts automatically after network initialization.

Create a pinned known-hosts file using the independently generated public host identity:

```powershell
$pub = (Get-Content build/ssh-deployment/test/host_key.pub -Raw).Trim()
Set-Content build/ssh-deployment/test/known_hosts -Value ('[127.0.0.1]:2222 ' + $pub) -Encoding ascii
ssh -tt -p 2222 -o StrictHostKeyChecking=yes -o UserKnownHostsFile=build/ssh-deployment/test/known_hosts -o IdentitiesOnly=yes -i "$env:USERPROFILE\.ssh\graphos_ed25519" yuanxiang@127.0.0.1
```

The client may prompt for the private-key passphrase. Never disable host identity verification to work around a connection error.

## 7. Local service management

From the local Pacific Terminal:

- sshd status: Show configuration, enabled state, network readiness and service lifecycle state.
- sshd stop: Queue a request to stop the service and close its listener.
- sshd start: Queue a request to start the provisioned service.

The kernel validates the local GUI process identity. Remote SSH sessions cannot start or stop SSH itself. Authorized remote sessions may inspect services and, under management=on, control the HTTP service. These settings are runtime-only and are reset on reboot according to the deployment configuration.

## 8. Validation and limitations

- QEMU default deployment integration: PASS, 31.9 seconds.
- Unconfigured standard ISO does not expose an SSH listener: PASS.
- VirtualBox DHCP automatic SSH startup: PASS.
- Authorized public-key authentication and pinned host identity: PASS.
- Unauthorized public-key rejection: PASS.
- Ring 3 unauthorized management and credential retrieval rejection: PASS.
- VirtualBox interactive PTY: PASS.
- Local service stop, restart with unchanged host identity, and Terminal resource reclamation: PASS, 13.3 seconds.
- Private BIOS deployment build helper: PASS, 14.5 seconds.
- Standard build.bat grubiso: PASS, 62.1 seconds.
- Both standard ISO images checked for absence of ssh-config.bin: PASS.

The private deployment ISO contains unencrypted host key material and must be treated as a sensitive local development artifact. Kernel isolation does not protect the key from someone who can read the ISO on the host. This is not a hardened production SSH deployment. Persistent runtime settings, multi-user administration and encrypted persistent key storage are not implemented.

The automated integration tests used independent test credentials. Your personal client key, test deployment and target VirtualBox VM must be configured separately. Existing user VM configuration has not been modified by the integration tests.

## YuanxiangOS 1.0 Taichu: remote management and applications

New production SSH deployments authenticate the account `yuanxiang` using the existing provisioned Ed25519 client key. The previous username `yuanxiangos` is rejected by the new production SSH service. The SSH protocol identification is `SSH-2.0-YuanxiangOS_1.0`. Existing private deployment identities and the SSH configuration binary format are unchanged.

From the project root in WSL Ubuntu, rebuild the existing private deployment with:

```bash
python3 sdk/build/build_ssh_deployment.py --name test --hybrid --management on --output-name yuanxiang-hybrid-private.iso
```

Management policy is selected by the deployment owner:

- `off`: remote service management and log inspection are denied.
- `inspect` (private deployment builder default): permits `service list`, `service status NAME`, `server status`, and `logs`; service lifecycle changes remain denied.
- `on`: additionally permits starting and stopping the HTTP service. Remote control of SSH itself and other critical system services remains denied.

Public images receive no remote management authorization. Authentication, host-key verification, executable identity checking, process isolation and service capability checks remain mandatory.

Available remote commands include `service list`, `service status http`, `service start http`, `service stop http`, `logs`, `logs http`, `logs runtime info`, and `help`. Lifecycle operations require the corresponding deployment policy.

SSH and Desktop Terminal use the unified application runtime. SSH exposes registered CLI and DualMode applications, but not GUI-only, supervised service, diagnostic-only or internal executables. The nine standard production applications contain no ordinary CLI application, so `help` correctly reports `No CLI applications installed.` until an appropriate application is included.

To package an independently built AMD64 application, repeat the `--app` argument for each additional `.xap` file. For example:

```bash
python3 sdk/build/build_ssh_deployment.py --name test --hybrid --management on --app /path/to/MyCli.xap
```

The private deployment supports up to six additional applications under the current 16-module boot limit, including the nine bundled applications and one private SSH configuration module. Application metadata and launch modes remain subject to the kernel application registry and execution policy. Acceptance probes are not included in production images by default.

The private ISO remains at `build/ssh-deployment/test/yuanxiangos-hybrid-private.iso` for build-script compatibility. It contains private host key material and must never be distributed or committed.

To retain the previous private ISO while rebuilding, specify `--output-name yuanxiang-hybrid-private.iso`. The new SSH management acceptance image uses this filename and the existing provisioned deployment configuration. Switch the VM to the new ISO and reconnect using `yuanxiang` with the existing client key. Never distribute the private ISO.
