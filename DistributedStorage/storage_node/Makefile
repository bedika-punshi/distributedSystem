CXX = clang++
CXXFLAGS = -std=c++17

server: main.cpp Server.cpp StorageNode.cpp Coordinator.cpp HashRing.cpp HeartbeatManager.cpp LRUCache.cpp ChecksumManager.cpp
	$(CXX) $(CXXFLAGS) main.cpp Server.cpp StorageNode.cpp Coordinator.cpp HashRing.cpp HeartbeatManager.cpp LRUCache.cpp ChecksumManager.cpp -o server

clean:
	rm -f server