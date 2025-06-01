#!/bin/bash
source ~/.profile
# TARGET_SOC="$1"
TARGET_SOC="rk3576"
UPDATE_LIB="$1"

# if [ x"${TARGET_SOC}" != x"rk356x" ]  &&  [ x"${TARGET_SOC}" != x"rk3588" ]
# then
#       echo "Pleast select target platform: rk356x or rk3588"
#       echo "Usage: $0 rk356x|rk3588"
#       exit 1
# fi

INSTALL_PATH="build/install"
adb shell logcat -c 
if [ x"${UPDATE_LIB}" == x"1" ]
then
adb push ${INSTALL_PATH}/bin/Android/${TARGET_SOC}/arm64-v8a/ebook_demo /vendor/bin/
adb push ${INSTALL_PATH}/lib/Android/${TARGET_SOC}/arm64-v8a/libebook.so /vendor/lib64/
fi

adb shell "ebook_demo -i 1280x720+0+0:1280x720@NV12 -m +mode=13 -f /data/in0w1280-h720-nv12.bin  -c 1"
adb shell logcat -d

