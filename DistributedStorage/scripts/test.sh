#!/usr/bin/env bash
# Build and run the C++ tests in the same Ubuntu container production uses.
#   scripts/test.sh            release build
#   scripts/test.sh asan       AddressSanitizer + LeakSanitizer + UBSan
#   scripts/test.sh tsan       ThreadSanitizer
# Extra arguments go to ctest, e.g. scripts/test.sh tsan -R Coordinator
#
# TSan skips the GrpcTest suite: Ubuntu's gRPC library is not built with TSan, so
# its internal synchronisation is invisible and every call is reported as a
# race. Suppressing those reports would hide real ones, because all our handlers
# run on gRPC threads. The coordinator, with all its threads and locks, is
# covered by CoordinatorTest, which does not use gRPC.
set -euo pipefail
cd "$(dirname "$0")/.."

mode="${1:-release}"; shift || true
tests=()
case "$mode" in
  release) flags=(-DCMAKE_BUILD_TYPE=Release) ;;
  asan)    flags=(-DCMAKE_BUILD_TYPE=Debug -DSANITIZE=address,undefined -DCMAKE_CXX_COMPILER=clang++) ;;
  tsan)    flags=(-DCMAKE_BUILD_TYPE=Debug -DSANITIZE=thread -DCMAKE_CXX_COMPILER=clang++)
           tests=(-E '^GrpcTest') ;;
  *) echo "usage: $0 [release|asan|tsan] [ctest args]" >&2; exit 2 ;;
esac

docker build -q --target deps -t blobstore-deps storage_node >/dev/null
# TSan needs ASLR off (setarch -R), which Docker's seccomp profile forbids.
docker run --rm --security-opt seccomp=unconfined \
  -v "$PWD/storage_node:/src:ro" -v "blobstore-build-$mode:/build" \
  -e UBSAN_OPTIONS="halt_on_error=1 print_stacktrace=1" \
  blobstore-deps setarch -R bash -c '
    set -e
    n=$1; shift
    cmake -S /src -B /build -G Ninja "${@:1:n}" >/dev/null
    shift "$n"
    cmake --build /build
    ctest --test-dir /build --output-on-failure --timeout 180 "$@"
  ' _ "${#flags[@]}" "${flags[@]}" ${tests[@]+"${tests[@]}"} "$@"
