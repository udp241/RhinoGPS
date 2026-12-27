ifeq ($(OS),Windows_NT)

all:
	msbuild gnss/gnssUmdf.sln /p:Configuration=Release /p:Platform=x64

else

PREFIX ?= /usr/local
GROUP ?= sudo
KEY ?= linux/extension.pem
CFLAGS ?= -O2
DEST = $(DESTDIR)$(PREFIX)
DATADIR = $(PREFIX)/share/rhinogps
HOST = $(DESTDIR)/etc/chromium/native-messaging-hosts/com.udp241.rhinogps.json
BROWSERS = /usr/lib/chromium /opt/brave.com/brave
FIREFOX = /etc/firefox-esr /etc/firefox
UNIT = $(DESTDIR)/etc/systemd/system/rhinogps.service
EXTENSION_ID = nogobbnppemobaihkgoapjahfjpdiehi

all: rhinogps rhinogpsd

rhinogps: linux/rhinogps.c linux/settings.c linux/rhinogps.h
	$(CC) $(CFLAGS) -Wall linux/rhinogps.c linux/settings.c -o $@ $(shell pkg-config --cflags --libs gtk+-3.0) -lm

rhinogpsd: linux/rhinogpsd.c linux/settings.c linux/rhinogps.h
	$(CC) $(CFLAGS) -Wall -DDATADIR='"$(DATADIR)"' -DPANEL='"$(PREFIX)/bin/rhinogps"' linux/rhinogpsd.c linux/settings.c -o $@ -lm

install:
	install -Dm755 rhinogps $(DEST)/bin/rhinogps
	install -Dm755 rhinogpsd $(DEST)/sbin/rhinogpsd
	install -Dm644 linux/rhinogps.desktop $(DEST)/share/applications/rhinogps.desktop
	install -Dm644 linux/extension/icon.png $(DEST)/share/icons/hicolor/128x128/apps/rhinogps.png
	install -Dm644 -t $(DESTDIR)$(DATADIR) linux/blocklist.txt linux/rhinogps.crx
	install -d $(dir $(HOST)) $(dir $(UNIT))
	sed 's|/usr/local|$(PREFIX)|' linux/browser-host.json > $(HOST)
	sed 's|/usr/local|$(PREFIX)|' linux/rhinogps.service > $(UNIT)
	for dir in $(BROWSERS); do \
		[ -d $$dir ] || continue; \
		install -d $(DESTDIR)$$dir/extensions; \
		sed 's|/usr/local|$(PREFIX)|' linux/browser-extension.json > $(DESTDIR)$$dir/extensions/$(EXTENSION_ID).json; \
	done
	for dir in $(FIREFOX); do \
		[ ! -d $$dir ] || install -Dm644 linux/firefox.js $(DESTDIR)$$dir/rhinogps.js; \
	done
	[ -f $(DESTDIR)/etc/rhinogps.conf ] || install -m664 -g $(GROUP) linux/rhinogps.conf $(DESTDIR)/etc/rhinogps.conf
ifeq ($(DESTDIR),)
	systemctl daemon-reload
	systemctl enable rhinogps.service
	systemctl restart rhinogps.service
endif

uninstall:
	-systemctl disable --now rhinogps.service
	-$(PREFIX)/sbin/rhinogpsd --undo
	rm -f $(DEST)/bin/rhinogps $(DEST)/sbin/rhinogpsd $(DEST)/share/applications/rhinogps.desktop \
		$(DEST)/share/icons/hicolor/128x128/apps/rhinogps.png $(HOST) $(UNIT) \
		$(patsubst %,$(DESTDIR)%/extensions/$(EXTENSION_ID).json,$(BROWSERS)) \
		$(patsubst %,$(DESTDIR)%/rhinogps.js,$(FIREFOX)) $(DESTDIR)/etc/rhinogps.conf
	rm -rf $(DESTDIR)$(DATADIR) $(DESTDIR)/run/rhinogps
	systemctl daemon-reload

# the key belongs to the "key" in manifest.json, a new one means a new extension id
crx:
	chromium --headless --user-data-dir=/tmp/rhinogps-crx --pack-extension=$(CURDIR)/linux/extension --pack-extension-key=$(abspath $(KEY))
	mv linux/extension.crx linux/rhinogps.crx
	chmod 644 linux/rhinogps.crx

.PHONY: all install uninstall crx

endif
