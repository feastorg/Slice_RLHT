# Host tests: the real firmware sources (firmware/src) built with the host
# compiler against the real CRUMBS core, the contracts headers, PID_v1 and
# bread-slice-core, with the Arduino core and the MAX6675 driver stubbed
# (stubs/). See README.md.
#
#   make            build and run every test for all four envs
#   make LIBDEPS=…  take the libraries from another libdeps dir
#
# CRUMBS, the contracts, PID and the core come from PlatformIO's libdeps, so
# the tests use the versions the firmware builds with. Run
# `pio pkg install -e gen2_nano` in firmware/ first.

FW      ?= ../..
LIBDEPS ?= $(FW)/.pio/libdeps/gen2_nano
CRUMBS  := $(LIBDEPS)/CRUMBS/src
CONTRACTS := $(LIBDEPS)/bread-crumbs-contracts/include
PIDLIB  := $(LIBDEPS)/PID
CORE    := $(LIBDEPS)/bread-slice-core/src
OUT     ?= build

CC      ?= cc
CXX     ?= c++
CFLAGS  := -std=c11 -O1 -g -DCRUMBS_MAX_HANDLERS=12
CXXFLAGS := -std=c++17 -O1 -g -DARDUINO=100 -DCRUMBS_MAX_HANDLERS=12 -DBSC_HOST_TEST

# One build per PlatformIO env: the same RLHT_HW_GEN and MCU macros, so the
# relay count and LED follow the same #if paths.
ENVS := gen1_nano gen2_nano gen1_nanoevery gen2_nanoevery
FLAGS_gen1_nano      := -DRLHT_HW_GEN=1 -D__AVR_ATmega328P__
FLAGS_gen2_nano      := -DRLHT_HW_GEN=2 -D__AVR_ATmega328P__
FLAGS_gen1_nanoevery := -DRLHT_HW_GEN=1 -D__AVR_ATmega4809__ -DARDUINO_ARCH_MEGAAVR
FLAGS_gen2_nanoevery := -DRLHT_HW_GEN=2 -D__AVR_ATmega4809__ -DARDUINO_ARCH_MEGAAVR

INCLUDES := -Istubs -I. -I$(FW)/include -I$(CRUMBS) -I$(CRUMBS)/crc -I$(CONTRACTS) -I$(PIDLIB) -I$(CORE)
FW_SRC   := $(wildcard $(FW)/src/*.cpp) $(PIDLIB)/PID_v1.cpp $(wildcard $(CORE)/*.cpp)
CRUMBS_OBJ := $(OUT)/crumbs_core.o $(OUT)/crumbs_crc.o $(OUT)/crc8_nibble.o
# test_status_led runs once per e-stop case (the test target); the others
# run once.
SINGLE   := test_serial_races test_relay_edges test_period_change test_pid_percent test_dispatch test_estop_hold test_watchdog_trip test_serial_burst test_serial_overrun test_serial_off test_serial_stale test_serial_cut test_detached_probe test_unused_heater test_serial_numbers test_set_pid_length test_setpoint_limits test_open_loop_setpoints test_heater_faults test_watchdog_lease test_pid_sample test_tc_select test_status_led_hold test_mask_rate test_watchdog_reset
TESTS    := $(SINGLE) test_status_led

.PHONY: all test clean check-libdeps FORCE
all: test

check-libdeps:
	@test -f $(CRUMBS)/crumbs.h || { echo "CRUMBS not found at $(CRUMBS): run 'pio pkg install -e gen2_nano' in firmware/, or set LIBDEPS" >&2; exit 1; }
	@test -d $(CONTRACTS)/bread || { echo "contracts not found at $(CONTRACTS)" >&2; exit 1; }
	@test -f $(PIDLIB)/PID_v1.cpp || { echo "PID not found at $(PIDLIB)" >&2; exit 1; }
	@test -f $(CORE)/bread_slice_core.h || { echo "bread-slice-core not found at $(CORE)" >&2; exit 1; }

# pio pkg install keeps a release archive's mtimes, so a library installed
# by a pin change can look older than what was built from the last one. The
# stamp holds the installed versions and is rewritten only when one changes,
# so everything built from libdeps depends on it.
STAMP := $(OUT)/libdeps.stamp
$(STAMP): FORCE | check-libdeps
	@mkdir -p $(OUT)
	@for f in "$(LIBDEPS)"/*/.piopm; do if [ -f "$$f" ]; then cat "$$f"; fi; done > $@.new
	@if cmp -s $@.new $@; then rm $@.new; else mv $@.new $@; fi

$(OUT)/%.o: $(CRUMBS)/core/%.c $(STAMP) | check-libdeps
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -I$(CRUMBS) -I$(CRUMBS)/crc -c $< -o $@
$(OUT)/%.o: $(CRUMBS)/crc/%.c $(STAMP) | check-libdeps
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -I$(CRUMBS) -I$(CRUMBS)/crc -c $< -o $@

# test_serial_races delivers I2C frames from inside a serial command.
LDFLAGS_test_serial_stale := -Wl,--wrap=_ZN3bsc10parseFloatEPKcffPf -Wl,--wrap=_Z13livenessStampv
LDFLAGS_test_serial_races := -Wl,--wrap=_ZN3bsc10parseFloatEPKcffPf -Wl,--wrap=_ZN3bsc15CommandWatchdog3armEtm

# $(1) env, $(2) test
define TEST_template
$(OUT)/$(1)/$(2): $(2).cpp host.cpp host.h $(FW_SRC) $(wildcard $(FW)/include/*.h) $(wildcard stubs/*.h stubs/avr/*.h) $(CRUMBS_OBJ) $(STAMP)
	@mkdir -p $(OUT)/$(1)
	$(CXX) $(CXXFLAGS) $(FLAGS_$(1)) $(INCLUDES) $(2).cpp host.cpp $(FW_SRC) $(CRUMBS_OBJ) $(LDFLAGS_$(2)) -o $$@
endef
$(foreach e,$(ENVS),$(foreach t,$(TESTS),$(eval $(call TEST_template,$(e),$(t)))))

BINS := $(foreach e,$(ENVS),$(foreach t,$(TESTS),$(OUT)/$(e)/$(t)))

# Runs every binary, prints each result line, and fails if any test failed.
test: $(BINS)
	@status=0; \
	for e in $(ENVS); do \
	  for t in $(SINGLE); do \
	    echo "== $$e: $$t"; $(OUT)/$$e/$$t || status=1; \
	  done; \
	  for line in released held; do \
	    echo "== $$e: test_status_led $$line"; $(OUT)/$$e/test_status_led $$line || status=1; \
	  done; \
	done; \
	exit $$status

clean:
	rm -rf $(OUT)
