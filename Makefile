CC := g++
CXXFLAGS := -std=c++17 -O3 -Wall -Wextra -pedantic
CPPFLAGS := -I.
LDFLAGS :=

# Windows: link statically so binaries run without MinGW's DLLs on PATH
# (e.g. when launched by lichess-bot). macOS doesn't support fully static linking.
ifeq ($(OS),Windows_NT)
LDFLAGS += -static
endif

SRC := bitboard.cpp board.cpp game.cpp move.cpp movetables.cpp evaluation.cpp search.cpp transposition.cpp
HEADERS := bitboard.h board.h game.h move.h movetables.h evaluation.h search.h transposition.h types.h

ENGINE_SRC := engine.cpp $(SRC)
PERFT_SRC := perft.cpp $(SRC)
TEST_SRC := testing/test_runner.cpp $(SRC)
BENCH_SRC := testing/bench.cpp $(SRC)

ENGINE_OBJ := $(ENGINE_SRC:.cpp=.o)
PERFT_OBJ := $(PERFT_SRC:.cpp=.o)
TEST_OBJ := $(TEST_SRC:.cpp=.o)
BENCH_OBJ := $(BENCH_SRC:.cpp=.o)

.PHONY: all clean engine perft tests bench

all: engine perft tests bench

engine: $(ENGINE_OBJ)
	$(CC) $(CXXFLAGS) $(LDFLAGS) -o engine $(ENGINE_OBJ)

perft: $(PERFT_OBJ)
	$(CC) $(CXXFLAGS) $(LDFLAGS) -o perft $(PERFT_OBJ)

tests: $(TEST_OBJ)
	$(CC) $(CXXFLAGS) $(LDFLAGS) -o tests $(TEST_OBJ)

bench: $(BENCH_OBJ)
	$(CC) $(CXXFLAGS) $(LDFLAGS) -o bench $(BENCH_OBJ)

%.o: %.cpp $(HEADERS)
	$(CC) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(ENGINE_OBJ) $(PERFT_OBJ) $(TEST_OBJ) $(BENCH_OBJ) engine perft tests bench


