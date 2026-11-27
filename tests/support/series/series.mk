# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# The hand-made mirror of a repeating feed event (make-series.sh,
# standalone-calendar.md 5.6) for an area's fixtures.mk: include it there;
# it builds $(FIXTURE_OUT_DIR)/series/Subscriptions/Series and adds it to
# the area's fixtures. Tests copy it into their root with copy_series
# (tests/support/ScratchUtil.h).

SERIES_SRC := $(TOP)/tests/support/series
SERIES_STAMP_$(AREA) := $(FIXTURE_OUT_DIR)/series.stamp

$(SERIES_STAMP_$(AREA)): $(wildcard $(SERIES_SRC)/*)
	sh $(SERIES_SRC)/make-series.sh $(SERIES_SRC) $(basename $@)
	@touch $@

FIXTURES_$(AREA) += $(SERIES_STAMP_$(AREA))
