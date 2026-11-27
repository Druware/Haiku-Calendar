# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# The hand-made subscription mirror (make-holidays.sh) for an area's
# fixtures.mk: include it there; it builds
# $(FIXTURE_OUT_DIR)/holidays/Subscriptions/Holidays and adds it to the
# area's fixtures. Tests copy it into their root with copy_holidays
# (tests/support/ScratchUtil.h).

HOLIDAYS_SRC := $(TOP)/tests/support/holidays
HOLIDAYS_STAMP_$(AREA) := $(FIXTURE_OUT_DIR)/holidays.stamp

$(HOLIDAYS_STAMP_$(AREA)): $(wildcard $(HOLIDAYS_SRC)/*)
	sh $(HOLIDAYS_SRC)/make-holidays.sh $(HOLIDAYS_SRC) $(basename $@)
	@touch $@

FIXTURES_$(AREA) += $(HOLIDAYS_STAMP_$(AREA))
