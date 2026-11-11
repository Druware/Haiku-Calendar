# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_searchui area (see tests/Makefile for the
# conventions): every source of the Calendar application except main.cpp
# (src/calendar/*.cpp, model/*.cpp, layout/*.cpp, ui/*.cpp, found by
# wildcard), compiled into objects of this area that are linked into the
# runner, so the in-process window tests exercise exactly that code: the
# search worker and the results list (CA-10) and the main window that hosts
# them. main.cpp, which makes the real views, is not linked: the tests host
# placeholder views.

CAL_SEARCHUI_SRC := $(TOP)/src/calendar
CAL_SEARCHUI_OUT := $(FIXTURE_OUT_DIR)
CAL_SEARCHUI_SOURCES := $(filter-out main.cpp,$(sort $(patsubst \
	$(CAL_SEARCHUI_SRC)/%,%,$(wildcard $(CAL_SEARCHUI_SRC)/*.cpp \
	$(CAL_SEARCHUI_SRC)/model/*.cpp $(CAL_SEARCHUI_SRC)/layout/*.cpp \
	$(CAL_SEARCHUI_SRC)/ui/*.cpp))))
CAL_SEARCHUI_OBJECTS := $(addprefix $(CAL_SEARCHUI_OUT)/obj/,\
	$(CAL_SEARCHUI_SOURCES:.cpp=.o))

$(CAL_SEARCHUI_OUT)/obj/%.o: $(CAL_SEARCHUI_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -I$(CAL_SEARCHUI_SRC) \
		-I$(CAL_SEARCHUI_SRC)/model -I$(CAL_SEARCHUI_SRC)/layout \
		-I$(CAL_SEARCHUI_SRC)/ui -MMD -MP -c -o $@ $<

-include $(CAL_SEARCHUI_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_searchui: $(CAL_SEARCHUI_OBJECTS)
UNIT_LIBS_calendar_searchui += $(CAL_SEARCHUI_OBJECTS) -ltracker \
	-llocalestub
