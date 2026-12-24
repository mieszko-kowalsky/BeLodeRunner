APP_NAME = BeLodeRunner
APP_TITLE = BeLodeRunner
VERSION = 1.33-1
ARCH := $(shell uname -m | sed 's/i[3-6]86/x86/')

PREFIX ?= /boot/system
BINDIR = apps
DATADIR = data/BeLodeRunner
DESKBARDIR = data/deskbar/menu/Applications
RUNTIME_ASSETS_DIR = $(PREFIX)/$(DATADIR)/assets

CC = gcc
CXX = g++
DEFS = -DASSETS_DIR=\"$(RUNTIME_ASSETS_DIR)\"
CFLAGS = -O2 -Wall $(DEFS)
CXXFLAGS = -O2 -Wall $(DEFS)
LDFLAGS = -lbe -ltracker -lgame -lmedia -ltranslation

C_OBJS = logic.o map.o
CXX_OBJS = haiku_main.o haiku_editor.o

PKG_STAGE = pkg_build
HPKG_FILE = $(APP_NAME)-$(VERSION)-$(ARCH).hpkg

all: $(APP_NAME)

$(APP_NAME): $(C_OBJS) $(CXX_OBJS)
	$(CXX) $(C_OBJS) $(CXX_OBJS) -o $(APP_NAME) $(LDFLAGS)
	if [ -f $(APP_NAME).rdef ]; then \
		rc -o $(APP_NAME).rsrc $(APP_NAME).rdef && \
		xres -o $(APP_NAME) $(APP_NAME).rsrc; \
	fi
	mimeset -f $(APP_NAME)

%.o: %.c game.h
	$(CC) $(CFLAGS) -c $< -o $@

haiku_main.o: haiku_main.cpp game.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

haiku_editor.o: haiku_editor.cpp game.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

install: all
	install -Dm755 $(APP_NAME) $(DESTDIR)/$(BINDIR)/$(APP_NAME)
	if [ -f $(APP_NAME).rsrc ]; then \
		resattr -o $(DESTDIR)/$(BINDIR)/$(APP_NAME) $(APP_NAME).rsrc; \
	fi
	mimeset -f $(DESTDIR)/$(BINDIR)/$(APP_NAME)
	mkdir -p $(DESTDIR)/$(DATADIR)
	cp -r assets $(DESTDIR)/$(DATADIR)/
	mkdir -p $(DESTDIR)/$(DESKBARDIR)
	ln -sf ../../../../$(BINDIR)/$(APP_NAME) "$(DESTDIR)/$(DESKBARDIR)/$(APP_TITLE)"

package: all
	rm -rf $(PKG_STAGE)
	$(MAKE) install DESTDIR=$(PKG_STAGE)
	@echo 'name beloderunner' > $(PKG_STAGE)/.PackageInfo
	@echo 'version $(VERSION)' >> $(PKG_STAGE)/.PackageInfo
	@echo 'architecture $(ARCH)' >> $(PKG_STAGE)/.PackageInfo
	@echo 'summary "BeLodeRunner 1.33 - native Haiku BeAPI port"' >> $(PKG_STAGE)/.PackageInfo
	@echo 'description "Native Haiku BeAPI port of BeLodeRunner 1.33 with built-in Level Editor and Classic/Modern guard AI."' >> $(PKG_STAGE)/.PackageInfo
	@echo 'packager "Mieszko Kowalsky <mieszko.kowalsky@gmail.com>"' >> $(PKG_STAGE)/.PackageInfo
	@echo 'vendor "Haiku User"' >> $(PKG_STAGE)/.PackageInfo
	@echo 'licenses {' >> $(PKG_STAGE)/.PackageInfo
	@echo '	"MIT"' >> $(PKG_STAGE)/.PackageInfo
	@echo '}' >> $(PKG_STAGE)/.PackageInfo
	@echo 'copyrights {' >> $(PKG_STAGE)/.PackageInfo
	@echo '	"1990 S.A.Dolenko & A.A.Devyatov"' >> $(PKG_STAGE)/.PackageInfo
	@echo '	"1999 Max Alekseyev"' >> $(PKG_STAGE)/.PackageInfo
	@echo '}' >> $(PKG_STAGE)/.PackageInfo
	@echo 'provides {' >> $(PKG_STAGE)/.PackageInfo
	@echo '	beloderunner = $(VERSION)' >> $(PKG_STAGE)/.PackageInfo
	@echo '	app:$(APP_NAME) = $(VERSION)' >> $(PKG_STAGE)/.PackageInfo
	@echo '}' >> $(PKG_STAGE)/.PackageInfo
	@echo 'requires {' >> $(PKG_STAGE)/.PackageInfo
	@echo '	haiku' >> $(PKG_STAGE)/.PackageInfo
	@echo '}' >> $(PKG_STAGE)/.PackageInfo
	package create -C $(PKG_STAGE) $(HPKG_FILE)
	rm -rf $(PKG_STAGE)
	@echo "Utworzono paczke: $(HPKG_FILE)"

uninstall:
	rm -f $(DESTDIR)/$(PREFIX)/$(BINDIR)/$(APP_NAME)
	rm -rf $(DESTDIR)/$(PREFIX)/$(DATADIR)
	rm -f "$(DESTDIR)/$(PREFIX)/$(DESKBARDIR)/$(APP_TITLE)"

clean:
	rm -f $(C_OBJS) $(CXX_OBJS) $(APP_NAME) $(APP_NAME).rsrc $(HPKG_FILE)
	rm -rf $(PKG_STAGE)

.PHONY: all install uninstall package clean
