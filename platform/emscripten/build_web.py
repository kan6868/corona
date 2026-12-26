#!/usr/bin/env python3
"""
Builds the Solar2D HTML5 engine (webtemplate.zip) with emsdk, on Windows, macOS or Linux.

Replaces gmake/build_template.sh + make: no make, no bash, no bin/mac tools. The source lists and compiler flags are
read from gmake/*.make, so those files stay the single list of sources.

    python build_web.py --emsdk "F:/Boco Kiddo Official/emsdk"             # build webtemplate.zip (Release)
    python build_web.py --emsdk ... --install "D:/solar2d_normal"         # + copy into the Simulator's Resources
    python build_web.py --emsdk ... --app path/to/project --out app.html  # build one app directly (for testing)
    python build_web.py --clean
    python build_web.py --emsdk ... --plugin path/libplugin_x.a            # link a native plugin into the engine

--plugin (repeatable) links a static library built with emcc into the engine and exports its luaopen_* functions,
which is how require() finds a C plugin in HTML5 builds (Rtt_EmscriptenCPluginLoader.cpp). In build.settings, leave
html5 out of that plugin's supportedPlatforms: the plugin is already in the engine.

Options: --config Release|Debug, --jobs N, --sdl 2|3 (default 3), --simd/--no-simd (default on), --verbose.
Without --emsdk, emcc must already be on PATH (run emsdk_env first) or EMSDK must be set.
Tested with emsdk 4.0.10 (needs 3.1.35 or newer for the link flags used here).
"""

import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))           # platform/emscripten
GMAKE = os.path.join(HERE, "gmake")
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))     # repository root
LUA_OUT = os.path.join(HERE, "lua")                         # generated .cpp from Lua (same place as before)
WINDOWS = os.name == "nt"

# Libraries in link order (same as gmake/build_app.sh). corona.make and socket.make are not linked there either.
LIBRARIES = ["ratatouille", "rtt", "Box2D", "lua", "png", "jpeg", "z", "lfs", "lpeg", "Renderer"]

JS_LIBRARIES = ["Rtt_PlatformWebAudioPlayer.js", "Rtt_EmscriptenPlatform.js", "Rtt_EmscriptenVideo.js"]

# Runtime functions the JS libraries and EM_ASM blocks use. Since emscripten 3.1.21 / 3.1.35 these are no longer
# part of the default runtime, and EXTRA_EXPORTED_RUNTIME_METHODS was removed in 4.0.6.
RUNTIME_METHODS = ["ccall", "cwrap", "UTF8ToString", "stringToUTF8", "lengthBytesUTF8", "getValue", "setValue",
                   "writeArrayToMemory"]
EXPORTED_FUNCTIONS = ["_main", "_malloc", "_free"]
PLUGIN_EXPORTS = []     # "_luaopen_..." of the --plugin libraries
SIMD_FLAGS = []         # ["-msimd128"] with --simd: same flag for every compile and for the link


def log(msg):
    print("[web] " + msg, flush=True)


def fail(msg):
    print("[web] ERROR: " + msg, file=sys.stderr, flush=True)
    sys.exit(1)


# ---------------------------------------------------------------------------------------------------------------------
# emsdk

def setup_emsdk(emsdk_dir):
    """Returns (env, emcc, empp, emar) ready to call with subprocess."""
    env = dict(os.environ)
    if emsdk_dir:
        emsdk_dir = os.path.abspath(emsdk_dir)
        emscripten = os.path.join(emsdk_dir, "upstream", "emscripten")
        if not os.path.isdir(emscripten):
            fail("no upstream/emscripten in %s: run 'emsdk install latest' and 'emsdk activate latest' there" % emsdk_dir)
        env["EMSDK"] = emsdk_dir
        config = os.path.join(emsdk_dir, ".emscripten")
        if os.path.isfile(config):
            env["EM_CONFIG"] = config
        extra = [emscripten, emsdk_dir]
        node_root = os.path.join(emsdk_dir, "node")
        if os.path.isdir(node_root):
            for name in sorted(os.listdir(node_root), reverse=True):
                bin_dir = os.path.join(node_root, name, "bin")
                if os.path.isdir(bin_dir):
                    extra.append(bin_dir)
                    break
        env["PATH"] = os.pathsep.join(extra + [env.get("PATH", "")])
    elif env.get("EMSDK") and not shutil.which("emcc", path=env.get("PATH")):
        return setup_emsdk(env["EMSDK"])

    # emcc.bat & co. run EMSDK_PYTHON, or "python" from PATH, which on Windows may be the Microsoft Store
    # placeholder. Use emsdk's own Python if it has one, else the Python running this script.
    if not env.get("EMSDK_PYTHON"):
        python = sys.executable
        python_root = os.path.join(env.get("EMSDK", ""), "python")
        if env.get("EMSDK") and os.path.isdir(python_root):
            for name in sorted(os.listdir(python_root), reverse=True):
                exe = os.path.join(python_root, name, "python.exe" if WINDOWS else "bin/python3")
                if os.path.isfile(exe):
                    python = exe
                    break
        env["EMSDK_PYTHON"] = python

    def tool(name):
        found = shutil.which(name + (".bat" if WINDOWS else ""), path=env["PATH"]) or shutil.which(name, path=env["PATH"])
        if not found:
            fail("%s not found. Pass --emsdk <emsdk folder> or run emsdk_env first" % name)
        return found

    emcc, empp, emar = tool("emcc"), tool("em++"), tool("emar")
    out = subprocess.run([emcc, "--version"], env=env, capture_output=True, text=True)
    if out.returncode != 0 or not out.stdout:
        fail("'%s --version' failed (EMSDK_PYTHON=%s):\n%s" % (emcc, env["EMSDK_PYTHON"], (out.stdout + out.stderr).strip()))
    version = out.stdout.splitlines()[0]
    log("emcc: " + version)
    m = re.search(r"(\d+)\.(\d+)\.(\d+)", version)
    if m and tuple(int(x) for x in m.groups()) < (3, 1, 35):
        fail("emscripten %s is too old for this script (needs 3.1.35+); use gmake/build_template.sh with emsdk 2.0.34" % m.group(0))
    return env, emcc, empp, emar


def run(cmd, env=None, cwd=None, verbose=False):
    if verbose:
        log(" ".join('"%s"' % c if " " in c else c for c in cmd))
    r = subprocess.run(cmd, env=env, cwd=cwd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        fail("command failed (%d): %s" % (r.returncode, " ".join(cmd[:3]) + " ..."))
    return r


# ---------------------------------------------------------------------------------------------------------------------
# Lua -> C++ (replaces lua2cpp.make + platform/android/ndk/lua_to_native.sh + bin/mac/lua2c.sh)

def lua_tools():
    """lua / luac from bin/<platform>; Solar2D's Lua writes 32-bit bytecode on every host, which the wasm build loads."""
    if WINDOWS:
        folder = os.path.join(ROOT, "bin", "win")
        lua, luac = os.path.join(folder, "lua.exe"), os.path.join(folder, "luac.exe")
    elif sys.platform == "darwin":
        folder = os.path.join(ROOT, "bin", "mac")
        lua, luac = os.path.join(folder, "lua"), os.path.join(folder, "luac")
    else:
        folder = os.path.join(ROOT, "bin", "linux")
        lua, luac = os.path.join(folder, "lua"), os.path.join(folder, "luac")
    override = os.environ.get("SOLAR2D_LUA_BIN")      # folder with lua + luac built from external/lua-5.1.3
    if override:
        folder = override
        lua = os.path.join(folder, "lua.exe" if WINDOWS else "lua")
        luac = os.path.join(folder, "luac.exe" if WINDOWS else "luac")
    for p in (lua, luac):
        if not os.path.isfile(p):
            fail("missing %s (set SOLAR2D_LUA_BIN to a folder with lua and luac built from external/lua-5.1.3)" % p)
    return folder, lua


def make_vars(text):
    """Very small make parser: joins continued lines."""
    return text.replace("\\\r\n", " ").replace("\\\n", " ")


def lua_sources():
    text = make_vars(open(os.path.join(GMAKE, "lua2cpp.make"), encoding="utf-8").read())
    m = re.search(r"^SRCS\s*=(.*)$", text, re.M)
    if not m:
        fail("SRCS not found in lua2cpp.make")
    srcs = []
    for token in m.group(1).split():
        token = token.replace("$(ROOT)", "../..")
        srcs.append(os.path.normpath(os.path.join(GMAKE, token)))
    m = re.search(r"^SOCKET_FILES\s*=(.*)$", text, re.M)
    sockets = m.group(1).split() if m else []
    return srcs, sockets


def newer(src, dst):
    return not os.path.isfile(dst) or os.path.getmtime(src) > os.path.getmtime(dst)


def generate_lua(config, jobs, verbose):
    bin_dir, lua = lua_tools()
    rcc = os.path.join(ROOT, "bin", "rcc.lua")
    lua2c = os.path.join(ROOT, "bin", "lua2c.lua")
    loop = os.path.join(ROOT, "external", "loop-2.3-beta", "lua")
    level = "RELEASE" if config == "Release" else "DEBUG"
    srcs, sockets = lua_sources()
    os.makedirs(os.path.join(LUA_OUT, "socket"), exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="solar2d_lua_")

    jobs_list = []
    for src in srcs:
        if not os.path.isfile(src):
            fail("Lua source missing: " + src)
        name = os.path.splitext(os.path.basename(src))[0]
        dst = os.path.join(LUA_OUT, name + ".cpp")
        if newer(src, dst):
            jobs_list.append(("cpp", src, name, dst))
    for name in sockets:
        src = os.path.join(ROOT, "external", "luasocket", "src", name + ".lua")
        dst = os.path.join(LUA_OUT, "socket", name + ".c")
        if newer(src, dst):
            jobs_list.append(("c", src, name, dst))

    def convert(job):
        kind, src, name, dst = job
        lu = os.path.join(tmp, kind + "_" + name + ".lu")
        run([lua, rcc, "-c", bin_dir, "-O" + level, "-o", lu, src], cwd=os.path.join(ROOT, "bin"), verbose=verbose)
        if kind == "cpp":
            run([lua, "-epackage.path=[[" + loop.replace("\\", "/") + "/?.lua]]", os.path.join(loop, "precompiler.constant.lua"),
                 "-d", os.path.dirname(dst), "-o", name, "-l", lu, "-n", "-m", "", name], cwd=os.path.join(ROOT, "bin"), verbose=verbose)
        else:
            run([lua, lua2c, lu, name, dst], cwd=os.path.join(ROOT, "bin"), verbose=verbose)
        return dst

    if jobs_list:
        log("Lua -> C++: %d file(s)" % len(jobs_list))
        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            list(pool.map(convert, jobs_list))
    shutil.rmtree(tmp, ignore_errors=True)

    # lua2cpp.make: ../lua/CoronaLibrary-lua.cpp is a copy of CoronaLibrary.cpp
    a, b = os.path.join(LUA_OUT, "CoronaLibrary.cpp"), os.path.join(LUA_OUT, "CoronaLibrary-lua.cpp")
    if os.path.isfile(a) and newer(a, b):
        shutil.copyfile(a, b)


# ---------------------------------------------------------------------------------------------------------------------
# Compiling the libraries (replaces make + gmake/*.make)

class Library:
    def __init__(self, name, config):
        self.name = name
        path = os.path.join(GMAKE, name + ".make")
        text = make_vars(open(path, encoding="utf-8").read())
        block = re.search(r"ifeq \(\$\(config\),%s\)(.*?)\nendif" % config, text, re.S)
        if not block:
            fail("%s.make has no %s configuration" % (name, config))
        block = block.group(1)
        self.defines = []
        self.includes = []
        for key, target in (("DEFINES", self.defines), ("INCLUDES", self.includes)):
            for m in re.finditer(r"^\s*%s\s*\+?=(.*)$" % key, block, re.M):
                target.extend(m.group(1).split())
        m = re.search(r"^\s*ALL_CFLAGS\s*\+?=.*\$\(ARCH\)(.*)$", block, re.M)
        self.cflags = m.group(1).split() if m else ["-O2"]
        m = re.search(r"^\s*ALL_CXXFLAGS\s*\+?=.*\$\(ALL_CFLAGS\)(.*)$", block, re.M)
        self.cxxflags = m.group(1).split() if m else []
        self.includes = ["-I" + os.path.normpath(os.path.join(GMAKE, i[2:])) if i.startswith("-I") else i for i in self.includes]
        # rules:  $(OBJDIR)/name.o: path   followed by a $(CC) or $(CXX) command
        self.sources = []
        for m in re.finditer(r"^\$\(OBJDIR\)/([^:\s]+)\.o:\s*(\S+)\s*\n((?:\t.*\n)+)", text, re.M):
            obj, src, cmds = m.group(1), m.group(2), m.group(3)
            lang = "c" if "$(CC)" in cmds and "$(CXX)" not in cmds else "c++"
            self.sources.append((obj, os.path.normpath(os.path.join(GMAKE, src)), lang))


def deps_newer(obj, dep_file):
    """True when the object is missing or older than any file listed in its .d file."""
    if not os.path.isfile(obj) or not os.path.isfile(dep_file):
        return True
    t = os.path.getmtime(obj)
    text = open(dep_file, encoding="utf-8", errors="replace").read().replace("\\\n", " ").replace("\\\r\n", " ")
    # "C:/path/x.o: C:/path/x.cpp C:/path/a.h": split after the target, not at the drive letter's colon
    m = re.search(r"\.o:\s", text)
    files = text[m.end():] if m else text
    for f in re.split(r"(?<!\\)\s+", files):
        f = f.replace("\\ ", " ").strip()
        if f and os.path.isfile(f) and os.path.getmtime(f) > t:
            return True
    return False


def build_libraries(env, emcc, empp, emar, config, jobs, sdl, verbose):
    # separate objects per SDL version and SIMD setting: switching --sdl / --simd must rebuild
    obj_root = os.path.join(GMAKE, "obj", "%s-sdl%d%s" % (config, sdl, "-simd" if SIMD_FLAGS else ""))
    sdl_flags = ["-sUSE_SDL=%d" % sdl, "-DRtt_SDL_MAJOR=%d" % sdl]
    archives = []
    tasks = []
    libs = [Library(n, config) for n in LIBRARIES]
    for lib in libs:
        lib.obj_dir = os.path.join(obj_root, lib.name)
        os.makedirs(lib.obj_dir, exist_ok=True)
        for obj, src, lang in lib.sources:
            if not os.path.isfile(src):
                fail("%s.make lists a missing source: %s" % (lib.name, src))
            out = os.path.join(lib.obj_dir, obj + ".o")
            dep = os.path.join(lib.obj_dir, obj + ".d")
            if deps_newer(out, dep):
                flags = lib.defines + lib.includes + lib.cflags + SIMD_FLAGS
                if lang == "c++":
                    # make passed CXXFLAGS="-s USE_SDL=2 -I hack_includes" to C++ only
                    flags = flags + sdl_flags + ["-I" + os.path.join(GMAKE, "hack_includes")] + lib.cxxflags
                cmd = [empp if lang == "c++" else emcc] + flags + ["-MMD", "-MF", dep, "-c", src, "-o", out]
                tasks.append((lib.name, src, cmd))

    if tasks:
        log("compiling %d file(s) with %d jobs" % (len(tasks), jobs))
        done = [0]
        errors = []

        def compile_one(task):
            name, src, cmd = task
            r = subprocess.run(cmd, env=env, capture_output=True, text=True)
            done[0] += 1
            if verbose or r.returncode != 0:
                sys.stdout.write("[%d/%d] %s %s\n" % (done[0], len(tasks), name, os.path.relpath(src, ROOT)))
            if r.returncode != 0:
                errors.append((src, r.stdout + r.stderr))
            elif done[0] % 50 == 0:
                log("  %d/%d" % (done[0], len(tasks)))
            return r.returncode

        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            list(pool.map(compile_one, tasks))
        if errors:
            for src, text in errors[:10]:
                sys.stderr.write("\n=== %s\n%s" % (src, text))
            fail("%d file(s) failed to compile" % len(errors))

    for lib in libs:
        archive = os.path.join(obj_root, "lib%s.a" % lib.name)
        objs = [os.path.join(lib.obj_dir, o + ".o") for o, _, _ in lib.sources]
        if not os.path.isfile(archive) or any(os.path.getmtime(o) > os.path.getmtime(archive) for o in objs):
            if os.path.isfile(archive):
                os.remove(archive)
            # response file: Windows command lines are limited to 32k characters
            rsp = archive + ".rsp"
            with open(rsp, "w", encoding="utf-8") as f:
                f.write("\n".join('"%s"' % o.replace("\\", "/") for o in objs))
            run([emar, "rcs", archive, "@" + rsp], env=env, verbose=verbose)
        archives.append(archive)
    return archives


# ---------------------------------------------------------------------------------------------------------------------
# Link + template

def link(env, emcc, archives, config, sdl, assets_dir, output_html, verbose):
    js_libs = []
    for js in JS_LIBRARIES:
        js_libs += ["--js-library", os.path.join(HERE, js)]
    flags = [
        "-O3" if config == "Release" else "-O0",
        "-sUSE_SDL=%d" % sdl,
    ] + SIMD_FLAGS + [
        "-sMAX_WEBGL_VERSION=2",                 # WebGL 2 when available (mipmaps for any texture size), else WebGL 1
        "-sALLOW_MEMORY_GROWTH=1",
        "-sINITIAL_MEMORY=128MB",
        "-sSTACK_SIZE=5MB",                      # emscripten 3.1.27 lowered the default from 5 MB to 64 KB
        "-sEXPORTED_RUNTIME_METHODS=" + ",".join(RUNTIME_METHODS),
        "-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE=" + ",".join("$" + m for m in RUNTIME_METHODS),
        "-sEXPORTED_FUNCTIONS=" + ",".join(EXPORTED_FUNCTIONS + PLUGIN_EXPORTS),
        "-lidbfs.js",
    ]
    if config != "Release":
        flags += ["-g", "-sASSERTIONS=1"]
    os.makedirs(os.path.dirname(os.path.abspath(output_html)), exist_ok=True)
    cmd = [emcc] + archives + flags + js_libs + ["--preload-file", assets_dir.replace("\\", "/") + "@/", "-o", output_html]
    log("linking " + os.path.basename(output_html))
    r = run(cmd, env=env, verbose=verbose)
    for line in (r.stdout + r.stderr).splitlines():
        if "warning" in line.lower():
            log(line)
    patch_load_package(os.path.splitext(output_html)[0] + ".js")


def patch_load_package(js_path):
    """Keeps the template usable by Simulators built with the old webPackageApp.lua.

    That version replaces the first "loadPackage(...)" in the .js with the app's file list. emscripten 3.1+ writes
    the declaration "function loadPackage(metadata)" before the call "loadPackage({...})", so the declaration was
    replaced instead: "Uncaught SyntaxError: Invalid destructuring assignment target" in the browser. The
    declaration is renamed so that the first "loadPackage(" is the call again; the fixed webPackageApp.lua
    (which looks for "loadPackage({") works either way."""
    with open(js_path, "r", encoding="utf-8") as f:
        src = f.read()
    decl = re.search(r"function\s+loadPackage\s*\(", src)
    calls = list(re.finditer(r"(?<![\w.$])loadPackage\s*\(\s*\{", src))
    if not decl or not calls or calls[-1].start() < decl.end():
        return  # old emscripten (call first) or an unexpected layout: leave it
    call = calls[-1]
    src = (src[:decl.start()] + "function loadPackage_(" + src[decl.end():call.start()]
           + "var loadPackage=loadPackage_;" + src[call.start():])
    if re.search(r"(?<![\w.$])loadPackage\s*\(", src).start() != src.find("var loadPackage=loadPackage_;") + len("var loadPackage=loadPackage_;"):
        fail("patch_load_package: another loadPackage( call comes first in " + js_path)
    with open(js_path, "w", encoding="utf-8") as f:
        f.write(src)


def plugin_exports(env, library, verbose):
    """luaopen_* functions defined in a plugin library, read with emnm (or emsdk's llvm-nm)."""
    nm = shutil.which("emnm" + (".bat" if WINDOWS else ""), path=env["PATH"]) or shutil.which("emnm", path=env["PATH"])
    if not nm and env.get("EMSDK"):
        for c in ("llvm-nm.exe", "llvm-nm"):
            p = os.path.join(env["EMSDK"], "upstream", "bin", c)
            if os.path.isfile(p):
                nm = p
                break
    if not nm:
        fail("emnm / llvm-nm not found to read %s; pass --plugin-export luaopen_<name> instead" % library)
    r = run([nm, "--defined-only", library], env=env, verbose=verbose)
    names = sorted(set(re.findall(r"\b[TW]\s+(luaopen_\w+)", r.stdout)))
    if not names:
        fail("no luaopen_* function in " + library)
    return names


def build_template(env, emcc, archives, config, sdl, verbose):
    work = os.path.join(GMAKE, "webtemplate_build")
    shutil.rmtree(work, ignore_errors=True)
    assets = os.path.join(GMAKE, "assetsFolder")
    shutil.rmtree(assets, ignore_errors=True)
    os.makedirs(os.path.join(assets, "CORONA_FOLDER_PLACEHOLDER"))
    open(os.path.join(assets, "CORONA_FILE_PLACEHOLDER"), "w").close()
    open(os.path.join(assets, "CORONA_FOLDER_PLACEHOLDER", "zzz"), "w").close()

    link(env, emcc, archives, config, sdl, assets, os.path.join(work, "coronaHtml5App.html"), verbose)
    shutil.rmtree(assets, ignore_errors=True)

    # same layout as gmake/build_template.sh
    html = os.path.join(work, "html")
    os.makedirs(html)
    for name in ("coronaHtml5App.js", "coronaHtml5App.wasm"):
        shutil.move(os.path.join(work, name), os.path.join(html, name))
    for name in ("coronaHtml5App.html", "coronaHtml5App.data"):
        p = os.path.join(work, name)
        if os.path.isfile(p):
            os.remove(p)
    tw = os.path.join(GMAKE, "template.webapp")
    shutil.copyfile(os.path.join(tw, "emscripten.html"), os.path.join(html, "index.html"))
    shutil.copyfile(os.path.join(tw, "emscripten-debug.html"), os.path.join(html, "index-debug.html"))
    shutil.copyfile(os.path.join(tw, "emscripten-nosplash.html"), os.path.join(html, "index-nosplash.html"))
    shutil.copytree(os.path.join(tw, "fbinstant"), os.path.join(work, "fbinstant"))
    res = os.path.join(work, "res_widget")
    os.makedirs(res)
    widget = os.path.join(ROOT, "subrepos", "widget")
    themes = [f for f in os.listdir(widget) if f.startswith("widget_theme_") and f.endswith(".png")] if os.path.isdir(widget) else []
    if not themes:
        fail("no widget_theme_*.png in subrepos/widget (git submodule update --init subrepos/widget)")
    for f in themes:
        shutil.copyfile(os.path.join(widget, f), os.path.join(res, f))

    out_zip = os.path.join(HERE, "webtemplate.zip")
    if os.path.isfile(out_zip):
        os.remove(out_zip)
    with zipfile.ZipFile(out_zip, "w", zipfile.ZIP_DEFLATED) as z:
        for folder, _, files in os.walk(work):
            for f in files:
                full = os.path.join(folder, f)
                z.write(full, os.path.relpath(full, work).replace("\\", "/"))
    log("-> " + out_zip)
    return out_zip


def install(out_zip, simulator):
    """Windows: <Simulator>/Resources/webtemplate.zip (webPackageApp.lua reads CORONA_PATH/Resources).
    macOS: Corona Simulator.app/Contents/Resources/webtemplate.zip."""
    candidates = [os.path.join(simulator, "Resources"), os.path.join(simulator, "Contents", "Resources"), simulator]
    target_dir = next((c for c in candidates if os.path.isdir(c)), None)
    if not target_dir:
        fail("no Resources folder in " + simulator)
    target = os.path.join(target_dir, "webtemplate.zip")
    if os.path.isfile(target):
        backup = target + ".orig"
        if not os.path.isfile(backup):
            shutil.copyfile(target, backup)
            log("kept the original as " + backup)
    shutil.copyfile(out_zip, target)
    log("installed -> " + target)


def build_app(env, emcc, archives, config, sdl, project, output_html, verbose):
    """Test build of one project (like gmake/build_app.sh). Lua files are copied as source: the Simulator's
    HTML5 build compiles them into resource.car; here main.lua is loaded from source."""
    if not os.path.isfile(os.path.join(project, "main.lua")):
        fail("no main.lua in " + project)
    link(env, emcc, archives, config, sdl, os.path.abspath(project), output_html, verbose)
    log("-> " + output_html + "  (serve the folder over http, e.g. python -m http.server)")


def clean():
    for p in (os.path.join(GMAKE, "obj"), os.path.join(GMAKE, "webtemplate_build"), os.path.join(GMAKE, "assetsFolder"), LUA_OUT):
        shutil.rmtree(p, ignore_errors=True)
    log("removed obj/, webtemplate_build/ and the generated lua/ sources")


def main():
    p = argparse.ArgumentParser(description="Build the Solar2D HTML5 engine with emsdk (Windows, macOS, Linux).")
    p.add_argument("--emsdk", help="emsdk folder (default: emcc on PATH or EMSDK)")
    p.add_argument("--config", default="Release", choices=["Release", "Debug"])
    p.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2)))
    p.add_argument("--sdl", type=int, default=3, choices=[2, 3], help="SDL major version (default 3)")
    p.add_argument("--simd", action=argparse.BooleanOptionalAction, default=True,
                   help="WebAssembly SIMD (-msimd128) for every compile and the link (default on; --no-simd to disable)")
    p.add_argument("--install", metavar="SIMULATOR_DIR", help="copy webtemplate.zip into this Simulator's Resources")
    p.add_argument("--app", metavar="PROJECT_DIR", help="build one project directly instead of the template")
    p.add_argument("--out", default="app/index.html", help="output .html for --app")
    p.add_argument("--plugin", action="append", default=[], metavar="LIB.a",
                   help="link a native plugin library into the engine (repeatable)")
    p.add_argument("--plugin-export", action="append", default=[], metavar="luaopen_NAME",
                   help="luaopen function to export when emnm cannot read the --plugin library")
    p.add_argument("--clean", action="store_true")
    p.add_argument("--verbose", action="store_true")
    a = p.parse_args()

    if a.clean:
        clean()
        return
    start = time.time()
    if a.simd:
        SIMD_FLAGS.append("-msimd128")
    env, emcc, empp, emar = setup_emsdk(a.emsdk)
    log("SDL %d, SIMD %s, %s" % (a.sdl, "on" if a.simd else "off", a.config))
    generate_lua(a.config, a.jobs, a.verbose)
    archives = build_libraries(env, emcc, empp, emar, a.config, a.jobs, a.sdl, a.verbose)
    for lib in a.plugin:
        lib = os.path.abspath(lib)
        if not os.path.isfile(lib):
            fail("--plugin: no file " + lib)
        names = a.plugin_export if a.plugin_export else plugin_exports(env, lib, a.verbose)
        log("plugin %s: %s" % (os.path.basename(lib), ", ".join(names)))
        PLUGIN_EXPORTS.extend("_" + n for n in names if "_" + n not in PLUGIN_EXPORTS)
        archives = [lib] + archives
    if a.app:
        build_app(env, emcc, archives, a.config, a.sdl, a.app, a.out, a.verbose)
    else:
        out_zip = build_template(env, emcc, archives, a.config, a.sdl, a.verbose)
        if a.install:
            install(out_zip, a.install)
    log("done in %.0f s" % (time.time() - start))


if __name__ == "__main__":
    main()
