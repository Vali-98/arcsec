BUNDLE_RUNTIME ?= false
.PHONY: all client host dist test test-integration test-ui host-run host-pattern run clean
all: client
client host dist test test-integration test-ui host-run host-pattern run clean:
	powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 $@ $(BUNDLE_RUNTIME)
