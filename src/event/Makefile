# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Event, the Event application (docs/design/note-event-apps.md
# Part C). Built by the top-level "apps" target after libcal. Its own
# sources are the *.cpp of this directory; the event window, the model and
# the icons are the Calendar's (src/calendar/shared.mk), compiled again
# into objects of this application.
#
#   make -C src/event catkeys
#       collects the B_TRANSLATE keys of its own and the shared sources
#       into locales/en.catkeys (CATKEYS_OUT=<file> writes elsewhere).

TOP ?= $(abspath ../..)
include $(TOP)/config.mk
include $(TOP)/src/calendar/shared.mk

SRC_DIR := $(TOP)/src/event
OBJ_DIR := $(BUILD_DIR)/obj/event
APP := $(BIN_DIR)/Event

OWN_SOURCES := $(sort $(notdir $(wildcard $(SRC_DIR)/*.cpp)))
OBJECTS := $(addprefix $(OBJ_DIR)/, $(OWN_SOURCES:.cpp=.o)) \
	$(addprefix $(OBJ_DIR)/shared/, $(CAL_SHARED_SOURCES:.cpp=.o))

EVENT_CXXFLAGS := $(CXXFLAGS) -I$(SRC_DIR) $(CAL_SHARED_FLAGS)

RDEF := $(OBJ_DIR)/Event.rdef
RSRC := $(OBJ_DIR)/Event.rsrc
VERSION_PARTS := $(subst ., ,$(HC_VERSION))

LIBS := $(LIBCAL) -lbe -ltracker -llocalestub -lroot

COLLECTCATKEYS ?= collectcatkeys
CATKEYS_OUT ?= $(SRC_DIR)/locales/en.catkeys
# The release signature without "application/", as in the Calendar.
CATALOG_SIGNATURE := x-vnd.Druware-CalendarEvent
CATKEYS_PRE := $(OBJ_DIR)/catkeys.pre

.PHONY: all catkeys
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
	$(CXX) $(EVENT_CXXFLAGS) -MMD -MP -c -o $@ $<

$(OBJ_DIR)/shared/%.o: $(CAL_SHARED_DIR)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(EVENT_CXXFLAGS) -MMD -MP -c -o $@ $<

# Dev builds leave out the lines marked @RELEASE_ONLY@ (the supported file
# type; see the template).
ifeq ($(CONFIG),dev)
    RDEF_FILTER := -e '/@RELEASE_ONLY@/d'
else
    RDEF_FILTER :=
endif

$(RDEF): $(SRC_DIR)/Event.rdef.in $(BUILD_CONFIG_H) \
		$(TOP)/config.mk
	@mkdir -p $(dir $@)
	@signature=$$(sed -n 's/^static const char\* const kCalEventSignature = "\(.*\)";$$/\1/p' $(BUILD_CONFIG_H)); \
	test -n "$$signature" || { echo "kCalEventSignature not found in $(BUILD_CONFIG_H)" >&2; exit 1; }; \
	sed $(RDEF_FILTER) -e "s|@SIGNATURE@|$$signature|" \
		-e 's|@MAJOR@|$(word 1,$(VERSION_PARTS))|' \
		-e 's|@MIDDLE@|$(word 2,$(VERSION_PARTS))|' \
		-e 's|@MINOR@|$(word 3,$(VERSION_PARTS))|' $< > $@

# The application icon and the button icons; rc fails if one is missing.
EVENT_HVIFS := $(addprefix $(ARTWORK_HVIF_DIR)/,Event.hvif CalPrevious.hvif \
	CalNext.hvif CalNewEvent.hvif CalSidebar.hvif CalSave.hvif \
	CalCancel.hvif CalDelete.hvif CalToday.hvif CalDay.hvif \
	CalWeek.hvif CalMonth.hvif CalYear.hvif)
$(RSRC): $(RDEF) $(EVENT_HVIFS)
	@mkdir -p $(dir $@)
	$(RC) -I $(ARTWORK_HVIF_DIR) -o $@ $<

# As the Calendar's catkeys rule, over the own and the shared sources.
catkeys: $(BUILD_CONFIG_H)
	@mkdir -p $(OBJ_DIR) $(dir $(CATKEYS_OUT))
	@rm -f $(CATKEYS_PRE)
	@set -e; for source in $(addprefix $(SRC_DIR)/,$(OWN_SOURCES)) \
			$(addprefix $(CAL_SHARED_DIR)/,$(CAL_SHARED_SOURCES)); do \
		$(CXX) $(EVENT_CXXFLAGS) -E -P -DB_COLLECTING_CATKEYS \
			$$source >> $(CATKEYS_PRE); \
	done
	$(COLLECTCATKEYS) -s $(CATALOG_SIGNATURE) -w -o $(CATKEYS_OUT) \
		$(CATKEYS_PRE)
	@rm -f $(CATKEYS_PRE)

-include $(OBJECTS:.o=.d)
