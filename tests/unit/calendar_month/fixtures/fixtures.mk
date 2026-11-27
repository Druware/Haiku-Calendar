# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# The calendar_month area (see tests/Makefile for the conventions): its
# runner needs the locale stub for B_TRANSLATE in the month view, which
# ViewSources.cpp compiles in, and the series fixture below.

UNIT_LIBS_calendar_month += -llocalestub

# The hand-made mirror of a repeating feed event (tests/support/series).
include $(TOP)/tests/support/series/series.mk
