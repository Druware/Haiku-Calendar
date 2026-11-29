# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Shared build configuration, included by every makefile in the tree.
# Invoke make from the top level; sub-makes receive TOP and BUILD_DIR from it.
# The applications link the calendar library src/libcal (libcal.a) and read
# the generated BuildConfig.h (top-level Makefile) for their signatures and
# the build kind.

ifeq ($(RELEASE),1)
    CONFIG := release
else
    CONFIG := dev
endif

HC_VERSION := 0.1.0

# Version of the test package (make package): <HC_VERSION>~<pre><counter>-
# <revision>, e.g. 0.1.0~test1-1. The counter is raised by hand per test
# build (make package HC_PACKAGE_TEST_COUNTER=2).
HC_PACKAGE_PRE := test
HC_PACKAGE_REVISION := 1
HC_PACKAGE_TEST_COUNTER ?= 1
HC_PACKAGE_VERSION := $(HC_VERSION)~$(HC_PACKAGE_PRE)$(HC_PACKAGE_TEST_COUNTER)
HC_PACKAGE_VERSION := $(HC_PACKAGE_VERSION)-$(HC_PACKAGE_REVISION)

BUILD_DIR ?= $(TOP)/build/$(CONFIG)
LIB_DIR := $(BUILD_DIR)/lib
BIN_DIR := $(BUILD_DIR)/bin
GEN_DIR := $(BUILD_DIR)/gen
BUILD_CONFIG_H := $(GEN_DIR)/HaikuCalendar/BuildConfig.h
LIBCAL := $(LIB_DIR)/libcal.a

CXX ?= g++
RC ?= rc
# The icons (artwork/hvif): rdef templates import them by name relative to
# this directory, which the application makefiles pass to rc with -I.
ARTWORK_HVIF_DIR := $(TOP)/artwork/hvif
XRES ?= xres
MIMESET ?= mimeset

CXXFLAGS ?= -O2 -g
CXXFLAGS += -std=gnu++17 -Wall -Wextra -Werror
# -pipe: the compiler keeps intermediate files out of the temp directory.
CXXFLAGS += -pipe
CXXFLAGS += -I$(TOP)/src/libcal/headers -I$(GEN_DIR)

# Source add-ons (standalone-calendar.md 7.5): build/<config>/addons/sources/
# <id>, position independent with hidden visibility; only the entry points
# of <HaikuCalendar/SourceAbi.h> are exported.
ADDON_DIR := $(BUILD_DIR)/addons/sources
ADDON_CXXFLAGS = $(CXXFLAGS) -fPIC -fvisibility=hidden

# The legacy HTTP client of the ical add-on (standalone-calendar.md 8.2,
# docs/spikes/standalone-calendar.md U1): the private headers, through
# -isystem because they do not compile warning-free, and the private static
# archives, none of whose symbols the add-on exports. libnetservices.a
# needs BPrivate::HashString and BPrivate::MD5_* from libshared.a; BUrl,
# BSecureSocket and BNetworkAddress live in libbnetapi. Used only by the
# add-on's HTTP seam and its tests; the apps and the server never link it.
HAIKU_PRIVATE_HEADERS ?= /boot/system/develop/headers/private
HTTP_PRIVATE_INCLUDES := -isystem $(HAIKU_PRIVATE_HEADERS)/netservices \
	-isystem $(HAIKU_PRIVATE_HEADERS)/shared
KIT_HTTP_LIBS := -Wl,--exclude-libs=libnetservices.a:libshared.a \
	-lnetservices -lshared -lbnetapi -lnetwork

# <AboutWindow.h> (BAboutWindow, in libbe) is a private header on some Haiku
# builds; -idirafter so a public copy, where there is one, still wins.
CXXFLAGS += -idirafter $(HAIKU_PRIVATE_HEADERS)/interface
