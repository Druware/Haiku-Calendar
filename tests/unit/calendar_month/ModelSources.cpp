/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The Calendar's time model and clock (CA-1) and its event model, reader,
// sources, queries and store (CA-2), compiled into this runner as they are
// (the runner Makefile builds only the files of this directory; each group
// is its own translation unit, as in its own area).


#include "../../../src/calendar/model/CalTime.cpp"
#include "../../../src/calendar/model/CalClock.cpp"
#include "../../../src/calendar/model/CalEvent.cpp"
#include "../../../src/calendar/model/CalEventReader.cpp"
#include "../../../src/calendar/model/CalSources.cpp"
#include "../../../src/calendar/model/CalQuery.cpp"
#include "../../../src/calendar/model/CalEventStore.cpp"
