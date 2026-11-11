# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_editor area (see tests/Makefile for the
# conventions): every model source of the Calendar (src/calendar/model/
# *.cpp, found by wildcard) and the event window (ui/EventWindow.cpp)
# compiled into objects of their own that are linked into the runner, so
# the in-process window tests exercise exactly that code. Separate objects,
# not one Sources.cpp including them all, because their file-local helpers
# would meet in one translation unit.

CAL_EDITOR_SRC := $(TOP)/src/calendar
CAL_EDITOR_OUT := $(FIXTURE_OUT_DIR)
CAL_EDITOR_SOURCES := $(sort $(patsubst $(CAL_EDITOR_SRC)/%,%,\
	$(wildcard $(CAL_EDITOR_SRC)/model/*.cpp)) ui/EventWindow.cpp)
CAL_EDITOR_OBJECTS := $(addprefix $(CAL_EDITOR_OUT)/obj/,\
	$(CAL_EDITOR_SOURCES:.cpp=.o))

$(CAL_EDITOR_OUT)/obj/%.o: $(CAL_EDITOR_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -I$(CAL_EDITOR_SRC) -I$(CAL_EDITOR_SRC)/model \
		-I$(CAL_EDITOR_SRC)/ui -MMD -MP -c -o $@ $<

-include $(CAL_EDITOR_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_editor: $(CAL_EDITOR_OBJECTS)
UNIT_LIBS_calendar_editor += $(CAL_EDITOR_OBJECTS) -ltracker -llocalestub
