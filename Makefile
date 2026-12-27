ifeq ($(OS),Windows_NT)

OUT = bin/RhinoGPS

# everything install.bat needs ends up in one folder
all: rhinogpsd.exe
	msbuild gnss/gnssUmdf.sln -p:Configuration=Release -p:Platform=x64 -p:SignMode=Off
	powershell -Command "mkdir -Force $(OUT)/driver | Out-Null; Copy-Item -Recurse -Force RhinoGPS.bat, RhinoGPS.ps1, rhinogpsd.exe, blocklist.txt, extension, windows/*.bat, windows/*.ps1, windows/*.json, windows/*.ico $(OUT); Copy-Item gnss/gnssUmdf/bin/x64/Release/gnssUmdf/* $(OUT)/driver"

rhinogpsd.exe: windows/rhinogpsd.c gps.c browser.c gps.h
	gcc -O2 -Wall -s -static windows/rhinogpsd.c gps.c browser.c -o $@ -lws2_32 -lsetupapi -lcfgmgr32 -lnewdev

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

rhinogps: linux/rhinogps.c linux/settings.c gps.c linux/rhinogps.h gps.h
	$(CC) $(CFLAGS) -Wall linux/rhinogps.c linux/settings.c gps.c -o $@ $(shell pkg-config --cflags --libs gtk+-3.0) -lm

rhinogpsd: linux/rhinogpsd.c linux/settings.c gps.c browser.c linux/rhinogps.h gps.h
	$(CC) $(CFLAGS) -Wall -DDATADIR='"$(DATADIR)"' -DPANEL='"$(PREFIX)/bin/rhinogps"' linux/rhinogpsd.c linux/settings.c gps.c browser.c -o $@ -lm

install:
	install -Dm755 rhinogps $(DEST)/bin/rhinogps
	install -Dm755 rhinogpsd $(DEST)/sbin/rhinogpsd
	install -Dm644 linux/rhinogps.desktop $(DEST)/share/applications/rhinogps.desktop
	install -Dm644 extension/icon.png $(DEST)/share/icons/hicolor/128x128/apps/rhinogps.png
	install -Dm644 -t $(DESTDIR)$(DATADIR) blocklist.txt rhinogps.crx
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
	chromium --headless --user-data-dir=/tmp/rhinogps-crx --pack-extension=$(CURDIR)/extension --pack-extension-key=$(abspath $(KEY))
	mv extension.crx rhinogps.crx
	chmod 644 rhinogps.crx

.PHONY: all install uninstall crx

endif
