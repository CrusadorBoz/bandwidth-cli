CC      = gcc
CFLAGS  = -O2 -Wall -Wextra -std=c11
LDLIBS  = -lcurl -lm
PREFIX  = /usr/local

bandwidth: bandwidth.c
	$(CC) $(CFLAGS) -o $@ bandwidth.c $(LDLIBS)

# Build + install on macOS. macOS ships libcurl and aliases gcc->clang, so the
# same flags work; just install the freshly built native binary onto PATH.
install-mac: bandwidth
	install -d $(PREFIX)/bin
	install -m 755 bandwidth $(PREFIX)/bin/bandwidth
	@echo "installed -> $(PREFIX)/bin/bandwidth"

uninstall-mac:
	rm -f $(PREFIX)/bin/bandwidth

clean:
	rm -f bandwidth

.PHONY: clean install-mac uninstall-mac
