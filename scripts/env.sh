#!/usr/bin/env bash
# VYGO — ambiente de build restaurável (sandbox reciclável).
# Uso: source /home/z/my-project/vygo/scripts/env.sh
export PATH="/home/z/tools/sysroot/usr/bin:/home/z/tools/glslang/usr/bin:/opt/xvimpp/bin:$PATH"
export LD_LIBRARY_PATH="/home/z/tools/sysroot/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# ICD Vulkan lavapipe para testes headless (se existir)
if [ -f /home/z/my-project/tools/vulkan-icd/lvp_icd.json ]; then
    export VK_ICD_FILENAMES=/home/z/my-project/tools/vulkan-icd/lvp_icd.json
elif [ -f /home/z/my-project/vygo/tools/vulkan-icd/lvp_icd.json ]; then
    export VK_ICD_FILENAMES=/home/z/my-project/vygo/tools/vulkan-icd/lvp_icd.json
fi
export JAVA_HOME="${JAVA_HOME:-$(dirname $(dirname $(readlink -f $(which java))))}"
# Android (Marco 5B)
export ANDROID_HOME="${ANDROID_HOME:-/home/z/android-sdk}"
export ANDROID_NDK_ROOT="${ANDROID_NDK_ROOT:-/home/z/android-ndk/android-ndk-r28b}"
