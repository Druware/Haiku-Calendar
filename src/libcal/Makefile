# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# libcal.a, the calendar library (docs/design/standalone-calendar.md
# section 2): every *.cpp of this directory. Built by the top-level "lib"
# target before the applications and the tests, which link it.
#
# Copied from the same author's Enhanced Mail repository (src/kit, the
# event subset; Sha256.cpp from src/kit/oauth) at commit
# c29f64a6ebf01fced53c8ee0645650b12e543071, with Em* renamed Cal*.

TOP ?= $(abspath ../..)
include $(TOP)/config.mk

SRC_DIR := $(TOP)/src/libcal
OBJ_DIR := $(BUILD_DIR)/obj/libcal

SOURCES := $(sort $(notdir $(wildcard $(SRC_DIR)/*.cpp)))
OBJECTS := $(addprefix $(OBJ_DIR)/, $(SOURCES:.cpp=.o))

# Position independent: the add-ons and the server link it later.
LIBCAL_CXXFLAGS := $(CXXFLAGS) -fPIC -I$(SRC_DIR)

.PHONY: all
all: $(LIBCAL)

$(LIBCAL): $(OBJECTS)
	@mkdir -p $(dir $@)
	rm -f $@
	$(AR) rcs $@ $(OBJECTS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(LIBCAL_CXXFLAGS) -MMD -MP -c -o $@ $<

-include $(OBJECTS:.o=.d)
