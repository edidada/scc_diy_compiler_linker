CC ?= gcc
CFLAGS ?= -O2 -g -Wall -Wno-main -Wno-unused-variable -Wno-unused-but-set-variable -Wno-format -include compat.h -finput-charset=UTF-8 -fexec-charset=UTF-8
LDFLAGS ?=

SCC_DIR := 第10章/scc_linker
BUILD_DIR := build
OBJ_DIR := $(BUILD_DIR)/obj
TEST_DIR := $(BUILD_DIR)/test
BIN := $(BUILD_DIR)/scc.exe

SRCS := $(SCC_DIR)/dynarray.c \
        $(SCC_DIR)/dynstring.c \
        $(SCC_DIR)/error.c \
        $(SCC_DIR)/gencode.c \
        $(SCC_DIR)/grammar.c \
        $(SCC_DIR)/lex.c \
        $(SCC_DIR)/operand.c \
        $(SCC_DIR)/outcoff.c \
        $(SCC_DIR)/outpe.c \
        $(SCC_DIR)/scc.c \
        $(SCC_DIR)/stack.c \
        $(SCC_DIR)/symbol.c

OBJS := $(patsubst $(SCC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SRCS))
RUNTIME_LIBS := $(wildcard $(SCC_DIR)/demo/lib/*.slib)
LIB_STAMP := $(BUILD_DIR)/lib/.stamp

.PHONY: all test clean

all: $(BIN) $(LIB_STAMP)

$(OBJ_DIR):
	mkdir -p $@

$(OBJ_DIR)/%.o: $(SCC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -I$(SCC_DIR) -c $< -o $@

$(BIN): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

$(LIB_STAMP): $(RUNTIME_LIBS)
	mkdir -p $(BUILD_DIR)/lib
	cp $(RUNTIME_LIBS) $(BUILD_DIR)/lib/
	touch $@

test: all
	rm -rf $(TEST_DIR)
	mkdir -p $(TEST_DIR)
	cp $(SCC_DIR)/demo/HelloWorld.c $(TEST_DIR)/HelloWorld.c
	cd $(TEST_DIR) && ../scc.exe -v
	cd $(TEST_DIR) && ../scc.exe -o HelloWorld.obj -c HelloWorld.c
	cd $(TEST_DIR) && ../scc.exe -lmsvcrt -o HelloWorld.exe HelloWorld.obj
	cd $(TEST_DIR) && ./HelloWorld.exe > output.txt
	grep -q "Hello World!" $(TEST_DIR)/output.txt
	cat $(TEST_DIR)/output.txt

clean:
	rm -rf $(BUILD_DIR)