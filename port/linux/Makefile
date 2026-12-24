# The engine and its tests on Linux arm64: `make -C port/linux test` from the repository root, or from here.
# On an arm64 Linux machine the tests run natively; on x86-64 they are cross-compiled and run under qemu-user
# (Debian/Ubuntu: clang lld qemu-user gcc-aarch64-linux-gnu). The app is not built this way: there is no Metal,
# no audio and no restore stack here. What this gives is the CPU, MMU, JIT and device tests without a Mac.
R := $(abspath ../..)
B ?= $(R)/build/linux
CC := clang
ifneq ($(shell uname -m),aarch64)
TARGET := -target aarch64-linux-gnu
# neoverse-v1: 64-byte DC ZVA as on Apple cores; -s: a test keeps a whole HvCpu on its stack.
RUN ?= qemu-aarch64 -cpu neoverse-v1 -s 67108864 -L /usr/aarch64-linux-gnu
endif
CFLAGS := $(TARGET) -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -O2 -g -include $(R)/port/linux/linux.h -I$(R)/port/linux/include \
          -I$(R)/core -I$(R)/host -I$(R)/devices -I$(R)/third_party/mbedtls/include
# What the M1 has (the assembler refuses the rest otherwise).
ASFLAGS := $(TARGET) -march=armv8.5-a+crypto+sha3+sm4+fp16fml+dotprod
LDFLAGS := -fuse-ld=lld -lpthread
HDRS := $(wildcard $(R)/core/*.h $(R)/host/*.h $(R)/devices/*.h $(R)/tests/*.h $(R)/port/linux/*.h $(R)/port/linux/include/*/*.h)

CORE := $(patsubst $(R)/core/%.c,$(B)/%.o,$(wildcard $(R)/core/*.c))
HOST := $(addprefix $(B)/,jit_region.o disk.o legacy_vmm.o legacy_vmm_policy.o enter.o)
# metallib.c and the Metal replay need Apple's GPU libraries.
DEV := $(patsubst $(R)/devices/%.c,$(B)/%.o,$(filter-out %/metallib.c,$(wildcard $(R)/devices/*.c)))
SHIM := $(B)/shims.o $(patsubst %,$(B)/mbed_%.o,aes aesce platform platform_util constant_time)
ENGINE := $(CORE) $(HOST) $(SHIM)

PLAIN := classify jit_region operands mmu shutdown dt_fixup platform serial legacy_vmm pvg_hash vphone gxf
BLOCK := jit mem exc devices
TESTS := $(addprefix test_,$(PLAIN) $(BLOCK))

all: $(addprefix $(B)/,$(TESTS))
$(B):
	mkdir -p $@
$(B)/mmu.o: $(R)/core/mmu.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -mgeneral-regs-only -c $< -o $@
$(B)/jit_region.o: $(R)/host/jit_region.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -DPHONEDUO_SPLIT_JIT -c $< -o $@
$(B)/%.o: $(R)/core/%.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/%.o: $(R)/host/%.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/%.o: $(R)/devices/%.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/shims.o: shims.c $(HDRS) | $(B)
	$(CC) $(CFLAGS) -c $< -o $@
$(B)/mbed_%.o: $(R)/third_party/mbedtls/library/%.c | $(B)
	$(CC) $(CFLAGS) -w -I$(R)/third_party/mbedtls/library -c $< -o $@
$(B)/%.elf.S: $(R)/host/%.S darwin-asm.sh | $(B)
	./darwin-asm.sh $< > $@
$(B)/%.elf.S: $(R)/tests/%.S darwin-asm.sh | $(B)
	./darwin-asm.sh $< > $@
$(B)/%.elf.S: $(R)/tests/%.s darwin-asm.sh | $(B)
	./darwin-asm.sh $< > $@
$(B)/%.o: $(B)/%.elf.S
	$(CC) $(ASFLAGS) -c $< -o $@
$(B)/elf/harness.h: $(R)/tests/harness.h darwin-asm.sh
	@mkdir -p $(dir $@)
	./darwin-asm.sh $< > $@

# The programs include harness.h for its macros: they get the translated copy.
$(B)/%_programs.o: $(B)/%_programs.elf.S $(B)/elf/harness.h
	$(CC) $(ASFLAGS) -I$(B)/elf -c $< -o $@

$(addprefix $(B)/test_,$(BLOCK)): $(B)/test_%: $(R)/tests/test_%.c $(B)/%_programs.o $(B)/harness.o $(ENGINE) $(DEV)
	$(CC) $(CFLAGS) -I$(R)/tests $^ $(LDFLAGS) -o $@
$(B)/test_classify: $(R)/tests/test_classify.c $(B)/classify_cases.o $(ENGINE)
	$(CC) $(CFLAGS) $^ $(LDFLAGS) -o $@
$(B)/test_operands: $(R)/tests/test_operands.c $(B)/operand_cases.o $(ENGINE)
	$(CC) $(CFLAGS) $^ $(LDFLAGS) -o $@
$(B)/test_%: $(R)/tests/test_%.c $(ENGINE) $(DEV) $(B)/dt_fixup.o
	$(CC) $(CFLAGS) $^ $(LDFLAGS) -o $@

# Runs real firmware code on the engine and reports how far it got (tools/boot_probe.c).
$(B)/boot_probe: $(R)/tools/boot_probe.c $(ENGINE) $(DEV) $(B)/usb_host.o
	$(CC) $(CFLAGS) $^ $(LDFLAGS) -o $@

# Every test runs, and the target fails if any did. A test keeps a whole HvCpu (2 MB of TLB and more) on its stack.
RESULTS := $(addprefix $(B)/result_,$(TESTS))
$(RESULTS): $(B)/result_%: $(B)/%
	@ulimit -s 65520; if $(RUN) $< > $@.log 2>&1; then echo pass > $@; else echo "fail ($$?)" > $@; fi
.PHONY: $(RESULTS)
test: $(RESULTS)
	@bad=0; for t in $(TESTS); do r=$$(cat $(B)/result_$$t); echo "$$t: $$r: $$(tail -1 $(B)/result_$$t.log)"; [ "$$r" = pass ] || bad=1; done; exit $$bad
clean:
	rm -rf $(B)
.PHONY: all test clean
.SECONDARY:
