# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Flags of the sync_ical area (see tests/Makefile for the conventions): the
# runner compiles the add-on's HTTP seam (Sources.cpp), so it needs the
# private netservices headers and archives, as the add-on does. The add-on
# itself is the $(ADDON_DIR)/ical of "make all".

UNIT_CXXFLAGS_$(AREA) += $(HTTP_PRIVATE_INCLUDES) \
	-I$(TOP)/src/addons/sources/ical
UNIT_LIBS_$(AREA) += $(KIT_HTTP_LIBS)
