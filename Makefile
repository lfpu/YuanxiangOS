# YuanxiangOS supports native AMD64 only.
# BIOS and IA32 UEFI bootstrap support remains in the AMD64 build.
.DEFAULT_GOAL := all
include Makefile.x86_64

.PHONY: help clean
help:
	@echo 'YuanxiangOS AMD64 build targets: all, apps, inspect, iso, hybrid-iso'
	@echo 'Use OUT and TRUSTED_APPS_OUT for isolated kernel builds.'
	@echo 'Existing deployment images and private SSH identities are preserved.'

clean:
	@echo 'Automatic global cleanup is disabled to protect deployment artifacts.'
	@echo 'Remove only explicitly selected disposable build directories.'
	@false
