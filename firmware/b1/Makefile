# dbfob firmware for the CH32L103 (rev B stick, hardware/b1). See ../README.md.
# Port of rev A's firmware (../dbfob.c): the spot check, the dosimeter and its log (in the NFC tag,
# as the address a phone opens; printed at power-on, decoded by ../tools/tag_url.py).
#   make         - compile (the DSP is ../src/dsp.c, shared with rev A and its host tests)
#   make flash   - flash (CELL OUT). If the board is asleep, hold its button down: it then stays awake for
#                  up to 5 s, and the programmer can only attach in that time. After power-on it is 3 s.
#   make flash PRINTF=debug && make monitor
#                - readings as printf over the debug wires, shown through the programmer. This build
#                  never enters Standby (it would end the monitor): bench only, not for current
#                  measurements. Without PRINTF=debug the readings go to USART1 TX (PA9, J1 pad 6),
#                  115200 8N1, and the board sleeps between events.
#   make flash ULTRA=1 PRINTF=debug && make monitor | tee ultra.log
#                - raw mic bits at 4.5 MHz (core briefly at 72 MHz) and 3 MHz, at power-on and on each double click (instead of the
#                  spot check), for ../tools/ultra_spectrum.py: is there anything above 20 kHz to see?
#   make CPHA=1  - sample the mic's data on the clock's falling edge instead (bring-up comparison)
#   make RATTLE=1 - with the key-rattle filter in the dosimeter (../src/rattle.c, off by default)
#   make DOSE_PERIOD=10 - dosimeter period of 10 s instead of 60 (bench)
#   make MARK=1 - a single click during a run marks a step of a test: one green blink, and that
#                 period is logged as invalid, a separator in the tag (and the click's noise is out)
#   make flash FEAT=1 PRINTF=debug && make monitor | tee keys.log
#                - a double click streams 30 s of feature frames (level, high band, clipping per
#                  2.7 ms) instead of the spot check, for ../tools/feat.py: tuning a key-rattle filter
#   make flash PCM=1 - audio (the DSP's x after the A-weighting's high-pass sections, 3 bytes a sample) over USART1 TX at 1.5 Mbaud by DMA,
#                  at power-on and on each double click, until a press, for ../tools/pcm.py: a
#                  key-rattle filter designed on recordings through the fob. Implies PRINTF=debug.
#                  PCM_BYTES=2 (x / 8), PCM_BAUD=n.
#   make flash CLOCK=1 - bench: set the fob's clock to the build's time at power-on, if it is not set
#                  (a phone's Set clock without the phone; docs/nfc-config.md)
#   make flash RUN=1 - bench: start a dosimeter run at power-on, as a long press would (the programmer
#                      can then test a run with nobody at the button)
#   make flash CONT=1 - bench test of the measurement's current: runs its phases at power-on and stays
#                       awake (no Standby), so the programmer can reflash it; double click runs cont_test
#   make flash DEMO=1 - at power-on, write an example night to the tag (demo_run.h), to show the phone
#                  side. The next dosimeter run overwrites it.
#   make flash DEMO=2 - at power-on, write only the page's bare address, as a plain short record: tells a
#                  phone that cannot couple to the antenna from one that does not take a run's long record.
all : build

TARGET := dbfob_b1
TARGET_MCU := CH32L103
TARGET_MCU_PACKAGE := CH32L103F8U6
ADDITIONAL_C_FILES := ../src/dsp.c ../src/hunter.c ../src/rattle.c ../src/tagmsg.c
EXTRA_CFLAGS := -I../src
# The L103 has flash to spare: the two-stage CIC (2 KB of tables) cuts the DSP's cycles (../src/dsp.c)
EXTRA_CFLAGS += -DDSP_CIC_2STAGE
# C weighting beside A (../src/dsp.c), chosen in the settings a phone writes (docs/nfc-config.md)
EXTRA_CFLAGS += -DDSP_CWEIGHT
ifeq ($(CPHA),1)
EXTRA_CFLAGS += -DMIC_CPHA=1
endif
ifneq ($(DOSE_PERIOD),)
EXTRA_CFLAGS += -DDOSE_PERIOD_S=$(DOSE_PERIOD)
endif
ifeq ($(MARK),1)
EXTRA_CFLAGS += -DDOSE_MARK
endif
ifeq ($(DEMO),1)
EXTRA_CFLAGS += -DDEMO_RUN
endif
ifeq ($(DEMO),2)
EXTRA_CFLAGS += -DDEMO_SHORT
endif
ifeq ($(ULTRA),1)
EXTRA_CFLAGS += -DULTRA_RAW
endif
ifeq ($(CONT),1)
EXTRA_CFLAGS += -DCONT_TEST
endif
ifeq ($(FEAT),1)
EXTRA_CFLAGS += -DDSP_FEAT
endif
ifeq ($(PCM),1)
EXTRA_CFLAGS += -DDSP_PCM
PRINTF := debug
endif
ifneq ($(PCM_BYTES),)
EXTRA_CFLAGS += -DPCM_BYTES=$(PCM_BYTES)
endif
ifneq ($(PCM_BAUD),)
EXTRA_CFLAGS += -DPCM_BAUD=$(PCM_BAUD)
endif
# Key-rattle filter in the dosimeter (../src/rattle.c), off by default: in two commutes the keys
# added about 1 dB, the pocket up to 5, and a filter that may hide real sound is not worth it.
# RATTLE=1 builds it in; PCM=1 never does (both would not fit in RAM)
RATTLE ?= 0
ifeq ($(PCM),1)
RATTLE := 0
endif
ifneq ($(RATTLE),0)
EXTRA_CFLAGS += -DDSP_RATTLE
endif
ifeq ($(RUN),1)
EXTRA_CFLAGS += -DDOSE_AUTOSTART
endif
ifeq ($(PRINTF),debug)
EXTRA_CFLAGS += -DDBFOB_DEBUG_PRINTF
endif
# CLOCK=1: bench only. At power-on, if the fob's clock is not set, set it to the build's time (UTC,
# seconds since 2026-01-01), as a phone's settings record would: Standby current with the clock
# running, without the phone. Late by the time between the build and the power-on.
ifeq ($(CLOCK),1)
CLOCK_NOW := $(shell echo $$(( $$(date +%s) - 1767225600 )))
EXTRA_CFLAGS += -DCLOCK_AT_BUILD=$(CLOCK_NOW)UL
endif

# Rebuild when the options change: a stamp file named after them. No `make clean` needed.
FLAGS_STAMP := .flags-printf_$(PRINTF)-cpha_$(CPHA)-dose_$(DOSE_PERIOD)-demo_$(DEMO)-ultra_$(ULTRA)-cont_$(CONT)-run_$(RUN)-feat_$(FEAT)-pcm_$(PCM)_$(PCM_BYTES)_$(PCM_BAUD)-rattle_$(RATTLE)-mark_$(MARK)-clock_$(CLOCK)$(CLOCK_NOW)
EXTRA_ELF_DEPENDENCIES := $(FLAGS_STAMP) ../src/dsp.c ../src/dsp.h ../src/cic_tables.h ../src/filters.h ../src/hunter.c ../src/rattle.c ../src/rattle.h ../src/rattle_coef.h ../src/tagmsg.c ../src/tagmsg.h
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
