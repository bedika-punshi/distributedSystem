CXX = clang++
CXXFLAGS = -std=c++17

server: main.cpp Server.cpp StorageNode.cpp Coordinator.cpp
	$(CXX) $(CXXFLAGS) main.cpp Server.cpp StorageNode.cpp Coordinator.cpp -o server

clean:
	rm -f server