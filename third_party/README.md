# Single-header dependencies

Download the three official upstream headers from the project root:

```bash
mkdir -p third_party
wget -O third_party/stb_image.h https://raw.githubusercontent.com/nothings/stb/master/stb_image.h
wget -O third_party/tiny_obj_loader.h https://raw.githubusercontent.com/tinyobjloader/tinyobjloader/release/tiny_obj_loader.h
wget -O third_party/miniaudio.h https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h
```

Or run `bash third_party/download_deps.sh`. The implementation macros live only in
`third_party/libs_impl.cpp`. Do not copy those macros into any other `.cpp` file.

Upstream: https://github.com/nothings/stb, https://github.com/tinyobjloader/tinyobjloader,
and https://github.com/mackron/miniaudio.
