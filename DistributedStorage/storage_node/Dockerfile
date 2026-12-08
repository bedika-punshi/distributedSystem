# ---- deps: toolchain shared by the production build, tests and CI ----
FROM ubuntu:24.04 AS deps
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential clang cmake ninja-build pkg-config ca-certificates \
    libprotobuf-dev protobuf-compiler protobuf-compiler-grpc libgrpc++-dev \
    libclang-rt-18-dev llvm libssl-dev libsqlite3-dev libgtest-dev openssl \
 && rm -rf /var/lib/apt/lists/*

# ---- builder ----
FROM deps AS builder
WORKDIR /app
COPY . /app
# CMake generates the protobuf/gRPC code against the installed libraries
RUN cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=OFF && cmake --build build

# ---- runtime ----
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    libgrpc++1.51t64 libprotobuf32t64 libssl3t64 libsqlite3-0 ca-certificates \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=builder /app/build/grpc_server /app/build/node_server \
     /app/build/grpc_client_app /app/build/bench_client /app/
# Coordinator by default; storage nodes run ./node_server
CMD ["./grpc_server"]
