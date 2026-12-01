#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
wget -O stb_image.h https://raw.githubusercontent.com/nothings/stb/master/stb_image.h
wget -O tiny_obj_loader.h https://raw.githubusercontent.com/tinyobjloader/tinyobjloader/release/tiny_obj_loader.h
wget -O miniaudio.h https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h
