CC ?= gcc
AR ?= ar
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -g
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?=
CLANG_FORMAT ?= clang-format
CLANG_TIDY ?= clang-tidy
WERROR ?= 0
OPENHASH_DIR ?= ../openhash

ifeq ($(WERROR),1)
WERROR_FLAGS = -Werror
else
WERROR_FLAGS =
endif

OPENHASH_CFLAGS = -I$(OPENHASH_DIR)
OPENHASH_SRC = $(OPENHASH_DIR)/hashmap.c
OPENHASH_OBJ = openhash_dep.o

FORMAT_SOURCES = openconf.c openconf.h openconf_internal.h \
	cli/openconf_check.c cli/openconf_cli.c cli/openconf_cli.h \
	cli/openconf_display.c cli/openconf_display.h \
	src/platform.h src/platform_stdio.h src/platform_stdio.c \
	src/platform_posix.c src/platform_win32.c \
	tests/test_openconf.c tests/test_openconf_model.c \
	tests/test_openconf_alloc.c tests/test_openconf_cli.c \
	tests/test_openconf_display.c tests/test_openconf_platform.c \
	tests/stress_openconf.c fuzz/fuzz_openconf.c bench/bench_openconf.c \
	tests/package/main.c tests/package/main.cpp

TARGET = openconf-check
LIB_TARGET = libopenconf.a
LIB_OBJS = openconf.o
LIB_LINK = $(LIB_TARGET) $(OPENHASH_OBJ)
TEST_TARGETS = test_openconf test_openconf_model test_openconf_alloc \
	test_openconf_cli test_openconf_display test_openconf_platform
STRESS_TARGET = test_openconf_stress
BENCH_TARGET = bench_openconf
FUZZ_TARGET = fuzz_openconf
BENCH_CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2 -g
BENCH_RUNS ?= 5
STRESS_ARGS ?=
SAN_CFLAGS = -std=c11 -Wall -Wextra -Wpedantic -g \
	-fsanitize=address,undefined -fno-omit-frame-pointer
SAN_LDFLAGS = -fsanitize=address,undefined
SANITIZE_STRESS_ARGS ?= 0x9e3779b9 2000
FUZZ_CC ?= clang
FUZZ_CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -g -O1 \
	-fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer
FUZZ_TIME ?= 10
FUZZ_BUILD_CORPUS ?= .fuzz-corpus

all: $(LIB_TARGET) $(TARGET)

$(LIB_TARGET): $(LIB_OBJS)
	$(AR) rcs $@ $^

openconf.o: openconf.c openconf.h openconf_internal.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) $(OPENHASH_CFLAGS) -c -o $@ $<

$(OPENHASH_OBJ): $(OPENHASH_SRC) $(OPENHASH_DIR)/hashmap.h \
	$(OPENHASH_DIR)/hashmap_internal.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) $(OPENHASH_CFLAGS) -c -o $@ \
		$(OPENHASH_SRC)

$(TARGET): cli/openconf_check.c cli/openconf_cli.c cli/openconf_cli.h \
	src/platform.h src/platform_stdio.c src/platform_posix.c $(LIB_TARGET) \
	$(OPENHASH_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -I. -Icli -Isrc \
		cli/openconf_check.c cli/openconf_cli.c cli/openconf_display.c \
		src/platform_stdio.c src/platform_posix.c \
		$(LDFLAGS) $(LIB_LINK) $(LDLIBS) -o $@

test_openconf: tests/test_openconf.c openconf.h $(LIB_TARGET) $(OPENHASH_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -I. \
		tests/test_openconf.c $(LDFLAGS) $(LIB_LINK) $(LDLIBS) -o $@

test_openconf_model: tests/test_openconf_model.c openconf.h $(LIB_TARGET) \
	$(OPENHASH_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -I. \
		tests/test_openconf_model.c $(LDFLAGS) $(LIB_LINK) $(LDLIBS) -o $@

# Compiles the core and the pinned openhash source with test hooks enabled.
# These hooks are private to this target and never reach the public header.
test_openconf_alloc: tests/test_openconf_alloc.c openconf.c \
	openconf_internal.h openconf.h $(OPENHASH_SRC)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -DOPENCONF_TESTING \
		-DOPENHASH_TESTING -I. $(OPENHASH_CFLAGS) \
		tests/test_openconf_alloc.c openconf.c $(OPENHASH_SRC) \
		$(LDFLAGS) $(LDLIBS) -o $@

test_openconf_platform: tests/test_openconf_platform.c src/platform.h \
	src/platform_stdio.c src/platform_posix.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -I. -Isrc \
		tests/test_openconf_platform.c src/platform_stdio.c \
		src/platform_posix.c \
		$(LDFLAGS) $(LDLIBS) -o $@

test_openconf_display: tests/test_openconf_display.c cli/openconf_display.c \
	cli/openconf_display.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -I. -Icli \
		tests/test_openconf_display.c cli/openconf_display.c \
		$(LDFLAGS) $(LDLIBS) -o $@

test_openconf_cli: tests/test_openconf_cli.c cli/openconf_cli.c \
	cli/openconf_cli.h cli/openconf_display.c src/platform.h \
	src/platform_stdio.c src/platform_posix.c openconf.c openconf_internal.h \
	openconf.h $(OPENHASH_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -DOPENCONF_TESTING -I. -Icli \
		-Isrc $(OPENHASH_CFLAGS) \
		tests/test_openconf_cli.c cli/openconf_cli.c cli/openconf_display.c \
		src/platform_stdio.c src/platform_posix.c openconf.c \
		$(OPENHASH_OBJ) $(LDFLAGS) $(LDLIBS) -o $@

$(STRESS_TARGET): tests/stress_openconf.c openconf.h $(LIB_TARGET) \
	$(OPENHASH_OBJ)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WERROR_FLAGS) -I. \
		tests/stress_openconf.c $(LDFLAGS) $(LIB_LINK) $(LDLIBS) -o $@

$(BENCH_TARGET): bench/bench_openconf.c openconf.h $(LIB_TARGET) \
	$(OPENHASH_OBJ)
	$(CC) $(CPPFLAGS) $(BENCH_CFLAGS) $(WERROR_FLAGS) -I. \
		bench/bench_openconf.c $(LDFLAGS) $(LIB_LINK) $(LDLIBS) -o $@

$(FUZZ_TARGET): fuzz/fuzz_openconf.c openconf.c openconf.h \
	openconf_internal.h $(OPENHASH_SRC)
	$(FUZZ_CC) $(CPPFLAGS) $(FUZZ_CFLAGS) $(WERROR_FLAGS) -I. \
		$(OPENHASH_CFLAGS) fuzz/fuzz_openconf.c openconf.c \
		$(OPENHASH_SRC) -o $@

test: $(TEST_TARGETS)
	./test_openconf
	./test_openconf_model
	./test_openconf_alloc
	./test_openconf_cli .
	./test_openconf_display .
	./test_openconf_platform .

stress: $(STRESS_TARGET)
	./$(STRESS_TARGET) $(STRESS_ARGS)

bench: $(BENCH_TARGET)
	./$(BENCH_TARGET) $(BENCH_RUNS)

fuzz: $(FUZZ_TARGET)
	rm -rf $(FUZZ_BUILD_CORPUS)
	mkdir -p $(FUZZ_BUILD_CORPUS)
	cp -R fuzz/corpus/. $(FUZZ_BUILD_CORPUS)/
	./$(FUZZ_TARGET) $(FUZZ_BUILD_CORPUS) -max_total_time=$(FUZZ_TIME)

memcheck: $(TEST_TARGETS)
	valgrind --leak-check=full --error-exitcode=1 ./test_openconf
	valgrind --leak-check=full --error-exitcode=1 ./test_openconf_model
	valgrind --leak-check=full --error-exitcode=1 ./test_openconf_alloc
	valgrind --leak-check=full --error-exitcode=1 ./test_openconf_cli .
	valgrind --leak-check=full --error-exitcode=1 ./test_openconf_display .
	valgrind --leak-check=full --error-exitcode=1 ./test_openconf_platform .

sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS="$(SAN_CFLAGS)" LDFLAGS="$(SAN_LDFLAGS)" test
	$(MAKE) CFLAGS="$(SAN_CFLAGS)" LDFLAGS="$(SAN_LDFLAGS)" $(STRESS_TARGET)
	./$(STRESS_TARGET) $(SANITIZE_STRESS_ARGS)
	$(MAKE) clean

format:
	$(CLANG_FORMAT) -i $(FORMAT_SOURCES)

format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_SOURCES)

tidy:
	$(CLANG_TIDY) -quiet openconf.c -- $(CPPFLAGS) $(CFLAGS) \
		$(OPENHASH_CFLAGS) -I.
	$(CLANG_TIDY) -quiet cli/openconf_cli.c -- $(CPPFLAGS) $(CFLAGS) \
		-I. -Icli -Isrc
	$(CLANG_TIDY) -quiet cli/openconf_check.c -- $(CPPFLAGS) $(CFLAGS) \
		-I. -Icli -Isrc
	$(CLANG_TIDY) -quiet src/platform_stdio.c -- $(CPPFLAGS) $(CFLAGS) \
		-I. -Isrc
	$(CLANG_TIDY) -quiet src/platform_posix.c -- $(CPPFLAGS) $(CFLAGS) \
		-I. -Isrc
	$(CLANG_TIDY) -quiet tests/test_openconf.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet tests/test_openconf_model.c -- $(CPPFLAGS) \
		$(CFLAGS) -I.
	$(CLANG_TIDY) -quiet tests/test_openconf_alloc.c -- $(CPPFLAGS) \
		$(CFLAGS) -DOPENCONF_TESTING -DOPENHASH_TESTING -I. \
		$(OPENHASH_CFLAGS)
	$(CLANG_TIDY) -quiet tests/test_openconf_platform.c -- $(CPPFLAGS) \
		$(CFLAGS) -I. -Isrc
	$(CLANG_TIDY) -quiet tests/test_openconf_cli.c -- $(CPPFLAGS) \
		$(CFLAGS) -DOPENCONF_TESTING $(OPENHASH_CFLAGS) -I. -Icli -Isrc
	$(CLANG_TIDY) -quiet cli/openconf_display.c -- $(CPPFLAGS) $(CFLAGS) \
		-I. -Icli
	$(CLANG_TIDY) -quiet tests/test_openconf_display.c -- $(CPPFLAGS) \
		$(CFLAGS) -I. -Icli
	$(CLANG_TIDY) -quiet tests/stress_openconf.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet fuzz/fuzz_openconf.c -- $(CPPFLAGS) $(CFLAGS) \
		$(OPENHASH_CFLAGS) -I.
	$(CLANG_TIDY) -quiet bench/bench_openconf.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet tests/package/main.c -- $(CPPFLAGS) $(CFLAGS) -I.
	$(CLANG_TIDY) -quiet tests/package/main.cpp -- -std=c++17 -I.

werror:
	$(MAKE) clean
	$(MAKE) WERROR=1 test
	$(MAKE) WERROR=1 all $(STRESS_TARGET) $(BENCH_TARGET)

clean:
	rm -f $(TARGET) $(LIB_TARGET) $(LIB_OBJS) $(OPENHASH_OBJ) $(TEST_TARGETS) \
		$(STRESS_TARGET) $(BENCH_TARGET) $(FUZZ_TARGET) \
		openconf_cli_out.tmp openconf_cli_err.tmp
	rm -f *.gcda *.gcno *.gcov
	rm -rf $(FUZZ_BUILD_CORPUS)

.PHONY: all test stress bench fuzz memcheck sanitize format format-check \
	tidy werror clean
