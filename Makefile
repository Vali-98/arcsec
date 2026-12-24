.PHONY: all client host dist test host-run host-pattern run clean
all: client
client host dist test host-run host-pattern run clean:
	powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 $@
