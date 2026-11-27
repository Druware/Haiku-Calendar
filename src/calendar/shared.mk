# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# The Calendar sources the Event application (src/event) compiles too
# (docs/design/note-event-apps.md 5.3): the model without what only the main
# window uses (search, drags, the subscriptions), the event and import
# windows and the button icons. Included with TOP set; the includer builds
# its own objects with CAL_SHARED_FLAGS. The calendar_editor test area links
# the same list.

CAL_SHARED_DIR := $(TOP)/src/calendar
CAL_SHARED_SOURCES := $(filter-out model/CalSearch.cpp model/CalMove.cpp \
	model/CalSubscriptionIo.cpp,\
	$(sort $(patsubst $(CAL_SHARED_DIR)/%,%,\
	$(wildcard $(CAL_SHARED_DIR)/model/*.cpp)))) \
	ui/EventWindow.cpp ui/CalIcons.cpp
CAL_SHARED_FLAGS := -I$(CAL_SHARED_DIR) -I$(CAL_SHARED_DIR)/model \
	-I$(CAL_SHARED_DIR)/ui
