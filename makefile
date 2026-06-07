CXX      ?= g++
CXXFLAGS += -std=c++20 -fcoroutines -Wall -O2

TARGET    = server
SRCS      = main.cpp webserver.cpp http_connect.cpp timer.cpp logger.cpp threadpool.cpp coro.cpp
OBJS      = $(SRCS:.cpp=.o)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) -o $@ $^ $(CXXFLAGS)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET)
