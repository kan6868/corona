# Build test app & quick setup

## Setting up
1. download [emscripten](http://emscripten.org) & unpack it
2. run `emsdk update`, `emsdk install latest` and `emsdk activate latest`

## Building test app

- from `platform/emscripten/gmake` run:
  * `./build_test.sh` to build `platform/test/assets2` with reasonable debug output
  * `./build_test.sh Release` to build reasonably sized `platform/test/assets2` 
  * use `build_app.sh` to build other apps

## Building Template
```
cd gmake
./build_template.sh
```
See script for details

Works on macOS and Linux. Outside of macOS a C compiler for the host is needed too.
- `-nc` keeps object files from the previous build
- `-np` skips the engine for apps with C/C++ plugins, for a faster build
- `-d` makes debug build

Lua is built with link-time optimization, the rest of the engine with `-O2`. LTO for the whole engine makes the download
about 6% bigger and doesn't make it faster. `SOLAR2D_LTO=0 ./build_template.sh` disables it for Lua too.
Optimization level is set with `make OPTIMIZE=-O3`.

## WebGL 2

Apps run on WebGL 2, or on WebGL 1 in browsers without it. Shaders written for WebGL 1 work in both. To stay with WebGL 1:

```lua
settings = { web = { backend = "gles2" } }
```

## C/C++ plugins
See [plugin/README.md](plugin/README.md)

## Troubleshooting

- most issues can be fixed with adding/removing files in `rtt.gmake`
- `lua/*.cpp` are actually have to be updated sometimes, for not just copy them from generated files on mac or something
- if getting "duplicated `vprintf`, remove `Rtt_VLogException` implementation because it's defined as latter

