#!/bin/bash


TARGET_ARCH="$1"

if [ x"${TARGET_ARCH}" != x"aarch64" ]  &&  [ x"${TARGET_ARCH}" != x"armhf" ]
then
      echo "Pleast select target platform: rk356x or rk3588"
      echo "Usage: $0 rk356x|rk3588"
      exit 1
fi


if [ x"${TARGET_ARCH}" == x"aarch64" ]
then
GCC_COMPILER_PATH=/home/lb/work/projects/prebuild/gcc-linaro-6.3.1-2017.05-x86_64_aarch64-linux-gnu/bin/aarch64-linux-gnu
export C_COMPILER=${GCC_COMPILER_PATH}-gcc
export CXX_COMPILER=${GCC_COMPILER_PATH}-g++
fi


if [ x"${TARGET_ARCH}" == x"armhf" ]
then
GCC_COMPILER_PATH=/home/lb/work/projects/prebuild/gcc-linaro-6.3.1-2017.05-x86_64_arm-linux-gnueabihf/bin/arm-linux-gnueabihf
export C_COMPILER=${GCC_COMPILER_PATH}-gcc
export CXX_COMPILER=${GCC_COMPILER_PATH}-g++
fi
