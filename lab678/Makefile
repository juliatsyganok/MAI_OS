CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O2
LIBS = -lzmq -pthread

all: controller worker

controller: controller.cpp common.h
	$(CXX) $(CXXFLAGS) controller.cpp -o controller $(LIBS)

worker: worker.cpp common.h
	$(CXX) $(CXXFLAGS) worker.cpp -o worker $(LIBS)

clean:
	rm -f controller worker

.PHONY: all clean