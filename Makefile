CXX      = g++
WINDRES  = windres
CXXFLAGS = -std=c++11 -O2 -Wall -Wextra -mwindows
LDFLAGS  = -mwindows -lcomdlg32 -lgdi32 -luser32

TARGET   = bte.exe
SRC      = bte.cpp
RC_SRC   = bte.rc
RC_OBJ   = bte_res.o

all: $(TARGET)

$(TARGET): $(SRC) $(RC_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $(SRC) $(RC_OBJ) $(LDFLAGS)

$(RC_OBJ): $(RC_SRC) icon.ico
	$(WINDRES) -i $(RC_SRC) -O coff -o $@

clean:
	rm -f $(TARGET) $(RC_OBJ)

.PHONY: all clean
