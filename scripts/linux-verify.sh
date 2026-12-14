#!/usr/bin/env bash
# Linux 검증 (Docker 등 깨끗한 Ubuntu 24.04 에서): GCC 14 (PACKAGE 모드 — 잠금 파일의 Axiontela 릴리스) +
# Clang 19 ASan/UBSan · TSan (SOURCE 모드 — Clang 18 은 libstdc++ 14 의 std::expected 를 못 씀). 결과는 $OUT (기본 /out) 에 로그로 남긴다.
#   docker run --rm -v <Navoryta>:/src/Navoryta:ro -v <Axiontela>:/src/Axiontela:ro -v <out>:/out ubuntu:24.04 \
#          bash /src/Navoryta/scripts/linux-verify.sh [gcc|asan|tsan|all]
set -uo pipefail
WHAT="${1:-all}"
OUT="${OUT:-/out}"
mkdir -p "$OUT"
export DEBIAN_FRONTEND=noninteractive
if ! command -v ninja >/dev/null; then
    apt-get update -qq -o Acquire::Retries=3 >/dev/null
    apt-get install -y -qq --no-install-recommends -o Acquire::Retries=3 \
        ca-certificates cmake ninja-build gcc-14 g++-14 clang-19 libclang-rt-19-dev git >/dev/null
fi
cmake --version | head -1 | tee "$OUT/toolchain.txt"
g++-14 --version | head -1 | tee -a "$OUT/toolchain.txt"
clang++-19 --version | head -1 | tee -a "$OUT/toolchain.txt"
uname -m | tee -a "$OUT/toolchain.txt"

# 소스는 읽기 전용으로 마운트 — 빌드 트리는 컨테이너 안에
rm -rf /work && mkdir -p /work && cp -r /src/Navoryta /work/Navoryta && rm -rf /work/Navoryta/build /work/Navoryta/dist
cd /work/Navoryta
status=0

run() { # name, configure args...
    local name="$1"; shift
    echo "=== $name ===" | tee "$OUT/$name.log"
    { cmake "$@" && cmake --build "build/$name-b" --config "$CFG" -j"${JOBS:-8}" &&
      ctest --test-dir "build/$name-b" -C "$CFG" --output-on-failure -j4 $CTEST_EXTRA; } >>"$OUT/$name.log" 2>&1
    local rc=$?
    tail -40 "$OUT/$name.log"
    echo "$name exit=$rc" | tee -a "$OUT/summary.txt"
    [ $rc -eq 0 ] || status=1
}

if [ "$WHAT" = gcc ] || [ "$WHAT" = all ]; then
    CFG=Release CTEST_EXTRA="" run linux-gcc-release -S . -B build/linux-gcc-release-b -G "Ninja Multi-Config" \
        -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DNAVORYTA_WARNINGS_AS_ERRORS=ON -DNAVORYTA_INSTALL=ON
    CFG=Debug CTEST_EXTRA="-E Stress" run linux-gcc-debug -S . -B build/linux-gcc-debug-b -G "Ninja Multi-Config" \
        -DCMAKE_C_COMPILER=gcc-14 -DCMAKE_CXX_COMPILER=g++-14 -DNAVORYTA_WARNINGS_AS_ERRORS=ON
    if [ -d build/linux-gcc-release-b ]; then
        cmake -DBUILD_DIR=build/linux-gcc-release-b -DPLATFORM=linux-x64-gnu -DOUT_DIR=/work/dist -DCONFIGS="Debug;Release" \
            -P tools/package.cmake >"$OUT/package.log" 2>&1; echo "package exit=$?" | tee -a "$OUT/summary.txt"
        cmake -DBUILD_DIR=build/linux-gcc-release-b -DCONFIG=Release -P tools/test_consumer.cmake >"$OUT/consumer.log" 2>&1
        echo "consumer exit=$?" | tee -a "$OUT/summary.txt"
        a=$(ls /work/dist/*.tar.gz | head -1)
        cmake -DBUILD_DIR=build/linux-gcc-release-b -DCONFIG=Release -DARCHIVE="$a" -P tools/test_consumer.cmake \
            >"$OUT/consumer-archive.log" 2>&1; echo "consumer-archive exit=$?" | tee -a "$OUT/summary.txt"
        cp /work/dist/*.tar.gz /work/dist/*.sha256 "$OUT/" 2>/dev/null
        b=$(find build/linux-gcc-release-b/bin -name navoryta_bench -path '*Release*' | head -1)
        [ -n "$b" ] && "$b" --quick --json "$OUT/bench-linux-x64-gnu-quick.json" >"$OUT/bench-quick.txt" 2>&1
        d=$(find build/linux-gcc-release-b/bin -name navoryta_test_Deterministic -path '*Release*' | head -1)
        [ -n "$d" ] && "$d" | grep 'determinism hash' | tee "$OUT/determinism-linux-x64-gnu.txt"
    fi
fi
if [ "$WHAT" = asan ] || [ "$WHAT" = all ]; then
    export ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
    CFG=Debug CTEST_EXTRA="" run linux-clang-asan -S . -B build/linux-clang-asan-b -G "Ninja Multi-Config" \
        -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19 -DNAVORYTA_ENABLE_SANITIZERS=ON \
        -DNAVORYTA_AXIONTELA_MODE=SOURCE -DNAVORYTA_AXIONTELA_SOURCE_DIR=/src/Axiontela -DNAVORYTA_BUILD_BENCHMARKS=OFF \
        -DNAVORYTA_WARNINGS_AS_ERRORS=ON -DNAVORYTA_BUILD_FUZZERS=ON
fi
if [ "$WHAT" = tsan ] || [ "$WHAT" = all ]; then
    export TSAN_OPTIONS=halt_on_error=1
    CFG=Debug CTEST_EXTRA="" run linux-clang-tsan -S . -B build/linux-clang-tsan-b -G "Ninja Multi-Config" \
        -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19 -DNAVORYTA_ENABLE_TSAN=ON \
        -DNAVORYTA_AXIONTELA_MODE=SOURCE -DNAVORYTA_AXIONTELA_SOURCE_DIR=/src/Axiontela -DNAVORYTA_BUILD_BENCHMARKS=OFF \
        -DNAVORYTA_WARNINGS_AS_ERRORS=ON
fi
exit $status
