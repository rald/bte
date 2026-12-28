CXX      = g++
CXXFLAGS = -O2 -Wall -Wextra
LDFLAGS  = -luser32 -lkernel32 -ladvapi32
TARGET   = bte.exe
SRC      = bte.cpp

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) -o $(TARGET) $(SRC) $(LDFLAGS)

run: $(TARGET)
	./$(TARGET)

clean:
	-del /Q $(TARGET) 2>NUL || rm -f $(TARGET)
