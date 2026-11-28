# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the calendar_grid area (see tests/Makefile for the
# conventions): the day and week view (src/calendar/ui/TimeGridView.cpp,
# package CA-7) and the model and layout sources it is built on, each
# compiled into its own object (they are separate translation units in the
# application too) and linked into the runner. The list is explicit: the
# other views of src/calendar/ui belong to other packages and other areas.
# The replicant helpers and host the view uses (docs/design/replicants.md)
# are linked in too; their own tests are in calendar_replicant.

CAL_GRID_SRC := $(TOP)/src/calendar
CAL_GRID_OUT := $(FIXTURE_OUT_DIR)
CAL_GRID_SOURCES := model/CalTime.cpp model/CalClock.cpp \
	model/CalLocale.cpp model/CalEvent.cpp model/CalEventReader.cpp \
	model/CalSources.cpp model/CalQuery.cpp model/CalEventStore.cpp \
	model/CalSettings.cpp model/CalEventDraft.cpp model/CalEventWriter.cpp \
	model/CalMove.cpp model/CalUndo.cpp \
	layout/EventPacking.cpp layout/CalGridLayout.cpp layout/MonthLayout.cpp \
	layout/MiniMonthLayout.cpp layout/YearLayout.cpp layout/HitTest.cpp \
	ui/TimeGridView.cpp ui/CalReplicant.cpp CalReplicantHost.cpp
CAL_GRID_OBJECTS := $(addprefix $(CAL_GRID_OUT)/obj/,\
	$(CAL_GRID_SOURCES:.cpp=.o))

$(CAL_GRID_OUT)/obj/%.o: $(CAL_GRID_SRC)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -MMD -MP -c -o $@ $<

-include $(CAL_GRID_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-calendar_grid: $(CAL_GRID_OBJECTS)
UNIT_LIBS_calendar_grid += $(CAL_GRID_OBJECTS) -llocalestub

# The hand-made mirror of a repeating feed event (tests/support/series).
include $(TOP)/tests/support/series/series.mk
