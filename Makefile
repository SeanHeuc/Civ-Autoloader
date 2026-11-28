.PHONY: build sd clean release package

build:
	cd packages/firmware/esp32 && python3 tools/build_and_flash.py --keys prod.keys

sd:
	python3 packages/sdcard/stage.py

package: build
	cd packages/firmware/esp32 && python3 tools/make_package.py

clean:
	rm -rf packages/firmware/esp32/build
	rm -rf packages/firmware/esp32/blobs
	rm -rf packages/sdcard/contents

# Firmware/SD checksums only. The GitHub release also needs the NRO and the
# two user-facing zips.
release: build sd package
	cd packages/firmware/esp32 && shasum -a 256 blobs/*.bin build/esp32-ldn-civ7.bin > SHA256SUMS
	@echo "ESP32 package: dist/civ-autoloader-esp32-*.zip"
