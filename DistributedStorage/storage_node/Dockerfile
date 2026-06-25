FROM ubuntu:22.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive
ENV PKG_CONFIG_PATH=/usr/lib/pkgconfig:/usr/local/lib/pkgconfig

RUN apt-get update && apt-get install -y \
    build-essential \
    pkg-config \
    libprotobuf-dev \
    protobuf-compiler \
    libgrpc++-dev \
    libgrpc-dev \
    protobuf-compiler-grpc \
    libssl-dev \
    cmake \
    git \
    ca-certificates \
    clang \
    sed \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY . /app

# Regenerate protobuf and gRPC files to match the local protobuf/gRPC libraries
RUN protoc -Iproto --cpp_out=grpc --grpc_out=grpc --plugin=protoc-gen-grpc=/usr/bin/grpc_cpp_plugin proto/storage.proto

# Compile the gRPC server
RUN make clean && make server

# Runtime stage
FROM ubuntu:22.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y \
    libgrpc++1 \
    libssl3 \
    ca-certificates \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY --from=builder /app/grpc_server /app/

EXPOSE 50051

CMD ["./grpc_server"]
