# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Calendar, the Calendar application (docs/design/
# calendar-app.md section 5). Built by the top-level "apps" target after the
# libcal. Every *.cpp in this directory, model/, layout/ and ui/ is part of it;
# the test areas tests/unit/calendar_* compile the same sources into their
# runners.
#
#   make -C src/calendar catkeys
#       collects the B_TRANSLATE keys of every source into
#       locales/en.catkeys (CATKEYS_OUT=<file> writes elsewhere); nothing
#       else is generated and no catalog is installed.

TOP ?= $(abspath ../..)
include $(TOP)/config.mk

SRC_DIR := $(TOP)/src/calendar
OBJ_DIR := $(BUILD_DIR)/obj/calendar
APP := $(BIN_DIR)/Calendar

SOURCES := $(sort $(patsubst $(SRC_DIR)/%,%,$(wildcard $(SRC_DIR)/*.cpp \
	$(SRC_DIR)/model/*.cpp $(SRC_DIR)/layout/*.cpp $(SRC_DIR)/ui/*.cpp)))
OBJECTS := $(addprefix $(OBJ_DIR)/, $(SOURCES:.cpp=.o))

CALENDAR_CXXFLAGS := $(CXXFLAGS) -I$(SRC_DIR) -I$(SRC_DIR)/model \
	-I$(SRC_DIR)/layout -I$(SRC_DIR)/ui

RDEF := $(OBJ_DIR)/Calendar.rdef
RSRC := $(OBJ_DIR)/Calendar.rsrc
VERSION_PARTS := $(subst ., ,$(HC_VERSION))

LIBS := $(LIBCAL) -lbe -ltracker -llocalestub -lroot

COLLECTCATKEYS ?= collectcatkeys
CATKEYS_OUT ?= $(SRC_DIR)/locales/en.catkeys
# The catalog signature is the release application signature without the
# "application/" prefix, so dev and release builds share one key file.
CATALOG_SIGNATURE := x-vnd.Druware-Calendar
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
	$(CXX) $(CALENDAR_CXXFLAGS) -MMD -MP -c -o $@ $<

# Dev builds leave out the lines marked @RELEASE_ONLY@ (the supported file
# type; see the template).
ifeq ($(CONFIG),dev)
    RDEF_FILTER := -e '/@RELEASE_ONLY@/d'
else
    RDEF_FILTER :=
endif

# The signature comes from the generated BuildConfig.h, so dev and release
# names are defined in one place (the top-level Makefile).
$(RDEF): $(SRC_DIR)/Calendar.rdef.in $(BUILD_CONFIG_H) \
		$(TOP)/config.mk
	@mkdir -p $(dir $@)
	@signature=$$(sed -n 's/^static const char\* const kCalCalendarSignature = "\(.*\)";$$/\1/p' $(BUILD_CONFIG_H)); \
	test -n "$$signature" || { echo "kCalCalendarSignature not found in $(BUILD_CONFIG_H)" >&2; exit 1; }; \
	sed $(RDEF_FILTER) -e "s|@SIGNATURE@|$$signature|" \
		-e 's|@MAJOR@|$(word 1,$(VERSION_PARTS))|' \
		-e 's|@MIDDLE@|$(word 2,$(VERSION_PARTS))|' \
		-e 's|@MINOR@|$(word 3,$(VERSION_PARTS))|' $< > $@

# The application icon and the button icons: the template imports them from
# $(ARTWORK_HVIF_DIR); rc fails if one is missing.
CAL_ICON_HVIFS := $(addprefix $(ARTWORK_HVIF_DIR)/,CalPrevious.hvif \
	CalNext.hvif CalNewEvent.hvif CalSidebar.hvif CalSave.hvif \
	CalCancel.hvif CalDelete.hvif CalToday.hvif CalDay.hvif \
	CalWeek.hvif CalMonth.hvif CalYear.hvif)
$(RSRC): $(RDEF) $(ARTWORK_HVIF_DIR)/Calendar.hvif $(CAL_ICON_HVIFS)
	@mkdir -p $(dir $@)
	$(RC) -I $(ARTWORK_HVIF_DIR) -o $@ $<

# As Haiku's ExtractCatalogEntries rule does: preprocess with
# B_COLLECTING_CATKEYS, then collect. -P: collectcatkeys cannot resolve a
# B_TRANSLATE call that a line marker splits (calls over several lines).
catkeys: $(BUILD_CONFIG_H)
	@mkdir -p $(OBJ_DIR) $(dir $(CATKEYS_OUT))
	@rm -f $(CATKEYS_PRE)
	@set -e; for source in $(SOURCES); do \
		$(CXX) $(CALENDAR_CXXFLAGS) -E -P -DB_COLLECTING_CATKEYS \
			$(SRC_DIR)/$$source >> $(CATKEYS_PRE); \
	done
	$(COLLECTCATKEYS) -s $(CATALOG_SIGNATURE) -w -o $(CATKEYS_OUT) \
		$(CATKEYS_PRE)
	@rm -f $(CATKEYS_PRE)

-include $(OBJECTS:.o=.d)
