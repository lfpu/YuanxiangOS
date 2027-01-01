# Pinned source checkout; never link a Linux liblwip binary into YuanxiangOS.
LWIPDIR := build/vendor/lwip-2.2.1/src
LWIPPORT := kernel/net/lwip_port
LWIP_CC := gcc
LWIP_FLAGS := -m64 -std=c11 -O2 -Wall -Wextra -ffreestanding -fno-builtin -fno-pie -fno-pic -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -mno-red-zone -mgeneral-regs-only -I$(LWIPPORT) -I$(LWIPDIR)/include

include $(LWIPDIR)/Filelists.mk
LWIP_SOURCES := $(COREFILES) $(CORE4FILES) $(LWIPDIR)/netif/ethernet.c
LWIP_OBJECTS := $(patsubst $(LWIPDIR)/%.c,$(OUT)/lwip/%.o,$(LWIP_SOURCES))
# The shared freestanding C runtime is linked by Makefile.x86_64.

$(OUT)/lwip/%.o: $(LWIPDIR)/%.c $(LWIPPORT)/lwipopts.h $(LWIPPORT)/arch/cc.h $(LWIPPORT)/lwip.mk
	mkdir -p $(@D)
	$(LWIP_CC) $(LWIP_FLAGS) -MMD -MP -c $< -o $@

.PHONY: lwip-objects
lwip-objects: $(LWIP_OBJECTS) $(OUT)/runtime/freestanding.o

-include $(LWIP_OBJECTS:.o=.d)

LWIP_CXX_FLAGS = $(CXXFLAGS) -fno-builtin -I$(LWIPPORT) -I$(LWIPDIR)/include
LWIP_ADAPTER_OBJECTS := $(OUT)/lwip/platform.o $(OUT)/lwip/adapter.o $(OUT)/lwip/socket_service.o $(OUT)/lwip/ssh_service_manager.o

$(OUT)/lwip/platform.o: $(LWIPPORT)/platform.cpp $(LWIPPORT)/platform.h $(LWIPPORT)/lwip.mk
	mkdir -p $(@D)
	$(CXX) $(LWIP_CXX_FLAGS) -MMD -MP -c $< -o $@

$(OUT)/lwip/adapter.o: $(LWIPPORT)/adapter.cpp $(LWIPPORT)/adapter.h $(LWIPPORT)/lwipopts.h $(LWIPPORT)/lwip.mk
	mkdir -p $(@D)
	$(CXX) $(LWIP_CXX_FLAGS) -MMD -MP -c $< -o $@

lwip-objects: $(LWIP_ADAPTER_OBJECTS)

-include $(LWIP_ADAPTER_OBJECTS:.o=.d)

# Explicit development-only TCP echo service. Never enabled by default.
ifeq ($(LWIP_TCP_TEST),1)
CXXFLAGS += -DYUANXIANGOS_LWIP_TCP_TEST=1
LWIP_ADAPTER_OBJECTS += $(OUT)/lwip/tcp_test.o

$(OUT)/lwip/tcp_test.o: $(LWIPPORT)/tcp_test.cpp $(LWIPPORT)/tcp_test.h $(LWIPPORT)/lwip.mk $(LWIPPORT)/lwipopts.h
	mkdir -p $(@D)
	$(CXX) $(LWIP_CXX_FLAGS) -MMD -MP -c $< -o $@

lwip-objects: $(OUT)/lwip/tcp_test.o
-include $(OUT)/lwip/tcp_test.d
endif

$(OUT)/lwip/socket_service.o: $(LWIPPORT)/socket_service.cpp $(LWIPPORT)/socket_service.h $(LWIPPORT)/lwip.mk $(LWIPPORT)/lwipopts.h
	mkdir -p $(@D)
	$(CXX) $(LWIP_CXX_FLAGS) -MMD -MP -c $< -o $@

-include $(OUT)/lwip/socket_service.d

# Dedicated asynchronous Ring 3 network integration probe.
ifeq ($(LWIP_USER_PROBE),1)
CXXFLAGS += -DYUANXIANGOS_LWIP_USER_PROBE=1
LWIP_ADAPTER_OBJECTS += $(OUT)/lwip/probe_runner.o $(OUT)/lwip/ssh_manager_fixture.o

$(OUT)/lwip/probe_runner.o: $(LWIPPORT)/probe_runner.cpp $(LWIPPORT)/probe_runner.h $(LWIPPORT)/lwip.mk
	mkdir -p $(@D)
	$(CXX) $(LWIP_CXX_FLAGS) -MMD -MP -c $< -o $@

-include $(OUT)/lwip/probe_runner.d
endif

# Separate authorized inbound TCP test image; never enabled by default.
ifeq ($(LWIP_SERVER_PROBE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_SERVER_PROBE requires LWIP_USER_PROBE=1)
endif
CXXFLAGS += -DYUANXIANGOS_LWIP_SERVER_PROBE=1
endif

# Dedicated cryptographic known-answer test image. No TCP listener.
ifeq ($(LWIP_CRYPTO_PROBE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_CRYPTO_PROBE requires LWIP_USER_PROBE=1)
endif
ifeq ($(LWIP_SERVER_PROBE),1)
$(error Crypto probe and server probe are mutually exclusive)
endif
ifeq ($(LWIP_TCP_TEST),1)
$(error Crypto probe must not enable TCP echo service)
endif
CXXFLAGS += -DYUANXIANGOS_CRYPTO_PROBE=1
endif

# Isolated SSH interoperability test, never enabled by default.
ifeq ($(LWIP_SSH_HANDSHAKE_PROBE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_SSH_HANDSHAKE_PROBE requires LWIP_USER_PROBE=1)
endif
ifneq ($(filter 1,$(LWIP_SERVER_PROBE) $(LWIP_CRYPTO_PROBE) $(LWIP_TCP_TEST)),)
$(error SSH handshake probe must run without other probes or listeners)
endif
CXXFLAGS += -DYUANXIANGOS_SSH_HANDSHAKE_PROBE=1
endif

# Isolated authenticated SSH command test; disabled in normal builds.
ifeq ($(LWIP_SSH_LOGIN_PROBE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_SSH_LOGIN_PROBE requires LWIP_USER_PROBE=1)
endif
ifneq ($(filter 1,$(LWIP_SERVER_PROBE) $(LWIP_CRYPTO_PROBE) $(LWIP_TCP_TEST) $(LWIP_SSH_HANDSHAKE_PROBE)),)
$(error SSH login probe must run without other probes or listeners)
endif
CXXFLAGS += -DYUANXIANGOS_SSH_LOGIN_PROBE=1
endif

# Isolated consecutive SSH session test.
ifeq ($(LWIP_SSH_MULTI_PROBE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_SSH_MULTI_PROBE requires LWIP_USER_PROBE=1)
endif
ifneq ($(filter 1,$(LWIP_SERVER_PROBE) $(LWIP_CRYPTO_PROBE) $(LWIP_TCP_TEST) $(LWIP_SSH_HANDSHAKE_PROBE) $(LWIP_SSH_LOGIN_PROBE)),)
$(error SSH multi-session probe must run without other probes or listeners)
endif
CXXFLAGS += -DYUANXIANGOS_SSH_MULTI_PROBE=1
endif

# Isolated SSH configuration syscall test. No network listener is authorized.
ifeq ($(LWIP_SSH_CONFIG_PROBE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_SSH_CONFIG_PROBE requires LWIP_USER_PROBE=1)
endif
ifneq ($(filter 1,$(LWIP_SERVER_PROBE) $(LWIP_CRYPTO_PROBE) $(LWIP_TCP_TEST) $(LWIP_SSH_HANDSHAKE_PROBE) $(LWIP_SSH_LOGIN_PROBE) $(LWIP_SSH_MULTI_PROBE)),)
$(error SSH configuration probe must run independently)
endif
CXXFLAGS += -DYUANXIANGOS_SSH_CONFIG_PROBE=1
endif

# Verify fail-closed startup without configuration or listener privileges.
ifeq ($(LWIP_SSH_UNPROVISIONED_PROBE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_SSH_UNPROVISIONED_PROBE requires LWIP_USER_PROBE=1)
endif
ifneq ($(filter 1,$(LWIP_SERVER_PROBE) $(LWIP_CRYPTO_PROBE) $(LWIP_TCP_TEST) $(LWIP_SSH_HANDSHAKE_PROBE) $(LWIP_SSH_LOGIN_PROBE) $(LWIP_SSH_MULTI_PROBE) $(LWIP_SSH_CONFIG_PROBE)),)
$(error Unprovisioned SSH probe must run independently)
endif
CXXFLAGS += -DYUANXIANGOS_SSH_UNPROVISIONED_PROBE=1
endif

# Disposable SSH service integration fixture. Never use for release builds.
ifeq ($(LWIP_SSH_SERVICE_FIXTURE),1)
ifneq ($(LWIP_USER_PROBE),1)
$(error LWIP_SSH_SERVICE_FIXTURE requires LWIP_USER_PROBE=1)
endif
ifneq ($(OUT),build/x86_64-lwip-ssh-service-fixture)
$(error SSH service fixture requires an isolated fixture output directory)
endif
ifneq ($(filter 1,$(LWIP_SERVER_PROBE) $(LWIP_CRYPTO_PROBE) $(LWIP_TCP_TEST) $(LWIP_SSH_HANDSHAKE_PROBE) $(LWIP_SSH_LOGIN_PROBE) $(LWIP_SSH_MULTI_PROBE) $(LWIP_SSH_CONFIG_PROBE) $(LWIP_SSH_UNPROVISIONED_PROBE)),)
$(error SSH service fixture must run independently)
endif
CXXFLAGS += -DYUANXIANGOS_SSH_SERVICE_FIXTURE=1 -Ibuild/ssh-service-fixture
endif

$(OUT)/lwip/ssh_service_manager.o: $(LWIPPORT)/ssh_service_manager.cpp $(LWIPPORT)/ssh_service_manager.h $(LWIPPORT)/lwip.mk
	mkdir -p $(OUT)/lwip
	$(CXX) $(CXXFLAGS) -fno-builtin -I$(LWIPPORT) -MMD -MP -c $< -o $@

$(OUT)/lwip/ssh_manager_fixture.o: $(LWIPPORT)/ssh_manager_fixture.cpp $(LWIPPORT)/ssh_manager_fixture.h $(LWIPPORT)/ssh_service_manager.h $(LWIPPORT)/lwip.mk
	mkdir -p $(OUT)/lwip
	$(CXX) $(CXXFLAGS) -fno-builtin -I$(LWIPPORT) -MMD -MP -c $< -o $@

-include $(OUT)/lwip/ssh_manager_fixture.d

# Independent Ring3 HTTP service lifecycle adapter. Listener remains boot-policy gated.
LWIP_ADAPTER_OBJECTS += $(OUT)/lwip/http_service_manager.o

$(OUT)/lwip/http_service_manager.o: $(LWIPPORT)/http_service_manager.cpp $(LWIPPORT)/http_service_manager.h $(LWIPPORT)/http_boot_policy.h $(LWIPPORT)/lwip.mk
	mkdir -p $(OUT)/lwip
	$(CXX) $(LWIP_CXX_FLAGS) -MMD -MP -c $< -o $@

lwip-objects: $(OUT)/lwip/http_service_manager.o
-include $(OUT)/lwip/http_service_manager.d
