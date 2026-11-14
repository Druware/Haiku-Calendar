# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the event_app area (see tests/Makefile for the conventions):
# the Event application's EventApp.cpp and the Calendar sources it shares
# (src/calendar/shared.mk), compiled into objects linked into the runner,
# so the tests call EventApp's static functions. main.cpp is not linked.
# The cross-process tests start the dev application itself,
# $(BIN_DIR)/EnhancedMailEvent, built by "make all".

include $(TOP)/src/calendar/shared.mk
EVENT_APP_OUT := $(FIXTURE_OUT_DIR)
EVENT_APP_OBJECTS := $(EVENT_APP_OUT)/obj/EventApp.o \
	$(addprefix $(EVENT_APP_OUT)/obj/shared/,$(CAL_SHARED_SOURCES:.cpp=.o))

$(EVENT_APP_OUT)/obj/EventApp.o: $(TOP)/src/event/EventApp.cpp \
		$(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) -I$(TOP)/src/event $(CAL_SHARED_FLAGS) \
		-MMD -MP -c -o $@ $<

$(EVENT_APP_OUT)/obj/shared/%.o: $(CAL_SHARED_DIR)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CXXFLAGS) $(CAL_SHARED_FLAGS) -MMD -MP -c -o $@ $<

-include $(EVENT_APP_OBJECTS:.o=.d)

$(BIN_DIR)/UnitTests-event_app: $(EVENT_APP_OBJECTS)
UNIT_LIBS_event_app += $(EVENT_APP_OBJECTS) -ltracker -llocalestub
