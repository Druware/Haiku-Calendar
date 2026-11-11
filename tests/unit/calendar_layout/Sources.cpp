/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The Calendar's layout maths (package CA-3), the time model it builds on
// (CA-1) and the event model whose keys it packs (CA-2), compiled into this
// runner as they are (the test runner Makefile builds only the files of
// this directory).


#include "../../../src/calendar/model/CalTime.cpp"
#include "../../../src/calendar/model/CalEvent.cpp"
#include "../../../src/calendar/layout/EventPacking.cpp"
#include "../../../src/calendar/layout/CalGridLayout.cpp"
#include "../../../src/calendar/layout/MonthLayout.cpp"
#include "../../../src/calendar/layout/MiniMonthLayout.cpp"
#include "../../../src/calendar/layout/YearLayout.cpp"
#include "../../../src/calendar/layout/HitTest.cpp"
