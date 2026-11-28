# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# ical, the iCalendar subscription source add-on
# (docs/design/standalone-calendar.md section 8), built as
# build/<config>/addons/sources/ical by the top-level "apps" target after
# libcal. Only IcalHttp.cpp, the HTTP seam, sees the private netservices
# headers. libcal.a (IcalNormaliseUrl) and the private archives are linked
# statically and none of their symbols is exported (--exclude-libs): the
# add-on exports the entry points of <HaikuCalendar/SourceAbi.h> only.

TOP ?= $(abspath ../../../..)
include $(TOP)/config.mk

SRC_DIR := $(TOP)/src/addons/sources/ical
OBJ_DIR := $(BUILD_DIR)/obj/addons/sources/ical
ADDON := $(ADDON_DIR)/ical

SOURCES := $(sort $(notdir $(wildcard $(SRC_DIR)/*.cpp)))
OBJECTS := $(addprefix $(OBJ_DIR)/, $(SOURCES:.cpp=.o))

LIBS := -Wl,--exclude-libs=libcal.a $(LIBCAL) $(KIT_HTTP_LIBS) -lbe -lroot

.PHONY: all
all: $(ADDON)

$(ADDON): $(OBJECTS) $(LIBCAL)
	@mkdir -p $(dir $@)
	@# Renamed into place: calendar_sync may have it loaded.
	$(CXX) -shared -o $@.tmp $(OBJECTS) $(LIBS)
	mv -f $@.tmp $@

$(OBJ_DIR)/IcalHttp.o: $(SRC_DIR)/IcalHttp.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(ADDON_CXXFLAGS) $(HTTP_PRIVATE_INCLUDES) -MMD -MP -c -o $@ $<

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(ADDON_CXXFLAGS) -MMD -MP -c -o $@ $<

-include $(OBJECTS:.o=.d)
