# Include after the production Makefile. Every other translation unit keeps -Os.
DECODER_OPT ?= -O2
$(BUILD_DIR)/Decoder.o: CFLAGS += $(DECODER_OPT)
