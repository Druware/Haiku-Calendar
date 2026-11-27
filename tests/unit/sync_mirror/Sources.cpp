/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The scratch helpers and the sync server's mirror engine and zone
// resolver (src/sync, standalone-calendar.md 5.2, 5.7), compiled into this
// runner as they are (an area builds only its own *.cpp files; the server
// itself comes in phase 6).


#include "../../support/ScratchUtil.cpp"
#include "../../../src/sync/IcuZoneResolver.cpp"
#include "../../../src/sync/Mirror.cpp"
