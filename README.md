# ccminer

Based on Christian Buchner's &amp; Christian H.'s CUDA project
based on the Fork by tpruvot@github with X14,X15,X17,WHIRL,Blake256 and LYRA2 support , and some others, check the [README.txt](README.txt)
Reforked and optimized by sp-hash@github and KlausT@github 

* KlausT:
    Sorry, no donation address. Maybe next year.
* tpruvot:
    BTC donation address: 1AJdfCpLWPNoAMDfHF1wD5y8VgKSSTHxPo

A part of the recent algos were originally written by [djm34](https://github.com/djm34).

This variant was tested and built with Visual Studio 2015 on Windows 10

## Source code dependencies

* Jansson
* OpenSSL (prebuilt for win)
* Curl (prebuilt for win)
* pthreads (prebuilt for win)

This fork contains these libraries for x64 Windows.

## RainbowMiner edition

The revision is the upstream version plus xN (`RBM_EDITION` in miner.h, shown in the start banner). Every revision is one git tag (`v8.26x4`), and all CUDA variants of a revision are built from that commit.

Windows build: `build-win.ps1` (Visual Studio with the v142 toolset and the CUDA toolkits), output in `Release\x64-cuda<version>`. It builds the CUDA 12.8 and 11.8 variants; the CUDA 11.6 and 11.4 binaries stay at 8.26x3.

### 8.26x5

* fix a heap overflow at every start: the thread table was one entry too short for the monitor thread, which could end in a random crash, mostly within the first seconds or at a pool reconnect
* Stratum: fix a double free when a rejected subscribe is retried and the retry fails
* Stratum: the socket lock was released twice in stratum_connect

### 8.26x4

* Neoscrypt: a default intensity that does not fit into the free memory of the card is reduced instead of ending in "out of memory" (8 GB RTX 30 cards, RTX 2080)
* new CUDA 12.8 variant with native code for RTX 50 cards (sm_120)
* CUDA 10.2 variant dropped, CUDA 11.6 and 11.4 stay at 8.26x3
* Fugue256 and X11 SIMD-512 no longer use texture references, which CUDA 12 removed
* one source tree for all CUDA variants: the toolkit is a build parameter (`CudaVersion`)
