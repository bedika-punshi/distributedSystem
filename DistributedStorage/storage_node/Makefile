CXX = clang++

CXXFLAGS = -std=c++17 \
$(shell pkg-config --cflags grpc++) \
$(shell pkg-config --cflags protobuf)

LIBS = \
$(shell pkg-config --libs grpc++) \
$(shell pkg-config --libs protobuf)

server:
	$(CXX) $(CXXFLAGS) \
	grpc_server.cpp \
	grpc/StorageServiceImpl.cpp \
	grpc/storage.pb.cc \
	grpc/storage.grpc.pb.cc \
	Server.cpp \
	StorageNode.cpp \
	Coordinator.cpp \
	HashRing.cpp \
	HeartbeatManager.cpp \
	LRUCache.cpp \
	ChecksumManager.cpp \
	MetadataManager.cpp \
	StatsManager.cpp \
	$(LIBS) \
	-o grpc_server

client:
	$(CXX) $(CXXFLAGS) \
	grpc_client_main.cpp \
	grpc_client/StorageClient.cpp \
	grpc/storage.pb.cc \
	grpc/storage.grpc.pb.cc \
	MetadataManager.cpp \
	$(LIBS) \
	-o grpc_client_app

clean:
	rm -f grpc_server
	rm -f grpc_client_app