# YuanxiangOS lwIP port

Upstream: https://github.com/lwip-tcpip/lwip.git

- Version: 2.2.1
- Release tag: STABLE-2_2_1_RELEASE
- Tag object: 009c2256469004009488b3385ba269461e8eb616
- Source commit: 77dcd25a72509eb83f72b033d219b1d40cd8eb95
- License: BSD-style three-clause license; see docs/LWIP_LICENSE.txt and upstream source notices.

This port uses the raw API with NO_SYS=1. The network stack runs only in kernel main context, using YuanxiangOS Link for Ethernet frames, bounded memory pools and the PIT-derived monotonic clock. Linux binaries and POSIX sockets are not used.

The upstream checkout is staged in build/vendor/lwip-2.2.1. Build integration must verify the pinned dependency and preserve its license in distributed artifacts.

Do not expose TCP listeners until initialization, random-number generation, packet validation, connection limits and timeout handling have been tested. lwIP random generation must not rely on PIT ticks, MAC addresses or a fixed seed. SSH will require a separate reviewed cryptographic random-number interface and authenticated server implementation.

Status: enabled by default in the AMD64 kernel. The port supports E1000 Ethernet, automatic DHCP, static IPv4 configuration and native Ring 3 TCP Socket APIs. QEMU and VirtualBox DHCP integration tests have passed. SSH remains separately provisioned, and native Wi-Fi is not yet implemented.
