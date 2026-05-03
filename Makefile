CC := clang
LLVM_CONFIG := $(shell command -v llvm-config-18 2>/dev/null || command -v llvm-config 2>/dev/null)

BIN_DIR := bin
OBJ_DIR := obj
SRC_DIR := src
INC_DIR := include
TARGET := $(BIN_DIR)/shionn

SRCS := $(SRC_DIR)/main.c $(SRC_DIR)/lexer.c $(SRC_DIR)/parser.c $(SRC_DIR)/codegen.c $(SRC_DIR)/math.c $(SRC_DIR)/string.c
OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SRCS))

ifeq ($(LLVM_CONFIG),)
LLVM_CFLAGS := -I/usr/include/llvm-c-18
LLVM_LDFLAGS := -lLLVM-18.1
else
LLVM_CFLAGS := $(shell $(LLVM_CONFIG) --cflags)
LLVM_LDFLAGS := $(shell $(LLVM_CONFIG) --ldflags --libs core native target analysis)
endif

CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -g -I$(INC_DIR) $(LLVM_CFLAGS)
LDFLAGS := $(LLVM_LDFLAGS) -lm

.PHONY: all clean run test

all: $(TARGET)

$(BIN_DIR) $(OBJ_DIR):
	mkdir -p $(BIN_DIR)
	mkdir -p $(OBJ_DIR)

$(TARGET): $(OBJS) | $(BIN_DIR)
	$(CC) $(OBJS) $(LDFLAGS) -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -rf $(BIN_DIR)/* $(OBJ_DIR)/*

run: $(TARGET)
	./$(TARGET) test/basic.shn -o $(BIN_DIR)/basic
	./$(BIN_DIR)/basic

test: $(TARGET)
	./test_runner.sh
