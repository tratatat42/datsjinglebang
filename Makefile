CXX = g++
CXXFLAGS = -std=c++20 -Wall -O3 -DCPPHTTPLIB_OPENSSL_SUPPORT -I/opt/homebrew/opt/openssl@3/include -I./src/third_party/rewind_viewer/
CXXFLAGS += -Wno-deprecated-declarations -Wno-format-security
LDFLAGS = -lssl -lcrypto -lpthread -L/opt/homebrew/opt/openssl@3/lib -lclsocket -L./src/third_party/rewind_viewer/clsocket

TARGET = src/main
LIBCLSOCKET = src/third_party/rewind_viewer/clsocket/libclsocket.a

.PHONY: all

all: $(TARGET)

CLSOCKET_DIR = src/third_party/rewind_viewer/clsocket
CLSOCKET_SRCS = $(wildcard $(CLSOCKET_DIR)/*.cpp)
CLSOCKET_OBJS = $(CLSOCKET_SRCS:.cpp=.o)

$(CLSOCKET_DIR)/%.o: $(CLSOCKET_DIR)/%.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(LIBCLSOCKET): $(CLSOCKET_OBJS)
	libtool -static -o $@ $(CLSOCKET_OBJS)

$(TARGET): src/main.cpp $(LIBCLSOCKET)
	$(CXX) $(CXXFLAGS) -o $@ $< $(LDFLAGS)

build: $(TARGET)

run: build
	./$(TARGET)

test: build
	killall -9 $(TARGET) || true
	./$(TARGET) --round antprotocol-final-2 --turn 1 --iter 300 --rewind_port 9111

clean:
	rm -f $(TARGET)
