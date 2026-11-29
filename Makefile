.PHONY: build sd sd-package linux-package clean release package

build:
	cd packages/firmware/esp32 && python3 tools/build_and_flash.py --keys prod.keys

sd:
	python3 packages/sdcard/stage.py

sd-package: sd
	python3 packages/sdcard/tools/make_package.py

linux-package:
	python3 packages/transport/linux/tools/make_package.py

package: build
	cd packages/firmware/esp32 && python3 tools/make_package.py

clean:
	rm -rf packages/firmware/esp32/build
	rm -rf packages/firmware/esp32/blobs
	rm -rf packages/sdcard/contents

# Firmware/SD checksums only. The GitHub release also needs the NRO and the
# two user-facing zips.
release: build package sd-package linux-package
	cd packages/firmware/esp32 && shasum -a 256 blobs/*.bin build/esp32-ldn-civ7.bin > SHA256SUMS
	@echo "ESP32 package: dist/civ-autoloader-esp32-*.zip"
	@echo "SD package:    dist/civ-autoloader-sd-*.zip"
	@echo "Linux package: dist/civ-autoloader-linux-*.tar.gz"
