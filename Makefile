.PHONY: build build-c3 build-c2 build-s2 sd sd-package clean release package

CHIP ?= esp32s3

build:
	cd packages/installer/esp32 && python3 tools/build_and_flash.py --keys prod.keys --chip $(CHIP)

build-c3:
	cd packages/installer/esp32 && python3 tools/build_and_flash.py --keys prod.keys --chip esp32c3

build-c2:
	cd packages/installer/esp32 && python3 tools/build_and_flash.py --keys prod.keys --chip esp32c2

build-s2:
	cd packages/installer/esp32 && python3 tools/build_and_flash.py --keys prod.keys --chip esp32s2

sd:
	python3 packages/sdcard/stage.py

sd-package: sd
	python3 packages/sdcard/tools/make_package.py

package: build
	cd packages/installer/esp32 && python3 tools/make_package.py --chip $(CHIP)

clean:
	rm -rf packages/installer/esp32/build packages/installer/esp32/build-*
	rm -rf packages/installer/esp32/blobs
	rm -rf packages/sdcard/contents

# Firmware/SD checksums only. The GitHub release also needs the NRO and the
# two user-facing zips.
release: build package sd-package
	cd packages/installer/esp32 && shasum -a 256 blobs/*.bin build/esp32-ldn-civ7.bin > SHA256SUMS
	@echo "ESP32 package: dist/Civ-Autoloader-esp32-*.zip"
	@echo "SD package:    dist/civ-autoloader-sd-*.zip"
