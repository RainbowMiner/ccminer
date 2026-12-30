#!/bin/bash
# Builds the Linux x64 release of ccminer, one binary per CUDA toolkit.
#
#   ./build-linux.sh              -> CUDA 12.8 and 11.8, one after the other
#   ./build-linux.sh 11.8         -> one variant
#   ./build-linux.sh 12.8 11.6    -> several variants
#
# Output: Release/linux-cuda<version>/ccminer (plus configure.log and make.log)
#
# Needs docker and git, nothing else: every variant is built in the CUDA devel
# image of NVIDIA for Ubuntu 20.04, so the binary runs on glibc 2.31 and newer
# and no toolkit has to be installed. The image of a version can be overridden,
# e.g. CUDA_IMAGE_11_6=nvidia/cuda:11.6.2-devel-ubuntu20.04
#
# The committed HEAD is built, not the working tree: the source is exported
# without line ending conversion, so this also works from a Windows checkout
# that is reached through WSL.

set -e
cd "$(dirname "$0")"

VERSIONS=("$@")
[ ${#VERSIONS[@]} -eq 0 ] && VERSIONS=(12.8 11.8)

command -v docker >/dev/null || { echo "docker not found" >&2; exit 1; }

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

git -c core.autocrlf=false -c core.eol=lf archive --format=tar -o "$TMP/src.tar" HEAD
echo "== source: $(git rev-parse --short HEAD)"

# true if version $1 is at least $2
version_ge() { [ "$(printf '%s\n%s\n' "$2" "$1" | sort -V | head -n 1)" = "$2" ]; }

FAILED=()

for V in "${VERSIONS[@]}"; do
    VAR="CUDA_IMAGE_${V//./_}"
    IMAGE="${!VAR}"
    if [ -z "$IMAGE" ]; then
        case "$V" in
            12.8) IMAGE="nvidia/cuda:12.8.1-devel-ubuntu20.04" ;;
            *)    IMAGE="nvidia/cuda:$V.0-devel-ubuntu20.04" ;;
        esac
    fi

    # GPU architectures on top of the base list in Makefile.am
    ARCH_NEW=""
    version_ge "$V" 11.8 && ARCH_NEW="-gencode=arch=compute_89,code=sm_89"
    version_ge "$V" 12.8 && ARCH_NEW="$ARCH_NEW -gencode=arch=compute_120,code=sm_120"

    OUT="Release/linux-cuda$V"
    rm -rf "$OUT"
    mkdir -p "$OUT"

    echo "== CUDA $V ($IMAGE)"
    if docker run --rm -i \
        -v "$TMP/src.tar":/src.tar:ro -v "$(pwd)/$OUT":/out \
        -e ARCH_NEW="$ARCH_NEW" -e OWNER="$(id -u):$(id -g)" \
        "$IMAGE" bash -s <<'INNER'
set -e
trap 'chown -R "$OWNER" /out' EXIT
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq build-essential automake autoconf libtool pkg-config libcurl4-openssl-dev libjansson-dev libssl-dev >/dev/null 2>&1
mkdir /build && cd /build && tar xf /src.tar
chmod +x autogen.sh configure.sh
nvcc --version | tail -n 1
gcc --version | head -n 1
./autogen.sh >/out/configure.log 2>&1 || { tail -n 30 /out/configure.log; exit 1; }
./configure.sh >>/out/configure.log 2>&1 || { tail -n 30 /out/configure.log; exit 1; }
make -j"$(nproc)" "NVCC_ARCH_NEW=$ARCH_NEW" >/out/make.log 2>&1 || { tail -n 60 /out/make.log; exit 1; }
cp ccminer /out/ccminer
INNER
    then
        echo "== CUDA $V: $OUT/ccminer"
    else
        echo "!! CUDA $V: build failed, see $OUT/make.log" >&2
        FAILED+=("$V")
    fi
done

if [ ${#FAILED[@]} -gt 0 ]; then
    echo "!! Failed: ${FAILED[*]}" >&2
    exit 1
fi
