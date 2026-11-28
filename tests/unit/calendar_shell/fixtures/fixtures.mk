# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_shell area (see tests/Makefile for the
# conventions): every source of the Calendar application except main.cpp
# (src/calendar/*.cpp, model/*.cpp, layout/*.cpp, ui/*.cpp, found by
# wildcard so the views of later packages are picked up as they land)
# compiled into objects that are linked into the runner, so the in-process
# window tests exercise exactly that code. main.cpp, which makes the real
# views, is not linked: the tests host a placeholder view. The
# cross-process tests start the dev application itself,
# $(BIN_DIR)/Calendar, built by "make all". The runner carries the
# button icons of that application's rdef (only those, not its signature or
# flags), so the in-process windows show them.

CAL_SHELL_SRC := $(TOP)/src/calendar
CAL_SHELL_OUT := $(FIXTURE_OUT_DIR)
CAL_SHELL_SOURCES := $(filter-out main.cpp,$(sort $(patsubst \
	$(CAL_SHELL_SRC)/%,%,$(wildcard $(CAL_SHELL_SRC)/*.cpp \
	$(CAL_SHELL_SRC)/model/*.cpp $(CAL_SHELL_SRC)/layout/*.cpp \
	$(CAL_SHELL_SRC)/ui/*.cpp))))
CAL_SHELL_OBJECTS := $(addprefix $(CAL_SHELL_OUT)/obj/,\
	$(CAL_SHELL_SOURCES:.cpp=.o))

$(CAL_SHELL_OUT)/obj/%.o: $(CAL_SHELL_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -I$(CAL_SHELL_SRC) -I$(CAL_SHELL_SRC)/model \
		-I$(CAL_SHELL_SRC)/layout -I$(CAL_SHELL_SRC)/ui -MMD -MP -c -o $@ $<

-include $(CAL_SHELL_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_shell: $(CAL_SHELL_OBJECTS)
UNIT_LIBS_calendar_shell += $(CAL_SHELL_OBJECTS) -ltracker -llocalestub

CAL_SHELL_ICONS := $(CAL_SHELL_OUT)/Icons.rsrc
$(CAL_SHELL_ICONS): $(CAL_SHELL_SRC)/Calendar.rdef.in \
		$(wildcard $(ARTWORK_HVIF_DIR)/Cal*.hvif)
	@mkdir -p $(dir $@)
	grep "#'VICN'" $< > $(@:.rsrc=.rdef)
	$(RC) -I $(ARTWORK_HVIF_DIR) -o $@ $(@:.rsrc=.rdef)
UNIT_RSRC_calendar_shell := $(CAL_SHELL_ICONS)
