# C/C++ plugins for HTML5

A plugin is compiled to a WebAssembly side module, `plugin_name.wasm`, and packaged with the app like any other file.
The engine loads it when the app starts, and `require "plugin.name"` calls `luaopen_plugin_name()` in it.
The same C/C++ sources work on the other platforms.

## Build a plugin

1. Install [Emscripten SDK](https://github.com/emscripten-core/emsdk) **2.0.34**, the version the engine is built with:

   ```
   emsdk install 2.0.34
   emsdk activate 2.0.34
   emsdk_env
   ```

2. Compile the sources (`build_plugin.sh` on macOS and Linux):

   ```
   build_plugin.bat plugin.samplec samples\c\plugin_samplec.c
   ```

   Useful options: `-I` and `-D`, `-o` output directory, `--exceptions` for C++ `try`/`catch`, `--debug`,
   `--flag=-std=c++17` to pass anything else to the compiler, `--package` to create `data.tgz`.

3. Put the result where the build finds it, either
   * next to `main.lua`, as `plugin_samplec.wasm` or `plugin/samplec.wasm`, or
   * as a regular plugin: `Solar2DPlugins/<publisherId>/plugin.samplec/web/data.tgz` with an entry in `build.settings`.

`samples/app` checks both sample plugins and shows the results.

## What a plugin can use

* Lua and Corona C API (`lua_*`, `luaL_*`, `Corona*`)
* C library functions listed in `libc-exports.txt`, `setjmp`/`longjmp`
* C++ standard library, RTTI, and exceptions with `--exceptions`
* OpenGL ES 2 functions; the engine's context is current while Lua code runs
* `emscripten_run_script`, `emscripten_run_script_int`, `emscripten_run_script_string`, `emscripten_get_now`

`build_plugin` compares the result with `engine-symbols.txt` and names everything the engine doesn't have.

Not supported: `EM_ASM` and `EM_JS` (use `emscripten_run_script*`), threads, Emscripten ports, and side modules which
depend on other side modules (link the libraries into the plugin instead).

## How it works

* `gmake/build_template.sh` builds two engines into `webtemplate.zip`. `html` is the regular one. `html-plugins` is linked
  with `MAIN_MODULE=2` and is bigger. `webPackageApp.lua` takes `html-plugins` only if the app has a side module in it,
  so apps without C/C++ plugins don't change.
* Browsers don't let large modules compile synchronously, and `require()` is synchronous. So `main()` compiles all the
  side modules first and starts the app when they are ready. See `Rtt_EmscriptenCPluginLoader.js`.
* A plugin that fails to load doesn't stop the app. The reason is in the console and in the error of `require()`.
* `gmake/engine_exports.py` tells the linker what to keep for plugins: Lua and Corona API are read from the libraries,
  C functions from `libc-exports.txt`. After changing them, rebuild the template and all the engines in use.
* Functions linked into the engine as `luaopen_*` are still found first, as before.
