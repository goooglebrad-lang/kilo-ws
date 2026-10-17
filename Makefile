# Irrigation system simulation - host build (and target-ready portable core)
#
# The portable core (shared/*, controllers/*, hal interface) is compiled for the
# host using the simulated HAL backend and a pthread-based OS abstraction. The
# same core compiles unchanged on target MCUs (STM32 / RP2040) with:
#   - HAL  : hal/hal_target.c (real peripherals)
#   - OS   : shared/os/os_freertos.h (FreeRTOS)
#   - WebUI: excluded (LwIP serves it on target)
#
# Build: make            -> build/sim (interactive simulation)
#        make test       -> build + run unit tests
#        make clean

CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Wshadow -Wno-unused-parameter
CFLAGS  += -O2 -g
CPPFLAGS += -I. -Ishared -Ishared/os -Ishared/comm -Ishared/proto -Ishared/storage -Ihal -Isim -Icontrollers -Iwebui -DHAL_HOST
LDLIBS  += -pthread -lm

BUILD   := build
BIN     := $(BUILD)/irrigation-sim

# Portable core + shared libraries
CORE_SRC := \
	shared/os/os_host.c \
	shared/comm/comm.c \
	shared/comm/comm_port.c \
	shared/storage/log.c \
	shared/storage/data.c

# Host-only HAL + simulation environment
HAL_SRC := \
	hal/hal_host.c

SIM_SRC := \
	sim/bus.c \
	sim/world.c \
	sim/fault.c

# Controllers (portable firmware)
CTRL_SRC := \
	controllers/wc.c \
	controllers/pc.c \
	controllers/vc.c

WEBUI_SRC := \
	webui/webui.c

MAIN_SRC := \
	sim/main.c

SIM_OBJ := $(patsubst %.c,$(BUILD)/%.o,$(CORE_SRC) $(HAL_SRC) $(SIM_SRC) $(CTRL_SRC) $(WEBUI_SRC) $(MAIN_SRC))

TEST_BINS := \
	$(BUILD)/test_comm \
	$(BUILD)/test_storage \
	$(BUILD)/test_bus

.PHONY: all test clean run

all: $(BIN)

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BIN): $(SIM_OBJ)
	@mkdir -p $(BUILD)
	$(CC) $(SIM_OBJ) $(LDLIBS) -o $@

# ---- Unit tests -----------------------------------------------------------

TEST_COMM_OBJ := $(BUILD)/shared/os/os_host.o $(BUILD)/shared/comm/comm.o $(BUILD)/tests/test_comm.o
$(BUILD)/test_comm: $(TEST_COMM_OBJ)
	$(CC) $(TEST_COMM_OBJ) $(LDLIBS) -o $@

TEST_STORAGE_OBJ := $(BUILD)/shared/os/os_host.o $(BUILD)/shared/storage/log.o $(BUILD)/shared/storage/data.o $(BUILD)/tests/test_storage.o
$(BUILD)/test_storage: $(TEST_STORAGE_OBJ)
	$(CC) $(TEST_STORAGE_OBJ) $(LDLIBS) -o $@

TEST_BUS_OBJ := $(BUILD)/shared/os/os_host.o $(BUILD)/shared/comm/comm.o $(BUILD)/sim/bus.o $(BUILD)/sim/fault.o $(BUILD)/tests/test_bus.o
$(BUILD)/test_bus: $(TEST_BUS_OBJ)
	$(CC) $(TEST_BUS_OBJ) $(LDLIBS) -o $@

test: $(TEST_BINS)
	@for t in $(TEST_BINS); do echo "== $$t =="; $$t || exit 1; done
	@echo "ALL TESTS PASSED"

run: $(BIN)
	$(BIN)

clean:
	rm -rf $(BUILD)
