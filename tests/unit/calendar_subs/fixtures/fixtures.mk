# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_subs area (see tests/Makefile for the
# conventions): every source of the Calendar application except main.cpp,
# compiled into objects of their own that are linked into the runner (as
# calendar_shell does), so the in-process subscription windows exercise
# exactly that code; and the hand-made subscription mirror
# Subscriptions/Holidays (tests/support/holidays).

CAL_SUBS_SRC := $(TOP)/src/calendar
CAL_SUBS_OUT := $(FIXTURE_OUT_DIR)
CAL_SUBS_SOURCES := $(filter-out main.cpp,$(sort $(patsubst \
	$(CAL_SUBS_SRC)/%,%,$(wildcard $(CAL_SUBS_SRC)/*.cpp \
	$(CAL_SUBS_SRC)/model/*.cpp $(CAL_SUBS_SRC)/layout/*.cpp \
	$(CAL_SUBS_SRC)/ui/*.cpp))))
CAL_SUBS_OBJECTS := $(addprefix $(CAL_SUBS_OUT)/obj/,\
	$(CAL_SUBS_SOURCES:.cpp=.o))

$(CAL_SUBS_OUT)/obj/%.o: $(CAL_SUBS_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -I$(CAL_SUBS_SRC) -I$(CAL_SUBS_SRC)/model \
		-I$(CAL_SUBS_SRC)/layout -I$(CAL_SUBS_SRC)/ui -MMD -MP -c -o $@ $<

-include $(CAL_SUBS_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_subs: $(CAL_SUBS_OBJECTS)
UNIT_LIBS_calendar_subs += $(CAL_SUBS_OBJECTS) -ltracker -llocalestub

include $(TOP)/tests/support/holidays/holidays.mk
