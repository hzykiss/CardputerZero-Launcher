# Top-level convenience targets for the CardputerZero AppStore package.

.PHONY: all package deb check host device shots switch-shots version clean

all: package

package: deb

deb:
	./packaging/build-deb.sh

check: deb
	python3 packaging/check-package.py

host:
	$(MAKE) -C launcher host

device:
	$(MAKE) -C launcher device

shots:
	$(MAKE) -C launcher shots

switch-shots:
	$(MAKE) -C launcher switch-shots

version:
	@$(MAKE) -s --no-print-directory -C launcher version

clean:
	rm -rf dist launcher/build
