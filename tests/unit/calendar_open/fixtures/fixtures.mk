# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_open area (see tests/Makefile for the
# conventions): every model source of the Calendar (src/calendar/model/
# *.cpp, found by wildcard) and the event window file (ui/EventWindow.cpp,
# which holds the import window and the cal:io handler) compiled into
# objects of their own that are linked into the runner, as the
# calendar_editor area does. The cross-process tests start the dev
# application itself, $(BIN_DIR)/EnhancedMailCalendar, built by "make all".

CAL_OPEN_SRC := $(TOP)/src/calendar
CAL_OPEN_OUT := $(FIXTURE_OUT_DIR)
CAL_OPEN_SOURCES := $(sort $(patsubst $(CAL_OPEN_SRC)/%,%,\
	$(wildcard $(CAL_OPEN_SRC)/model/*.cpp)) ui/EventWindow.cpp ui/CalIcons.cpp)
CAL_OPEN_OBJECTS := $(addprefix $(CAL_OPEN_OUT)/obj/,\
	$(CAL_OPEN_SOURCES:.cpp=.o))

$(CAL_OPEN_OUT)/obj/%.o: $(CAL_OPEN_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -I$(CAL_OPEN_SRC) -I$(CAL_OPEN_SRC)/model \
		-I$(CAL_OPEN_SRC)/ui -MMD -MP -c -o $@ $<

-include $(CAL_OPEN_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_open: $(CAL_OPEN_OBJECTS)
UNIT_LIBS_calendar_open += $(CAL_OPEN_OBJECTS) -ltracker -llocalestub
