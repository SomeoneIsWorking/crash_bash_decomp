#!/bin/sh
# Makes the renderer's shaders for Vulkan and Metal from gfx.vert and gfx.frag, the sun's map's from shadow.vert and shadow.frag, and the
# remaster's glow's from post.vert and post.frag, and its light on the whole picture's from light.vert and light.frag, as
# the C headers gfx.c includes: SPIR-V for Vulkan (gfx_vert.h, gfx_frag.h), and MSL for Metal made from that by SPIRV-Cross
# (gfx_vert_msl.h, gfx_frag_msl.h), whose entry points it calls main0. Run it in the port's Linux container after changing them:
# tools/dl sh port/platform/shaders/make.sh
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

for name in gfx shadow post light; do
for stage in vert frag; do
    glslangValidator -V --vn "${name}_${stage}_spv" -o "${name}_${stage}.h" "$name.${stage}"
    glslangValidator -V -o "$tmp/$name.$stage.spv" "$name.$stage"
    spirv-cross --msl --output "$tmp/$name.$stage.metal" "$tmp/$name.$stage.spv"
    {
        echo "/* $name.$stage as MSL, made by make.sh with SPIRV-Cross from its SPIR-V */"
        echo "static const char ${name}_${stage}_msl[] ="
        sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/    "/' -e 's/$/\\n"/' "$tmp/$name.$stage.metal"
        echo "    ;"
    } > "${name}_${stage}_msl.h"
done
done
