/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The Calendar's edit model (package CA-4), the time model it uses (CA-1)
// and the event and calendar source models it reads (CA-2), compiled into
// this runner as they are, plus the scratch and attribute helpers of the
// mailstore tests (the test runner Makefile builds only the files of this
// directory).


#include "../../../src/calendar/model/CalTime.cpp"
#include "../../../src/calendar/model/CalClock.cpp"
#include "../../../src/calendar/model/CalEvent.cpp"
#include "../../../src/calendar/model/CalSources.cpp"
#include "../../../src/calendar/model/CalEventDraft.cpp"
#include "../../../src/calendar/model/CalEventWriter.cpp"
#include "../../../src/calendar/model/CalMove.cpp"
#include "../../../src/calendar/model/CalUndo.cpp"
#include "../../support/MailStoreTestUtil.cpp"
