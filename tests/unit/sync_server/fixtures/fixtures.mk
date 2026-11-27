# Copyright 2026, Druware.
# Distributed under the terms of the MIT License.
#
# Fixtures of the sync_server area (see tests/Makefile for the
# conventions): the fake source add-on FakeSource.cpp built as shared
# objects in two add-on roots, and the server's log sink compiled into the
# runner (Sources.cpp). The server itself is the dev $(BIN_DIR)/calendar_sync
# of "make all".
#
#   addons/a/fake       id fake, version 1-a
#   addons/a/fake2      id fake2, ABI major 2: refused
#   addons/a/Bad        id Bad: refused (not a valid id)
#   addons/a/mismatch   id fake under another file name: refused
#   addons/b/fake       id fake, version 1-b (a later root wins)

FAKE_SOURCE := $(FIXTURE_SRC_DIR)/FakeSource.cpp
FAKE_OUT := $(FIXTURE_OUT_DIR)/addons
FAKE_FLAGS := $(CXXFLAGS) -fPIC -fvisibility=hidden -shared
FAKE_LIBS := -lbe -lroot
FAKE_ADDONS := $(FAKE_OUT)/a/fake $(FAKE_OUT)/a/fake2 $(FAKE_OUT)/a/Bad \
	$(FAKE_OUT)/a/mismatch $(FAKE_OUT)/b/fake

$(FAKE_OUT)/a/fake: $(FAKE_SOURCE) $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(FAKE_FLAGS) -o $@ $< $(FAKE_LIBS)

$(FAKE_OUT)/a/fake2: $(FAKE_SOURCE) $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(FAKE_FLAGS) -DFAKE_ID='"fake2"' -DFAKE_ABI_MAJOR=2 -o $@ $< \
		$(FAKE_LIBS)

$(FAKE_OUT)/a/Bad: $(FAKE_SOURCE) $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(FAKE_FLAGS) -DFAKE_ID='"Bad"' -o $@ $< $(FAKE_LIBS)

$(FAKE_OUT)/a/mismatch: $(FAKE_SOURCE) $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(FAKE_FLAGS) -o $@ $< $(FAKE_LIBS)

$(FAKE_OUT)/b/fake: $(FAKE_SOURCE) $(BUILD_CONFIG_H)
	@mkdir -p $(dir $@)
	$(CXX) $(FAKE_FLAGS) -DFAKE_VERSION='"1-b"' -o $@ $< $(FAKE_LIBS)

FIXTURES_$(AREA) += $(FAKE_ADDONS)
