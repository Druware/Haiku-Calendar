# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Unit test runners. The tests start the applications and write
# ~/calendar-dev, so they only run against the dev build.
#
# - UnitTests-<area>: one runner per directory tests/unit/<area>/, built
#   from the *.cpp files directly inside it plus harness/UnitTest.cpp.
#
# An area may have tests/unit/<area>/fixtures/fixtures.mk. It is included
# with these variables set (use := and immediate expansion, they change for
# every area): AREA, FIXTURE_SRC_DIR (the fixtures directory) and
# FIXTURE_OUT_DIR (under the build directory; also passed to the area's
# tests as EM_TEST_FIXTURE_DIR). It adds its outputs to FIXTURES_<area>,
# which the runner's run target depends on, and may append libraries to
# UNIT_LIBS_<area> and compiler flags to UNIT_CXXFLAGS_<area>, and set
# UNIT_RSRC_<area> to a resource file that xres adds to the runner (so that
# be_app->AppResources() of the in-process tests holds it).
#
#   make run              all runners; every runner runs even if one fails
#   make run-<area>       one runner; TEST_ARGS="<name or pattern> ..."
#
# Every runner runs under timeout(1), RUNNER_TIMEOUT seconds (default 1800),
# then SIGKILL 30 s after the SIGTERM: a backstop for a runner that hangs
# where the harness's per-test watchdog (EM_TEST_TIMEOUT, tests/harness/
# UnitTest.h) cannot end it.

TOP ?= $(abspath ..)
include $(TOP)/config.mk

ifeq ($(RELEASE),1)
    $(error Tests start the applications and must not run against the RELEASE build)
endif

TESTS_DIR := $(TOP)/tests
OBJ_ROOT := $(BUILD_DIR)/obj/tests
HARNESS_OBJ := $(OBJ_ROOT)/harness/UnitTest.o

TEST_CXXFLAGS := $(CXXFLAGS) -I$(TESTS_DIR)/harness -DEM_TOP_DIR='"$(TOP)"' \
	-DEM_BUILD_DIR='"$(BUILD_DIR)"'
TEST_LIBS := $(LIBCAL) -lbe -lroot

TEST_ARGS ?=

RUNNER_TIMEOUT ?= 1800
# $(TIMED) <runner> [args...]: the runner under timeout(1), with a message
# when it is ended; the exit status is the runner's (124 or 137 if ended).
TIMED = timed() { timeout -k 30 $(RUNNER_TIMEOUT) "$$@"; status=$$?; \
	if [ $$status -eq 124 ] || [ $$status -eq 137 ]; then \
		echo "$$(basename "$$1"): runner ended after $(RUNNER_TIMEOUT) s" \
			"(RUNNER_TIMEOUT)"; \
	fi; \
	return $$status; }; timed

.PHONY: all run

$(OBJ_ROOT)/%.o: $(TESTS_DIR)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -MMD -MP -c -o $@ $<

# Area runners.
AREAS := $(sort $(notdir $(patsubst %/,%,$(wildcard $(TESTS_DIR)/unit/*/))))

define AREA_RULES
AREA := $(1)
FIXTURE_SRC_DIR := $(TESTS_DIR)/unit/$(1)/fixtures
FIXTURE_OUT_DIR := $(BUILD_DIR)/tests/fixtures/$(1)
FIXTURES_$(1) :=
UNIT_LIBS_$(1) :=
UNIT_CXXFLAGS_$(1) :=
UNIT_RSRC_$(1) :=
-include $(TESTS_DIR)/unit/$(1)/fixtures/fixtures.mk

OBJECTS_$(1) := $$(patsubst $(TESTS_DIR)/unit/$(1)/%.cpp,\
	$(OBJ_ROOT)/unit/$(1)/%.o,\
	$$(sort $$(wildcard $(TESTS_DIR)/unit/$(1)/*.cpp)))

$(BIN_DIR)/UnitTests-$(1): $$(OBJECTS_$(1)) $(HARNESS_OBJ) $(LIBCAL) \
		$$(UNIT_RSRC_$(1))
	@mkdir -p $$(dir $$@)
	$(CXX) -o $$@ $$(OBJECTS_$(1)) $(HARNESS_OBJ) $$(UNIT_LIBS_$(1)) \
		$(TEST_LIBS)
	$$(if $$(UNIT_RSRC_$(1)),$(XRES) -o $$@ $$(UNIT_RSRC_$(1)))

$(OBJ_ROOT)/unit/$(1)/%.o: $(TESTS_DIR)/unit/$(1)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $$(dir $$@)
	$(CXX) $(TEST_CXXFLAGS) $$(UNIT_CXXFLAGS_$(1)) -DEM_TEST_AREA='"$(1)"' \
		-DEM_TEST_FIXTURE_DIR='"$(BUILD_DIR)/tests/fixtures/$(1)"' \
		-MMD -MP -c -o $$@ $$<

.PHONY: run-$(1)
run-$(1): $(BIN_DIR)/UnitTests-$(1) $$(FIXTURES_$(1))
	@echo "$(BIN_DIR)/UnitTests-$(1) $(TEST_ARGS)"
	@$$(TIMED) $(BIN_DIR)/UnitTests-$(1) $(TEST_ARGS)
endef

$(foreach area,$(AREAS),$(eval $(call AREA_RULES,$(area))))

AREA_RUNNERS := $(foreach area,$(AREAS),$(BIN_DIR)/UnitTests-$(area))
ALL_FIXTURES := $(foreach area,$(AREAS),$(FIXTURES_$(area)))

all: $(AREA_RUNNERS) $(ALL_FIXTURES)

run: all
	@failed=""; \
	for runner in $(AREA_RUNNERS); do \
		echo "=== $$(basename $$runner)"; \
		$(TIMED) $$runner $(TEST_ARGS) \
			|| failed="$$failed $$(basename $$runner)"; \
	done; \
	if [ -n "$$failed" ]; then echo "FAILED runners:$$failed"; exit 1; fi; \
	echo "all runners passed"

-include $(HARNESS_OBJ:.o=.d)
-include $(foreach area,$(AREAS),$(OBJECTS_$(area):.o=.d))
