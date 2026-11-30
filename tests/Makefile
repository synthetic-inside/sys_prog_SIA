CC        := gcc
BUILD_DIR := build
TARGET    := $(BUILD_DIR)/run_tests

INCLUDES := \
	-Iunity/src \
	-Ifakes \
	-I../firmware/Platform/Inc \
	-I../firmware/Devices/Inc \
	-I../firmware/App/Inc

DUT_SRCS := \
	../firmware/Devices/Src/mpu6050.c \
	../firmware/Devices/Src/ssd1306.c \
	../firmware/Devices/Src/sd_spi.c \
	../firmware/Devices/Src/servo.c \
	../firmware/Devices/Src/light_sensor.c \
	../firmware/App/Src/crc32.c \
	../firmware/App/Src/incident_logic.c \
	../firmware/App/Src/journal.c \
	../firmware/App/Src/self_test.c

TEST_SRCS := \
	unity/src/unity.c \
	fakes/fake_bus.c \
	test_all.c

CFLAGS  := -std=c11 -Wall -Wextra -Werror -g -O0 $(INCLUDES) --coverage
LDFLAGS := --coverage -lm

.PHONY: all test coverage clean

all: test

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(TARGET): $(DUT_SRCS) $(TEST_SRCS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(DUT_SRCS) $(TEST_SRCS) $(LDFLAGS) -o $@

test: $(TARGET)
	./$(TARGET)

coverage: test
	gcov -b $(addprefix $(BUILD_DIR)/run_tests-,$(notdir $(DUT_SRCS:.c=.gcno))) | grep -E "File|Lines executed|Branches executed" || true

clean:
	rm -rf $(BUILD_DIR) *.gcov
