# ==============================================================================
# Makefile for the Simple Shell Project (C++20 Version)
# ==============================================================================

# Variables
# CXX is the C++ compiler (g++ is standard on Linux/CSIL)
CXX = g++

# CXXFLAGS are the compiler flags
# -std=c++20: Enables C++20 features
# -Wall: Turns on all common warnings
# -Wextra: Turns on extra warnings (highly recommended for robust code)
# -Werror: Treats all warnings as errors (good practice for required standards)
# -g: Includes debugging symbols (useful for gdb)
CXXFLAGS = -std=c++20 -Wall -Wextra -Werror -g

# The final executable name
TARGET = simple_shell

# The source file
SRC = shell.cpp

# The object file (not strictly necessary for a single file, but good practice)
OBJ = $(SRC:.cpp=.o)

# ------------------------------------------------------------------------------
# Default Target: build
# ------------------------------------------------------------------------------
.PHONY: all clean

all: $(TARGET)

# Rule to link the object file into the final executable
$(TARGET): $(OBJ)
	@echo "Linking $@"
	$(CXX) $(CXXFLAGS) -o $@ $^

# Rule to compile the C++ source file into an object file
# The $@ is the target name (shell.o)
# The $< is the first dependency (shell.cpp)
$(OBJ): $(SRC)
	@echo "Compiling $<"
	$(CXX) $(CXXFLAGS) -c $< -o $@

# ------------------------------------------------------------------------------
# Phony Targets
# ------------------------------------------------------------------------------

# clean: Removes generated files
clean:
	@echo "Cleaning project files..."
	rm -f $(TARGET) $(OBJ)