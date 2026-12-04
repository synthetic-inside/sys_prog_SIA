TARGET    := firmware
BUILD_DIR := build
OPT       ?= -Os
DEBUG     ?= 1

PREFIX := arm-none-eabi-
CC     := $(PREFIX)gcc
AS     := $(PREFIX)gcc -x assembler-with-cpp
CP     := $(PREFIX)objcopy
SZ     := $(PREFIX)size

MCU := -mcpu=cortex-m3 -mthumb

GIT_REV := $(shell git rev-parse --short HEAD 2>/dev/null || echo unknown)

C_DEFS := \
	-DUSE_HAL_DRIVER \
	-DSTM32F103xB \
	-DGIT_REV=\"$(GIT_REV)\"

HAL_DIR    := Drivers/STM32F1xx_HAL_Driver
CMSIS_DEV  := Drivers/CMSIS/Device/ST/STM32F1xx
CMSIS_CORE := Drivers/CMSIS/Core
RTOS_DIR   := Middlewares/FreeRTOS
QPC_DIR    := Middlewares/qpc

C_INCLUDES := \
	-ICore/Inc \
	-IPlatform/Inc \
	-IDevices/Inc \
	-IApp/Inc \
	-IApp/qp \
	-I$(QPC_DIR)/include \
	-I$(QPC_DIR)/ports/freertos \
	-I$(RTOS_DIR)/include \
	-I$(RTOS_DIR)/portable/GCC/ARM_CM0 \
	-I$(HAL_DIR)/Inc \
	-I$(HAL_DIR)/Inc/Legacy \
	-I$(CMSIS_DEV)/Include \
	-I$(CMSIS_CORE)/Include

USER_SOURCES := \
	Core/Src/main.c \
	Core/Src/stm32f1xx_it.c \
	Core/Src/stm32f1xx_hal_msp.c \
	Core/Src/stm32f1xx_hal_timebase_tim.c \
	Core/Src/syscalls.c \
	Core/Src/sysmem.c \
	Platform/Src/platform_board.c \
	Platform/Src/perf.c \
	Devices/Src/mpu6050.c \
	Devices/Src/ssd1306.c \
	Devices/Src/sd_spi.c \
	Devices/Src/servo.c \
	Devices/Src/light_sensor.c \
	App/Src/crc32.c \
	App/Src/incident_logic.c \
	App/Src/journal.c \
	App/Src/self_test.c \
	App/qp/ao_bus.c \
	App/qp/ao_sensor.c \
	App/qp/ao_controller.c \
	App/qp/ao_console.c \
	App/qp/ao_logger.c \
	App/qp/ao_display.c \
	App/qp/bsp.c

# Note: qf_actq.c is intentionally excluded because FreeRTOS queues implement AO queues (LR5 sec. 7.5)
QP_QF_SRCS := \
	qep_hsm.c qep_msm.c qf_act.c qf_defer.c qf_dyn.c \
	qf_mem.c qf_ps.c qf_qact.c qf_qeq.c qf_qmact.c qf_time.c

VENDOR_SOURCES := \
	$(CMSIS_DEV)/Source/Templates/system_stm32f1xx.c \
	$(RTOS_DIR)/tasks.c \
	$(RTOS_DIR)/queue.c \
	$(RTOS_DIR)/list.c \
	$(RTOS_DIR)/portable/GCC/ARM_CM0/port.c \
	$(RTOS_DIR)/portable/GCC/ARM_CM0/portasm.c \
	$(RTOS_DIR)/portable/MemMang/heap_4.c \
	$(addprefix $(QPC_DIR)/src/qf/,$(QP_QF_SRCS)) \
	$(QPC_DIR)/ports/freertos/qf_port.c \
	$(HAL_DIR)/Src/stm32f1xx_hal.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_adc.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_adc_ex.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_cortex.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_crc.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_dma.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_exti.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_flash.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_flash_ex.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_gpio.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_gpio_ex.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_i2c.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_pwr.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_rcc.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_rcc_ex.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_spi.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_tim.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_tim_ex.c \
	$(HAL_DIR)/Src/stm32f1xx_hal_uart.c

ASM_SOURCES := \
	$(CMSIS_DEV)/Source/Templates/gcc/startup_stm32f103xb.s

COMMON_CFLAGS := $(MCU) $(C_DEFS) $(C_INCLUDES) $(OPT) -std=c11 \
	-fdata-sections -ffunction-sections

ifeq ($(DEBUG), 1)
COMMON_CFLAGS += -g -gdwarf-2
endif

USER_CFLAGS   := $(COMMON_CFLAGS) -Wall -Wextra -Werror -Wshadow -fstack-usage -Wstack-usage=512
VENDOR_CFLAGS := $(COMMON_CFLAGS) -Wall -Wno-unused-parameter -DSysTick_Handler=vPortUnusedSysTickHandler

ASFLAGS := $(MCU) $(OPT) -fdata-sections -ffunction-sections

LDSCRIPT := STM32F103C8Tx_FLASH.ld
LIBS     := -lc -lm -lnosys
LDFLAGS  := $(MCU) --specs=nano.specs -T$(LDSCRIPT) $(LIBS) \
	-Wl,--wrap=vStartFirstTask \
	-Wl,--wrap=vPortYield \
	-Wl,--wrap=vPortEnterCritical \
	-Wl,--wrap=vPortExitCritical \
	-Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref \
	-Wl,--gc-sections \
	-Wl,--print-memory-usage

USER_OBJS   := $(addprefix $(BUILD_DIR)/user/,$(notdir $(USER_SOURCES:.c=.o)))
VENDOR_OBJS := $(addprefix $(BUILD_DIR)/vendor/,$(notdir $(VENDOR_SOURCES:.c=.o)))
ASM_OBJS    := $(addprefix $(BUILD_DIR)/asm/,$(notdir $(ASM_SOURCES:.s=.o)))

vpath %.c $(sort $(dir $(USER_SOURCES)))
vpath %.c $(sort $(dir $(VENDOR_SOURCES)))
vpath %.s $(sort $(dir $(ASM_SOURCES)))

.PHONY: all clean

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin

$(BUILD_DIR)/user/%.o: %.c Makefile | $(BUILD_DIR)/user
	$(CC) -c $(USER_CFLAGS) -MMD -MP -MF"$(@:.o=.d)" $< -o $@

$(BUILD_DIR)/vendor/%.o: %.c Makefile | $(BUILD_DIR)/vendor
	$(CC) -c $(VENDOR_CFLAGS) -MMD -MP -MF"$(@:.o=.d)" $< -o $@

$(BUILD_DIR)/asm/%.o: %.s Makefile | $(BUILD_DIR)/asm
	$(AS) -c $(ASFLAGS) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(USER_OBJS) $(VENDOR_OBJS) $(ASM_OBJS) $(LDSCRIPT)
	$(CC) $(USER_OBJS) $(VENDOR_OBJS) $(ASM_OBJS) $(LDFLAGS) -o $@
	$(SZ) $@

$(BUILD_DIR)/%.hex: $(BUILD_DIR)/%.elf
	$(CP) -O ihex $< $@

$(BUILD_DIR)/%.bin: $(BUILD_DIR)/%.elf
	$(CP) -O binary -S $< $@

$(BUILD_DIR)/user $(BUILD_DIR)/vendor $(BUILD_DIR)/asm:
	mkdir -p $@

clean:
	rm -rf $(BUILD_DIR)

-include $(wildcard $(BUILD_DIR)/user/*.d)
-include $(wildcard $(BUILD_DIR)/vendor/*.d)
