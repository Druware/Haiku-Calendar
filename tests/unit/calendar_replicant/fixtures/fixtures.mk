# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_replicant area (see tests/Makefile for the
# conventions): every source of the Calendar application except main.cpp,
# compiled into objects linked into the runner (as calendar_shell does), so
# the replicant tests exercise exactly the views, the host and the model
# the application ships.

CAL_REPL_SRC := $(TOP)/src/calendar
CAL_REPL_OUT := $(FIXTURE_OUT_DIR)
CAL_REPL_SOURCES := $(filter-out main.cpp,$(sort $(patsubst \
	$(CAL_REPL_SRC)/%,%,$(wildcard $(CAL_REPL_SRC)/*.cpp \
	$(CAL_REPL_SRC)/model/*.cpp $(CAL_REPL_SRC)/layout/*.cpp \
	$(CAL_REPL_SRC)/ui/*.cpp))))
CAL_REPL_OBJECTS := $(addprefix $(CAL_REPL_OUT)/obj/,\
	$(CAL_REPL_SOURCES:.cpp=.o))

$(CAL_REPL_OUT)/obj/%.o: $(CAL_REPL_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -I$(CAL_REPL_SRC) -I$(CAL_REPL_SRC)/model \
		-I$(CAL_REPL_SRC)/layout -I$(CAL_REPL_SRC)/ui -MMD -MP -c -o $@ $<

-include $(CAL_REPL_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_replicant: $(CAL_REPL_OBJECTS)
UNIT_LIBS_calendar_replicant += $(CAL_REPL_OBJECTS) -ltracker -llocalestub
