# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Shared build configuration, included by every makefile in the tree.
# Invoke make from the top level; sub-makes receive TOP and BUILD_DIR from it.
# The applications link the Enhanced Mail kit (libenhancedmail) and use its
# generated BuildConfig.h for their signatures and the build kind; this tree
# generates nothing of its own.

ifeq ($(RELEASE),1)
    CONFIG := release
else
    CONFIG := dev
endif

HC_VERSION := 0.1.0
# The name the application makefiles read (src/calendar, src/event).
EM_VERSION := $(HC_VERSION)

# The oldest kit package (lib:libenhancedmail of enhanced_mail) whose ABI the
# applications may assume; rendered into the package's requires.
HC_KIT_MIN := 0.1.0~test5-1

# Version of the test package (make package): <HC_VERSION>~<pre><counter>-
# <revision>, e.g. 0.1.0~test1-1. The counter is raised by hand per test
# build (make package HC_PACKAGE_TEST_COUNTER=2).
HC_PACKAGE_PRE := test
HC_PACKAGE_REVISION := 1
HC_PACKAGE_TEST_COUNTER ?= 1
HC_PACKAGE_VERSION := $(HC_VERSION)~$(HC_PACKAGE_PRE)$(HC_PACKAGE_TEST_COUNTER)
HC_PACKAGE_VERSION := $(HC_PACKAGE_VERSION)-$(HC_PACKAGE_REVISION)

# The kit: a checkout of the mail repository (dev and release builds), next
# to this one or the Haiku box's checkout; set EM_KIT_DIR for any other
# place. Without a checkout, an installed enhanced_mail_devel under
# EM_PREFIX (release builds only: it ships the release BuildConfig.h).
EM_KIT_DIR ?= $(patsubst %/src/kit/Makefile,%,$(firstword $(wildcard \
	$(abspath $(TOP)/../EnhancedEmailDaemon)/src/kit/Makefile \
	/Data/Sources/repos/HaikuEnhancedMailDaemon/src/kit/Makefile)))
# The catkeys test runs a make of its own, which must find the same kit.
export EM_KIT_DIR
ifneq ($(wildcard $(EM_KIT_DIR)/src/kit/Makefile),)
    EM_HEADERS := $(EM_KIT_DIR)/src/kit/headers
    EM_GEN := $(EM_KIT_DIR)/build/$(CONFIG)/gen
    EM_LIB_DIR := $(EM_KIT_DIR)/build/$(CONFIG)/lib
    EM_KIT_BUILD := $(MAKE) -C $(EM_KIT_DIR) kit RELEASE=$(RELEASE) \
	TOP=$(EM_KIT_DIR) BUILD_DIR=$(EM_KIT_DIR)/build/$(CONFIG)
else
    EM_PREFIX ?= /boot/home/config
    EM_HEADERS := $(EM_PREFIX)/develop/headers
    EM_GEN := $(EM_HEADERS)
    EM_LIB_DIR := $(EM_PREFIX)/lib
    EM_KIT_BUILD := true
endif

BUILD_DIR ?= $(TOP)/build/$(CONFIG)
LIB_DIR := $(EM_LIB_DIR)
BIN_DIR := $(BUILD_DIR)/bin
BUILD_CONFIG_H := $(EM_GEN)/EnhancedMail/BuildConfig.h
KIT_LIB := $(EM_LIB_DIR)/libenhancedmail.so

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
CXXFLAGS += -I$(EM_HEADERS) -I$(EM_GEN)

# Dev binaries find the kit in the mail checkout's build tree. Release
# binaries find it as the enhanced_mail package installs it: for
# <root>/apps/HaikuCalendar/<program>, $ORIGIN/../../lib is <root>/lib, where
# packagefs merges every home package (see the mail repository's config.mk
# for why a RUNPATH is needed at all).
ifeq ($(CONFIG),dev)
    KIT_RPATH := -Wl,-rpath,$(EM_LIB_DIR)
else
    KIT_RPATH := -Wl,-rpath,'$$ORIGIN/../../lib:$$ORIGIN/../lib'
endif
LINK_KIT := -L$(EM_LIB_DIR) -lenhancedmail $(KIT_RPATH)
