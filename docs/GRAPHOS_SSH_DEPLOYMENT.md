# GraphOS SSH Deployment Guide

## 1. Overview

The native AMD64 SSH service is included in standard BIOS and hybrid ISO builds. Networking and DHCP start automatically. SSH remains disabled unless an explicit deployment configuration is supplied.

The service runs in Ring 3, supports Ed25519 public-key authentication and provides the restricted gsh interactive terminal. The default guest listening port is 2222 and the username is graphos.

## 2. Generate your client identity

Run the following command in an interactive Windows PowerShell terminal:

```powershell
ssh-keygen -t ed25519 -f "$env:USERPROFILE\.ssh\graphos_ed25519"
```

Choose a passphrase when prompted. Do not overwrite an existing identity. Keep the private key on Windows; only the .pub file is used for provisioning.

## 3. Provision the test deployment

From the GraphOS project root:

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

Output: build/ssh-deployment/test/graphos-private.iso

For BIOS and UEFI support:

```powershell
.\build.bat sshhybridiso
```

Output: build/ssh-deployment/test/graphos-hybrid-private.iso

The regular build.bat grubiso command continues to generate the standard hybrid ISO without deployment credentials. It does not enable SSH automatically.

## 5. Configure VirtualBox

Power off the test VM before changing its optical image. Mount the private deployment ISO, retain NAT networking and Intel PRO/1000 MT Desktop (82540EM), and enable the virtual cable.

Add a TCP NAT port forwarding rule named GraphOS-SSH:

- Host IP: 127.0.0.1
- Host port: 2222
- Guest IP: 10.0.2.15 (adjust if DHCP assigns a different address)
- Guest port: 2222

Do not bind the host port to all network interfaces for local development.

## 6. Start GraphOS and connect

Wait for netstat to report Status: ready. The configured SSH service starts automatically after network initialization.

Create a pinned known-hosts file using the independently generated public host identity:

```powershell
$pub = (Get-Content build/ssh-deployment/test/host_key.pub -Raw).Trim()
Set-Content build/ssh-deployment/test/known_hosts -Value ('[127.0.0.1]:2222 ' + $pub) -Encoding ascii
ssh -tt -p 2222 -o StrictHostKeyChecking=yes -o UserKnownHostsFile=build/ssh-deployment/test/known_hosts -o IdentitiesOnly=yes -i "$env:USERPROFILE\.ssh\graphos_ed25519" graphos@127.0.0.1
```

The client may prompt for the private-key passphrase. Never disable host identity verification to work around a connection error.

## 7. Local service management

From the local Pacific Terminal:

- sshd status: Show configuration, enabled state, network readiness and service lifecycle state.
- sshd stop: Queue a request to stop the service and close its listener.
- sshd start: Queue a request to start the provisioned service.

The kernel validates the local GUI process identity. Remote SSH sessions cannot manage the service. These settings are runtime-only and are reset on reboot according to the deployment configuration.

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
