#!/bin/bash
set -e

# Android
./build.sh -t rk3576 -s Android -a arm64-v8a -b Release
./build.sh -t rk3576 -s Android -a armeabi-v7a -b Release

# Linux aarch64
./build.sh -t rk3576 -s Linux -a aarch64 -b Release

# Linux armhf
./build.sh -t rk3576 -s Linux -a armhf -b Release