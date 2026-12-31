# make && sudo make install, or packaging/build-rpm.sh for an RPM.
# Needs: blood, a C compiler, and the development files of pam, libxcrypt and systemd.
BLOOD ?= blood
CC ?= cc
PREFIX ?= /usr
LIBDIR ?= $(PREFIX)/lib64
PAMDIR ?= $(LIBDIR)/security
UNITDIR ?= $(PREFIX)/lib/systemd/system
HARDEN = -std=c11 -O2 -g -Wall -Wextra -Werror -D_FORTIFY_SOURCE=3 -fstack-protector-strong -fPIC

all: build/kindred build/confirm build/unlock build/pam_kindred.so build/set-pin

# The installed program is built from a copy without the tests and development tools.
DEV = main.blood dev_tools.blood package.blood $(wildcard *_tests.blood)
build/kindred: $(wildcard *.blood) $(wildcard csrc/*) packaging/main.blood.in
	(cd models && grep kndm SHA256SUMS | sha256sum -c --quiet)
	rm -rf build/src && mkdir -p build/src
	cp $(filter-out $(DEV),$(wildcard *.blood)) package.blood build/src
	cp packaging/main.blood.in build/src/main.blood
	cp -r csrc vendor build/src
	cd build/src && $(BLOOD) build --release -o kindred
	cp build/src/kindred $@

build/unlock: pam/unlock.c pam/unlock.h pam/pin.c pam/pin.h csrc/client.c csrc/client.h csrc/session.c csrc/session.h
	mkdir -p build
	$(CC) $(HARDEN) $(CFLAGS) -pie -Wl,-z,relro,-z,now -o $@ pam/unlock.c pam/pin.c csrc/client.c csrc/session.c -Lvendor/lib -lsystemd -lcrypt

build/confirm: pam/confirm.c
	mkdir -p build
	$(CC) $(HARDEN) $(CFLAGS) -pie -Wl,-z,relro,-z,now -o $@ pam/confirm.c -lpam -lpam_misc

build/pam_kindred.so: pam/pam_kindred.c pam/unlock.h pam/pin.c pam/pin.h csrc/client.c csrc/client.h
	mkdir -p build
	$(CC) $(HARDEN) $(CFLAGS) -shared -Wl,-z,relro,-z,now -Wl,-z,defs \
	    -Wl,--version-script=pam/exports.map -o $@ pam/pam_kindred.c pam/pin.c csrc/client.c -lpam -lcrypt

build/set-pin: pam/set_pin.c pam/pin.c pam/pin.h
	mkdir -p build
	$(CC) $(HARDEN) $(CFLAGS) -pie -Wl,-z,relro,-z,now -o $@ pam/set_pin.c pam/pin.c -lcrypt

install: all
	install -D -m 755 build/kindred $(DESTDIR)$(PREFIX)/bin/kindred
	install -D -m 755 build/set-pin $(DESTDIR)$(PREFIX)/libexec/kindred/set-pin
	install -D -m 755 build/confirm $(DESTDIR)$(PREFIX)/libexec/kindred/confirm
	install -D -m 755 build/unlock $(DESTDIR)$(PREFIX)/libexec/kindred/unlock
	install -D -m 644 packaging/kindred-manage.pam $(DESTDIR)$(PREFIX)/lib/pam.d/kindred-manage
	install -D -m 755 build/pam_kindred.so $(DESTDIR)$(PAMDIR)/pam_kindred.so
	install -D -m 644 -t $(DESTDIR)$(PREFIX)/share/kindred models/yunet.kndm models/sface.kndm
	install -D -m 644 -t $(DESTDIR)$(PREFIX)/share/licenses/kindred LICENSE models/LICENSE.yunet models/LICENSE.sface
	install -D -m 644 -t $(DESTDIR)$(UNITDIR) packaging/kindred.socket packaging/kindred.service packaging/kindred-unlock.socket packaging/kindred-unlock@.service
	install -D -m 644 packaging/sysusers.conf $(DESTDIR)$(PREFIX)/lib/sysusers.d/kindred.conf
	install -D -m 644 packaging/tmpfiles.conf $(DESTDIR)$(PREFIX)/lib/tmpfiles.d/kindred.conf
	install -D -m 644 packaging/kindred.preset $(DESTDIR)$(PREFIX)/lib/systemd/system-preset/80-kindred.preset
	install -D -m 644 README.md $(DESTDIR)$(PREFIX)/share/doc/kindred/README.md
	install -D -m 644 docs/LOGIN.md $(DESTDIR)$(PREFIX)/share/doc/kindred/docs/LOGIN.md

clean:
	rm -rf build
.PHONY: all install clean
