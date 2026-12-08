#!/usr/bin/env bash
# Build and run the C++ tests in the same Ubuntu container CI and production use.
#   scripts/test.sh            release build
#   scripts/test.sh tsan       ThreadSanitizer
#   scripts/test.sh asan       AddressSanitizer + UndefinedBehaviorSanitizer
# Extra arguments go to ctest, e.g. scripts/test.sh tsan -R Coordinator
set -euo pipefail
cd "$(dirname "$0")/.."

mode="${1:-release}"; shift || true
case "$mode" in
  release) flags=(-DCMAKE_BUILD_TYPE=Release) ;;
  tsan)    flags=(-DCMAKE_BUILD_TYPE=Debug -DSANITIZE=thread -DCMAKE_CXX_COMPILER=clang++) ;;
  asan)    flags=(-DCMAKE_BUILD_TYPE=Debug -DSANITIZE=address,undefined -DCMAKE_CXX_COMPILER=clang++) ;;
  *) echo "usage: $0 [release|tsan|asan] [ctest args]" >&2; exit 2 ;;
esac

docker build -q --target deps -t blobstore-deps storage_node >/dev/null
# The ASLR setting TSan needs cannot be changed without seccomp=unconfined.
docker run --rm --security-opt seccomp=unconfined \
  -v "$PWD/storage_node:/src:ro" -v "blobstore-build-$mode:/build" \
  -e TSAN_OPTIONS="halt_on_error=0 exitcode=66 second_deadlock_stack=1 suppressions=/src/tests/tsan.supp" \
  -e ASAN_OPTIONS="detect_leaks=1" -e UBSAN_OPTIONS="halt_on_error=1 print_stacktrace=1" \
  blobstore-deps setarch -R bash -c '
    cmake -S /src -B /build -G Ninja "${@:2:$1}" >/dev/null
    shift $(( $1 + 1 ))
    cmake --build /build && ctest --test-dir /build --output-on-failure "$@"
  ' _ "${#flags[@]}" "${flags[@]}" "$@"
