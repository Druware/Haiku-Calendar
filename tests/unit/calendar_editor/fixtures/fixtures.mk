# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_editor area (see tests/Makefile for the
# conventions): the Calendar sources the Event application shares
# (src/calendar/shared.mk: the model, the event window, the button icons)
# compiled into objects of their own that are linked into the runner, so
# the in-process window tests exercise exactly that code. Separate objects,
# not one Sources.cpp including them all, because their file-local helpers
# would meet in one translation unit.

include $(TOP)/src/calendar/shared.mk
CAL_EDITOR_SRC := $(TOP)/src/calendar
CAL_EDITOR_OUT := $(FIXTURE_OUT_DIR)
CAL_EDITOR_SOURCES := $(CAL_SHARED_SOURCES)
CAL_EDITOR_OBJECTS := $(addprefix $(CAL_EDITOR_OUT)/obj/,\
	$(CAL_EDITOR_SOURCES:.cpp=.o))

$(CAL_EDITOR_OUT)/obj/%.o: $(CAL_EDITOR_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) $(CAL_SHARED_FLAGS) -MMD -MP -c -o $@ $<

-include $(CAL_EDITOR_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_editor: $(CAL_EDITOR_OBJECTS)
UNIT_LIBS_calendar_editor += $(CAL_EDITOR_OBJECTS) -ltracker -llocalestub

# The hand-made subscription mirror Subscriptions/Holidays
# (tests/support/holidays).
include $(TOP)/tests/support/holidays/holidays.mk
