# dbfob firmware for the CH32L103 (rev B stick, hardware/b1). See ../README.md.
# Port of rev A's firmware (../dbfob.c): the spot check, the dosimeter and its log (in the NFC tag;
# printed at power-on, decoded by ../tools/tag_log.py).
#   make         - compile (the DSP is ../src/dsp.c, shared with rev A and its host tests)
#   make flash   - flash (CELL OUT). If the board is asleep, hold its button down: it then stays awake for
#                  up to 5 s, and the programmer can only attach in that time. After power-on it is 3 s.
#   make flash PRINTF=debug && make monitor
#                - readings as printf over the debug wires, shown through the programmer. This build
#                  never enters Standby (it would end the monitor): bench only, not for current
#                  measurements. Without PRINTF=debug the readings go to USART1 TX (PA9, J1 pad 6),
#                  115200 8N1, and the board sleeps between events.
#   make CPHA=1  - sample the mic's data on the clock's falling edge instead (bring-up comparison)
#   make DOSE_PERIOD=10 - dosimeter sample every 10 s instead of 60 (bench)
#   make URLTEST=700 - at power-on, write a URL with 700 characters after '#' to the tag (bench: does a
#                  phone open it?). It overwrites the log; the next dosimeter run restores the short URL.
all : build

TARGET := dbfob_b1
TARGET_MCU := CH32L103
TARGET_MCU_PACKAGE := CH32L103F8U6
ADDITIONAL_C_FILES := ../src/dsp.c
EXTRA_CFLAGS := -I../src
ifeq ($(CPHA),1)
EXTRA_CFLAGS += -DMIC_CPHA=1
endif
ifneq ($(DOSE_PERIOD),)
EXTRA_CFLAGS += -DDOSE_PERIOD_S=$(DOSE_PERIOD)
endif
ifneq ($(URLTEST),)
EXTRA_CFLAGS += -DURL_TEST=$(URLTEST)
endif
ifeq ($(PRINTF),debug)
EXTRA_CFLAGS += -DDBFOB_DEBUG_PRINTF
endif

# Rebuild when the options change: a stamp file named after them. No `make clean` needed.
FLAGS_STAMP := .flags-printf_$(PRINTF)-cpha_$(CPHA)-dose_$(DOSE_PERIOD)-url_$(URLTEST)
EXTRA_ELF_DEPENDENCIES := $(FLAGS_STAMP)
ifneq ($(PRINT),)
$(error PRINT=$(PRINT): the option is spelled PRINTF)
endif

include ../ch32fun/ch32fun/ch32fun.mk

build : $(TARGET).bin
$(FLAGS_STAMP) :
	@rm -f .flags-*
	@touch $@

flash : cv_flash
clean : cv_clean
