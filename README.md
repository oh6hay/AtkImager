# AtkImager

This is a horrible live disk imager for Windows. The code is AI generated.

## How to build

install vcpkg, and obtain zlib as a static win64 library. Then modify the
project properties to statically link the zlib.lib

## Running

To image the first physical disk, run a netcat listener

```
nc -lvp 1337 | pv > disk0.gz
```

then start AtkImager

```
.\AtkImager.exe disk \\.\physicaldrive0 192.168.42.42 1337 comp
```

and receive a gzipped disk. Substitute `comp` with `nocomp` to disable compression.

