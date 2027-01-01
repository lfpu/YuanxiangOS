.DEFAULT_GOAL := all
ROOT := ../../..
VENDOR := $(ROOT)/build/vendor/dropbear-2025.89
STAGED := $(ROOT)/build/ssh-crypto-src
OUT := $(ROOT)/build/ssh-crypto-objects
LTC := $(VENDOR)/libtomcrypt/src
CC := gcc
CFLAGS := -m64 -mcmodel=large -std=c11 -O2 -Wall -Wextra -ffreestanding -fno-builtin -fno-pie -fno-pic -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -mno-red-zone -mgeneral-regs-only -ffunction-sections -fdata-sections -I. -I$(STAGED) -I$(LTC)/headers -I$(VENDOR)/libtommath

OBJECTS := $(OUT)/curve25519.o $(OUT)/sha256.o $(OUT)/sha512.o $(OUT)/chacha_setup.o $(OUT)/chacha_crypt.o $(OUT)/chacha_ivctr64.o $(OUT)/poly1305.o $(OUT)/runtime.o

.PHONY: all prepare
all: $(OBJECTS)

prepare:
	python3 prepare_sources.py

$(OUT)/curve25519.o: $(STAGED)/curve25519.c options.h includes.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/sha%.o: $(LTC)/hashes/sha2/sha%.c options.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/chacha_%.o: $(LTC)/stream/chacha/chacha_%.c options.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/poly1305.o: $(LTC)/mac/poly1305/poly1305.c options.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/runtime.o: runtime.c Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

.PHONY: self-test-object
self-test-object: $(OUT)/self_test.o

$(OUT)/self_test.o: self_test.c includes.h options.h Makefile
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

SDK := $(ROOT)/sdk
PROBE_OUT := $(ROOT)/build/applications/x86_64/CryptoProbe.xap
CXX := g++
CXXFLAGS := -m64 -std=c++17 -O2 -Wall -Wextra -ffreestanding -fno-builtin -fno-pie -fno-pic -fno-exceptions -fno-rtti -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -mno-red-zone -mgeneral-regs-only -mcmodel=large -ffunction-sections -fdata-sections -I$(SDK)/include

.PHONY: probe
probe: $(PROBE_OUT)

$(OUT)/probe.o: probe.cpp Makefile $(SDK)/include/yuanxiangos/syscall.h
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/random.o: random.cpp Makefile $(SDK)/include/yuanxiangos/random.h
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(PROBE_OUT): $(OBJECTS) $(OUT)/self_test.o $(OUT)/probe.o $(OUT)/random.o $(SDK)/linker/user_x86_64.ld
	mkdir -p $(@D)
	ld -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_x86_64.ld -o $@ $(OBJECTS) $(OUT)/self_test.o $(OUT)/probe.o $(OUT)/random.o $(SSH_WIRE_OBJECTS)

SSH_WIRE_OBJECTS := $(OUT)/wire.o $(OUT)/kex.o $(OUT)/wire_test.o $(OUT)/packet.o $(OUT)/packet_test.o $(OUT)/key_exchange.o $(OUT)/key_exchange_test.o $(OUT)/encrypted_packet.o $(OUT)/encrypted_packet_test.o $(OUT)/transport.o $(OUT)/transport_test.o $(OUT)/server_exchange.o $(OUT)/server_exchange_test.o $(OUT)/authentication.o $(OUT)/authentication_test.o

$(OUT)/wire.o: ../wire.cpp ../wire.h Makefile
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/kex.o: ../kex.cpp ../kex.h ../wire.h Makefile
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/wire_test.o: ../wire_test.cpp ../kex.h ../wire.h Makefile
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(PROBE_OUT): $(SSH_WIRE_OBJECTS)

$(OUT)/packet.o: ../packet.cpp ../packet.h ../wire.h Makefile
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/packet_test.o: ../packet_test.cpp ../packet.h ../wire.h Makefile
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/key_exchange.o: ../key_exchange.cpp ../key_exchange.h ../wire.h options.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -I. -I$(STAGED) -I$(LTC)/headers -I$(VENDOR)/libtommath -c $< -o $@

.PHONY: key-exchange-object
key-exchange-object: $(OUT)/key_exchange.o

$(STAGED)/kex_vectors.h: generate_kex_vectors.py
	python3 generate_kex_vectors.py

$(OUT)/key_exchange_test.o: ../key_exchange_test.cpp ../key_exchange.h $(STAGED)/kex_vectors.h Makefile
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

$(OUT)/encrypted_packet.o: ../encrypted_packet.cpp ../encrypted_packet.h ../packet.h ../wire.h options.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -I. -I$(STAGED) -I$(LTC)/headers -I$(VENDOR)/libtommath -c $< -o $@

.PHONY: encrypted-packet-object
encrypted-packet-object: $(OUT)/encrypted_packet.o

$(OUT)/encrypted_packet_test.o: ../encrypted_packet_test.cpp ../encrypted_packet.h $(STAGED)/packet_vectors.h Makefile
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

$(OUT)/transport.o: ../transport.cpp ../transport.h ../encrypted_packet.h ../key_exchange.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

.PHONY: transport-object
transport-object: $(OUT)/transport.o

$(OUT)/transport_test.o: ../transport_test.cpp ../transport.h ../encrypted_packet.h Makefile
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OUT)/server_exchange.o: ../server_exchange.cpp ../server_exchange.h ../key_exchange.h ../packet.h ../wire.h $(STAGED)/curve25519.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

.PHONY: server-exchange-object
server-exchange-object: $(OUT)/server_exchange.o

$(OUT)/server_exchange_test.o: ../server_exchange_test.cpp ../server_exchange.h $(STAGED)/exchange_vectors.h Makefile
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

$(OUT)/socket_stream.o: ../socket_stream.cpp ../socket_stream.h ../transport.h $(SDK)/include/yuanxiangos/network.h $(SDK)/include/yuanxiangos/random.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

.PHONY: socket-stream-object
socket-stream-object: $(OUT)/socket_stream.o

$(OUT)/handshake.o: ../handshake.cpp ../handshake.h ../socket_stream.h ../server_exchange.h ../kex.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

.PHONY: handshake-object
handshake-object: $(OUT)/handshake.o

# Experimental handshake application. Excludes all deterministic test vectors.
HANDSHAKE_OUT := $(ROOT)/build/applications/x86_64/SSHHandshakeProbe.xap
HANDSHAKE_OBJECTS := $(OUT)/wire.o $(OUT)/kex.o $(OUT)/packet.o $(OUT)/key_exchange.o $(OUT)/encrypted_packet.o $(OUT)/transport.o $(OUT)/server_exchange.o $(OUT)/socket_stream.o $(OUT)/handshake.o $(OUT)/handshake_probe.o $(OUT)/random.o

.PHONY: handshake-probe
handshake-probe: $(HANDSHAKE_OUT)

$(OUT)/handshake_probe.o: ../handshake_probe.cpp ../handshake.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(HANDSHAKE_OUT): $(OBJECTS) $(HANDSHAKE_OBJECTS) $(SDK)/linker/user_x86_64.ld
	mkdir -p $(@D)
	ld -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_x86_64.ld -o $@ $(OBJECTS) $(HANDSHAKE_OBJECTS)

$(OUT)/authentication.o: ../authentication.cpp ../authentication.h ../wire.h $(STAGED)/curve25519.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

.PHONY: authentication-object
authentication-object: $(OUT)/authentication.o

$(OUT)/authentication_test.o: ../authentication_test.cpp ../authentication.h $(STAGED)/auth_vectors.h Makefile
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

$(OUT)/auth_session.o: ../auth_session.cpp ../auth_session.h ../authentication.h ../socket_stream.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

.PHONY: auth-session-object
auth-session-object: $(OUT)/auth_session.o

$(OUT)/command_session.o: ../command_session.cpp ../command_session.h ../socket_stream.h $(SDK)/include/yuanxiangos/shell.h $(SDK)/include/yuanxiangos/network.h $(SDK)/include/yuanxiangos/shell_session.h $(SDK)/include/yuanxiangos/shell_editor.h $(SDK)/include/yuanxiangos/shell_path.h $(SDK)/include/yuanxiangos/system_query.h ../terminal_input.h ../terminal_output.h ../terminal_queue.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

.PHONY: command-session-object
command-session-object: $(OUT)/command_session.o

# Explicitly provisioned public-key login test. No authentication test vectors.
LOGIN_OUT := $(ROOT)/build/applications/x86_64/SSHLoginProbe.xap
LOGIN_OBJECTS := $(filter-out $(OUT)/handshake_probe.o,$(HANDSHAKE_OBJECTS)) $(OUT)/login_probe.o $(OUT)/authentication.o $(OUT)/auth_session.o $(OUT)/command_session.o $(OUT)/shell_input.o

.PHONY: login-probe
login-probe: $(LOGIN_OUT)

$(OUT)/login_probe.o: ../login_probe.cpp ../handshake.h ../auth_session.h ../command_session.h $(STAGED)/login_fixture.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

$(LOGIN_OUT): $(OBJECTS) $(LOGIN_OBJECTS) $(SDK)/linker/user_x86_64.ld
	mkdir -p $(@D)
	ld -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_x86_64.ld -o $@ $(OBJECTS) $(LOGIN_OBJECTS)

# Bounded consecutive-session interoperability fixture.
MULTI_OUT := $(ROOT)/build/applications/x86_64/SSHMultiSessionProbe.xap
MULTI_OBJECTS := $(filter-out $(OUT)/login_probe.o,$(LOGIN_OBJECTS)) $(OUT)/multi_session_probe.o

.PHONY: multi-session-probe
multi-session-probe: $(MULTI_OUT)

$(OUT)/multi_session_probe.o: ../multi_session_probe.cpp ../handshake.h ../auth_session.h ../command_session.h $(STAGED)/login_fixture.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -I$(STAGED) -c $< -o $@

$(MULTI_OUT): $(OBJECTS) $(MULTI_OBJECTS) $(SDK)/linker/user_x86_64.ld
	mkdir -p $(@D)
	ld -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_x86_64.ld -o $@ $(OBJECTS) $(MULTI_OBJECTS)

CONFIG_PROBE_OUT := $(ROOT)/build/applications/x86_64/SSHConfigProbe.xap

.PHONY: config-probe
config-probe: $(CONFIG_PROBE_OUT)

$(OUT)/config_probe.o: ../config_probe.cpp $(SDK)/include/yuanxiangos/ssh.h $(SDK)/include/yuanxiangos/syscall.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(CONFIG_PROBE_OUT): $(OUT)/config_probe.o $(SDK)/linker/user_x86_64.ld
	mkdir -p $(@D)
	ld -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_x86_64.ld -o $@ $(OUT)/config_probe.o

# Configuration-driven SSH service. No embedded test identities.
SERVICE_OUT := $(ROOT)/build/applications/x86_64/SSHService.xap
SERVICE_OBJECTS := $(filter-out $(OUT)/login_probe.o,$(LOGIN_OBJECTS)) $(OUT)/service.o

.PHONY: ssh-service
ssh-service: $(SERVICE_OUT)

$(OUT)/service.o: ../service.cpp ../handshake.h ../auth_session.h ../command_session.h $(SDK)/include/yuanxiangos/ssh.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(SERVICE_OUT): $(OBJECTS) $(SERVICE_OBJECTS) $(SDK)/linker/user_x86_64.ld
	mkdir -p $(@D)
	ld -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_x86_64.ld -o $@ $(OBJECTS) $(SERVICE_OBJECTS)

SERVICE_CONFIG_TEST_OUT := $(ROOT)/build/applications/x86_64/SSHServiceConfigTest.xap

.PHONY: service-config-test
service-config-test: $(SERVICE_CONFIG_TEST_OUT)

$(OUT)/service_config_test.o: ../service_config_test.cpp $(SDK)/include/yuanxiangos/ssh.h $(SDK)/include/yuanxiangos/network.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(SERVICE_CONFIG_TEST_OUT): $(OUT)/service_config_test.o $(SDK)/linker/user_x86_64.ld
	mkdir -p $(@D)
	ld -m elf_x86_64 -nostdlib -static --no-undefined --gc-sections --build-id=none -z noexecstack -z max-page-size=4096 -T $(SDK)/linker/user_x86_64.ld -o $@ $(OUT)/service_config_test.o

$(OUT)/shell_input.o: ../shell_input.cpp ../shell_input.h Makefile
	mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# Track the shared CLI protocol and asynchronous execution SDK dependencies.
$(OUT)/command_session.o: $(wildcard $(SDK)/include/yuanxiangos/shell_worker*.h) $(SDK)/include/yuanxiangos/tty_stream.h $(SDK)/include/yuanxiangos/process.h $(SDK)/include/yuanxiangos/shell_arguments.h

# Product presentation metadata is independent of the SSH wire protocol.
$(OUT)/command_session.o: $(SDK)/include/yuanxiangos/system_brand.h

# Keep SSH identification and exchange transcript branding synchronized.
$(OUT)/handshake.o: $(SDK)/include/yuanxiangos/system_brand.h

$(OUT)/service.o: $(SDK)/include/yuanxiangos/system_brand.h
