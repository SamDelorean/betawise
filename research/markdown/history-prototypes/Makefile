FUZZ_TEST ?= 0
CPPFLAGS += -DBW_FUZZ=$(FUZZ_TEST)
PLAIN ?= 0
CPPFLAGS += -DBW_PLAIN=$(PLAIN)
PROFILE ?= 0
CPPFLAGS += -DBW_PROFILE=$(PROFILE)
# Selected implementation. Other backends remain research comparisons.
HISTORY ?= journal
HISTORY_ID_journal = 1
HISTORY_ID_inline = 2
# Research only: fixed metadata trailer + inline retained revisions.
HISTORY_ID_hybrid = 3
HISTORY_ID_none = 0
HISTORY_BUDGET ?= 16384
CPPFLAGS += -DBW_HISTORY_BUDGET=$(HISTORY_BUDGET)
CPPFLAGS += -DBW_HISTORY=$(HISTORY_ID_$(HISTORY))
BUILD_DIR ?= build/$(HISTORY)
OBJ = $(BUILD_DIR)/CoWriterBetaWise.o
TARGET = $(BUILD_DIR)/CoWriterBetaWise.OS3KApp
include ../../../Makefile.common
ifeq ($(HISTORY_TEST),1)
LDFLAGS += -u HistoryTestPressure -u HistoryTestRelease -u HistoryTestStop
endif

$(OBJ): FORCE_HISTORY_OPTIONS FuzzTest.inc Markdown.inc Editing.inc History.inc InlineHistory.inc
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c CoWriterBetaWise.c -o $@

.PHONY: FORCE_HISTORY_OPTIONS

ifeq ($(FUZZ_TEST),1)
LDFLAGS += -u FuzzTestBatch
endif
