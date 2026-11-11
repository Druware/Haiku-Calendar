# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# The calendar_month area (see tests/Makefile for the conventions) has no
# fixture files; its runner needs the locale stub for B_TRANSLATE in the
# month view, which ViewSources.cpp compiles in.

UNIT_LIBS_calendar_month += -llocalestub
