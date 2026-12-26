#!/bin/bash
set -eu
root=$HOME/Games/MidtownMadness
glslangValidator -V --target-env vulkan1.2 lighting.comp -o "$root/lighting.spv"
g++ -std=c++17 -O2 -Ibuild/vk/usr/include lighting.cpp -lvulkan -o "$root/lighting"
cd "$root"
VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json ./lighting test
