IMAGE ?= stm32-build

ifeq ($(OS),Windows_NT)
	WORKSPACE_DIR := $(CURDIR)
	DOCKER_USER   :=
else
	WORKSPACE_DIR := $(shell pwd)
	DOCKER_USER   := --user $(shell id -u):$(shell id -g)
endif

.PHONY: docker-image build build-local test coverage check-deps clean size flash monitor help

help:
	@echo "Available targets:"
	@echo "  make docker-image  - Build reproducible Docker toolchain image ($(IMAGE))"
	@echo "  make build         - Compile STM32 firmware inside Docker container"
	@echo "  make test          - Run host unit tests (Unity) inside Docker container"
	@echo "  make coverage      - Run host unit tests with gcov coverage report"
	@echo "  make check-deps    - Verify layered architecture dependency rules"
	@echo "  make size          - Print Flash/RAM memory usage of built ELF"
	@echo "  make flash         - Instructions / check ELF for Wokwi simulator"
	@echo "  make monitor       - Instructions for Wokwi UART Serial Monitor"
	@echo "  make clean         - Remove firmware and test build artifacts"

docker-image:
	docker build -t $(IMAGE) docker/

check-deps:
	python3 tools/check_deps.py

build:
	docker run --rm -v "$(WORKSPACE_DIR):/workspace" -w /workspace \
		$(DOCKER_USER) $(IMAGE) \
		sh -c "python3 tools/check_deps.py && make -C firmware all"

build-local:
	python3 tools/check_deps.py
	$(MAKE) -C firmware all

test:
	docker run --rm -v "$(WORKSPACE_DIR):/workspace" -w /workspace \
		$(DOCKER_USER) $(IMAGE) \
		make -C tests test

coverage:
	docker run --rm -v "$(WORKSPACE_DIR):/workspace" -w /workspace \
		$(DOCKER_USER) $(IMAGE) \
		make -C tests coverage

size:
	docker run --rm -v "$(WORKSPACE_DIR):/workspace" -w /workspace \
		$(DOCKER_USER) $(IMAGE) \
		arm-none-eabi-size firmware/build/firmware.elf

clean:
	docker run --rm -v "$(WORKSPACE_DIR):/workspace" -w /workspace \
		$(DOCKER_USER) $(IMAGE) \
		sh -c "make -C firmware clean && make -C tests clean"

flash:
	@test -f firmware/build/firmware.elf || (echo "Run 'make build' first." && exit 1)
	@echo "Firmware ELF ready: firmware/build/firmware.elf"
	@echo "Forma B (Wokwi): Open VS Code, press F1 -> 'Wokwi: Start Simulator' (uses wokwi.toml)."

monitor:
	@echo "Forma B (Wokwi): UART1 (PA9/PA10, 115200 8N1) is connected to Wokwi Serial Monitor in diagram.json."
