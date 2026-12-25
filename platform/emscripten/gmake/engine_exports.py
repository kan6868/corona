#!/usr/bin/env python3
"""Lists what the plugin-capable engine offers to C/C++ plugins. Used by build_app.sh.

    engine_exports.py exports LIBS_DIR OUTPUT.json          before linking: value for -s EXPORTED_FUNCTIONS=@OUTPUT.json
    engine_exports.py symbols ENGINE.js ENGINE.wasm OUTPUT  after linking: symbol names for plugin/build_plugin.py
"""

import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PLUGIN_DIR = os.path.join(HERE, '..', 'plugin')

# Used by the code Emscripten generates for setjmp/longjmp and C++ exceptions, and by its JavaScript library
# A plugin must not have own copies of these: JavaScript code only sets the ones of the engine
RUNTIME = ['malloc', 'free', 'saveSetjmp', 'testSetjmp', 'setThrew', '__THREW__', '__threwValue', 'emscripten_longjmp',
           'emscripten_builtin_malloc', 'emscripten_builtin_free']


def write_exports(libs_dir, output):
    names = set(RUNTIME)

    with open(os.path.join(PLUGIN_DIR, 'libc-exports.txt')) as f:
        for line in f:
            names.update(line.split('#')[0].split())

    # Everything public in Lua and Corona C API. Addresses are dashes in a library built with -flto.
    libs = [os.path.join(libs_dir, name) for name in ('liblua.a', 'librtt.a')]
    text = subprocess.check_output([shutil.which('emnm'), '--defined-only'] + libs, stderr=subprocess.DEVNULL).decode()
    api = set(re.findall(r'^[0-9a-f-]+ T ((?:lua_|luaL_|Corona)\w+)$', text, re.MULTILINE))
    if 'lua_pushstring' not in api or 'CoronaLuaNewRef' not in api:
        sys.exit('ERROR: failed to read Lua and Corona API from ' + libs_dir)
    names.update(api)

    with open(output, 'w') as f:
        json.dump(['_main'] + sorted('_' + name for name in names), f)


def write_symbols(js, wasm, output):
    sys.path.insert(0, PLUGIN_DIR)
    from build_plugin import Wasm

    names = set(name for name in Wasm(wasm).exports if '$' not in name)
    with open(js, encoding='utf-8') as f:
        text = f.read()
    # What JavaScript gives to WebAssembly...
    table = re.search(r'\basmLibraryArg\s*=\s*{(.*?)}', text, re.DOTALL).group(1)
    names.update(re.findall(r'["\']?([\w$]+)["\']?\s*:', table))
    # ...and what CoronaCPluginJSFunctions() publishes for plugins
    table = re.search(r'\bCoronaCPluginJSFunctions\s*=\s*function\s*\(\)\s*{(.*?)}', text, re.DOTALL).group(1)
    names.update(re.findall(r'=\s*_(\w+)', table))
    # internal C++ functions, different in every build
    names = set(name for name in names if not name.startswith('_Z'))
    with open(output, 'w', newline='\n') as f:
        f.write('\n'.join(sorted(names)) + '\n')


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'exports':
        write_exports(*sys.argv[2:])
    elif len(sys.argv) == 5 and sys.argv[1] == 'symbols':
        write_symbols(*sys.argv[2:])
    else:
        sys.exit(__doc__)
