# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# calendar_sync, the calendar subscription server
# (docs/design/standalone-calendar.md section 6). Built by the top-level
# "apps" target after libcal. Its sources are the *.cpp of this directory
# plus the Calendar's clock (src/calendar/model/CalClock.cpp, no
# dependencies), compiled again into an object of this program.

TOP ?= $(abspath ../..)
include $(TOP)/config.mk

SRC_DIR := $(TOP)/src/sync
MODEL_DIR := $(TOP)/src/calendar/model
OBJ_DIR := $(BUILD_DIR)/obj/sync
APP := $(BIN_DIR)/calendar_sync

OWN_SOURCES := $(sort $(notdir $(wildcard $(SRC_DIR)/*.cpp)))
OBJECTS := $(addprefix $(OBJ_DIR)/, $(OWN_SOURCES:.cpp=.o)) \
	$(OBJ_DIR)/model/CalClock.o

SYNC_CXXFLAGS := $(CXXFLAGS) -I$(SRC_DIR) -I$(MODEL_DIR)

RDEF := $(OBJ_DIR)/calendar_sync.rdef
RSRC := $(OBJ_DIR)/calendar_sync.rsrc
VERSION_PARTS := $(subst ., ,$(HC_VERSION))

LIBS := $(LIBCAL) -lbe -lroot

.PHONY: all
all: $(APP)

$(APP): $(OBJECTS) $(RSRC) $(LIBCAL)
	@mkdir -p $(dir $@)
	@# Renamed into place: overwriting a loaded executable in place crashes
	@# its team (Tracker holds the Calendar's replicants; replicants.md 6).
	$(CXX) -o $@.tmp $(OBJECTS) $(LIBS)
	$(XRES) -o $@.tmp $(RSRC)
	mv -f $@.tmp $@
	$(MIMESET) -f $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(SYNC_CXXFLAGS) -MMD -MP -c -o $@ $<

$(OBJ_DIR)/model/%.o: $(MODEL_DIR)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(SYNC_CXXFLAGS) -MMD -MP -c -o $@ $<

$(RDEF): $(SRC_DIR)/calendar_sync.rdef.in $(BUILD_CONFIG_H) \
		$(TOP)/config.mk
	@mkdir -p $(dir $@)
	@signature=$$(sed -n 's/^static const char\* const kCalSyncSignature = "\(.*\)";$$/\1/p' $(BUILD_CONFIG_H)); \
	test -n "$$signature" || { echo "kCalSyncSignature not found in $(BUILD_CONFIG_H)" >&2; exit 1; }; \
	sed -e "s|@SIGNATURE@|$$signature|" \
		-e 's|@MAJOR@|$(word 1,$(VERSION_PARTS))|' \
		-e 's|@MIDDLE@|$(word 2,$(VERSION_PARTS))|' \
		-e 's|@MINOR@|$(word 3,$(VERSION_PARTS))|' $< > $@

$(RSRC): $(RDEF)
	@mkdir -p $(dir $@)
	$(RC) -o $@ $<

-include $(OBJECTS:.o=.d)
