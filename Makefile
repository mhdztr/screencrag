UNAME_S := $(shell uname -s)

all:
ifeq ($(UNAME_S),Darwin)
	$(MAKE) -C macos
else ifeq ($(UNAME_S),Linux)
	$(MAKE) -C linux
else
	@echo "On Windows, run: powershell -ExecutionPolicy Bypass -File .\build.ps1"
endif

clean:
	rm -f screencrag ScreenCrag.exe

install: all
	./scripts/install.sh

uninstall:
	./scripts/uninstall.sh

.PHONY: all clean install uninstall
