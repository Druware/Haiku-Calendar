# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Top-level makefile. Builds into build/<config>/, where <config> is "dev"
# by default or "release" with RELEASE=1. The kit comes from the Enhanced
# Mail repository (EM_KIT_DIR, config.mk); "all" builds it there first.
#
#   make [all]                 provenance check, kit check, applications
#   make test                  all unit test runners and the package checks;
#                              dev only
#   make test-<area>           one runner, tests/unit/<area> (TEST_ARGS=<filters>)
#   make catkeys               the English catkeys of Calendar and Event
#   make RELEASE=1 check-release-clean
#                              release build contains no dev-only code
#   make check-provenance      tools/check-provenance.sh
#   make test-package          on Haiku: tests/packaging/package-check.sh and
#                              scripts-check.sh; part of test; never installs
#                              a package
#   make package               on Haiku: build the release (RELEASE=1 all,
#                              check-release-clean) and the test package
#                              build/package/haiku_calendar-<version>-<arch>.hpkg
#                              (<arch>: x86_64 or arm64)
#                              with tools/build-package.sh; always the
#                              release, also without RELEASE=1; never
#                              installs it. PACKAGE_ARGS passes options, for
#                              example PACKAGE_ARGS=--force
#
# There is no "make install": the package is the only way to install.

TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(TOP)/config.mk

ifeq ($(RELEASE),1)
ifneq ($(filter test test-%,$(MAKECMDGOALS)),)
    $(error Tests start the applications and must not run against the RELEASE build)
endif
endif

SUBMAKE = $(MAKE) TOP=$(TOP) BUILD_DIR=$(BUILD_DIR) RELEASE=$(RELEASE)

APP_DIRS := src/event src/calendar

.PHONY: all kit-check apps test test-package catkeys check-release-clean \
	check-provenance package clean

all: check-provenance kit-check apps

check-provenance:
	@$(TOP)/tools/check-provenance.sh $(TOP)

# Builds the kit in the mail checkout (incremental), then refuses a kit that
# is missing or of the other build kind: a dev Calendar on a release kit (or
# the reverse) would use the other kind's signatures and data directories.
kit-check:
	@$(EM_KIT_BUILD)
	@test -f $(BUILD_CONFIG_H) || { echo "kit-check: $(BUILD_CONFIG_H)" \
		"is missing: set EM_KIT_DIR to a checkout of the mail repository" \
		"or install enhanced_mail_devel" >&2; exit 1; }
	@test -f $(KIT_LIB) || { echo "kit-check: $(KIT_LIB) is missing:" \
		"build the kit (make -C <mail checkout> kit RELEASE=$(RELEASE))" >&2; \
		exit 1; }
	@if grep -q '^#define EM_RELEASE_BUILD 1' $(BUILD_CONFIG_H); then \
		kind=release; else kind=dev; fi; \
	test "$$kind" = $(CONFIG) || { echo "kit-check: $(BUILD_CONFIG_H) is" \
		"a $$kind kit, this is a $(CONFIG) build (RELEASE=$(RELEASE))" >&2; \
		exit 1; }

apps: kit-check
	@set -e; for d in $(APP_DIRS); do $(SUBMAKE) -C $(TOP)/$$d; done

# Every suite runs even if an earlier one fails.
test: all
	@status=0; \
	$(SUBMAKE) -C $(TOP)/tests run || status=1; \
	echo "=== package-check.sh"; \
	$(PACKAGE_CHECK) || status=1; \
	echo "=== scripts-check.sh"; \
	$(SCRIPTS_CHECK) || status=1; \
	exit $$status

# The package tests: build-package.sh on fixture release builds into a
# scratch directory (the dev build of this tree is the one it must refuse),
# and the package scripts under a scratch root. Neither installs or
# activates a package.
PACKAGE_CHECK = $(TOP)/tests/packaging/package-check.sh \
	$(BUILD_DIR)/tests/package-check $(BUILD_DIR) $(BUILD_CONFIG_H) \
	'$(HC_PACKAGE_VERSION)' '$(HC_KIT_MIN)'
SCRIPTS_CHECK = $(TOP)/tests/packaging/scripts-check.sh \
	$(BUILD_DIR)/tests/scripts-check

test-package: all
	@status=0; \
	echo "=== package-check.sh"; \
	$(PACKAGE_CHECK) || status=1; \
	echo "=== scripts-check.sh"; \
	$(SCRIPTS_CHECK) || status=1; \
	exit $$status

test-%: all
	@$(SUBMAKE) -C $(TOP)/tests run-$*

catkeys: kit-check
	@$(SUBMAKE) -C $(TOP)/src/calendar catkeys
	@$(SUBMAKE) -C $(TOP)/src/event catkeys

# make package always packages the release build after check-release-clean;
# tools/build-package.sh refuses dev builds anyway.
ifeq ($(RELEASE),1)
package: check-release-clean
	@$(TOP)/tools/build-package.sh --build-dir $(BUILD_DIR) \
		--build-config $(BUILD_CONFIG_H) --out $(TOP)/build/package \
		--version '$(HC_PACKAGE_VERSION)' --kit-min '$(HC_KIT_MIN)' \
		$(PACKAGE_ARGS)
else
package:
	@$(MAKE) -C $(TOP) RELEASE=1 package PACKAGE_ARGS="$(PACKAGE_ARGS)"
endif

ifeq ($(RELEASE),1)
check-release-clean: all
	@$(TOP)/tools/check-release-clean.sh $(BUILD_DIR)
else
check-release-clean:
	@echo "check-release-clean needs the release build:" \
		"make RELEASE=1 check-release-clean" >&2; exit 2
endif

clean:
	rm -rf $(TOP)/build
