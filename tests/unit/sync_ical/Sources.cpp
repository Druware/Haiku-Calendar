/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The ical add-on's fetch logic and its HTTP seam (src/addons/sources/ical),
// compiled into this runner as they are (an area builds only its own *.cpp
// files), so the tests can put a fake transport at the seam. The entry
// points (IcalSource.cpp) are not: AddOnTest.cpp loads the built add-on.


#include "../../support/ScratchUtil.cpp"
#include "../../../src/addons/sources/ical/IcalFetch.cpp"
#include "../../../src/addons/sources/ical/IcalHttp.cpp"
