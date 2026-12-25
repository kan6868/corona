#!/usr/bin/env python3
"""Builds a Solar2D C/C++ plugin for HTML5: compiles the sources into <plugin_name>.wasm.

    build_plugin plugin.name source.c [source.cpp ...] [options]

Needs an activated Emscripten SDK of the same version the web template was built with.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
EMSCRIPTEN_VERSION = '2.0.34'
# Provided by the loader for every plugin
LOADER_SYMBOLS = {'memory', '__indirect_function_table', '__memory_base', '__table_base', '__stack_pointer'}


def fail(message):
    print('ERROR: ' + message, file=sys.stderr)
    sys.exit(1)


def tool(name):
    path = shutil.which(name)
    if not path:
        fail("'%s' is not found. Install Emscripten SDK %s and run emsdk_env first." % (name, EMSCRIPTEN_VERSION))
    return path


def run(command, verbose):
    if verbose:
        print(' '.join(command))
    if subprocess.call(command) != 0:
        fail('command failed: ' + ' '.join(command))


class Wasm:
    """Reads names of imports and exports of a WebAssembly module"""

    def __init__(self, path):
        with open(path, 'rb') as f:
            self.data = f.read()
        self.pos = 8
        self.imports = []
        self.exports = []
        while self.pos < len(self.data):
            section = self.data[self.pos]
            self.pos += 1
            size = self.leb()
            end = self.pos + size
            if section == 2:
                self.read_imports()
            elif section == 7:
                self.exports = [self.read_export() for _ in range(self.leb())]
            self.pos = end

    def leb(self):
        result = shift = 0
        while True:
            byte = self.data[self.pos]
            self.pos += 1
            result |= (byte & 0x7f) << shift
            shift += 7
            if not byte & 0x80:
                return result

    def string(self):
        size = self.leb()
        self.pos += size
        return self.data[self.pos - size:self.pos].decode('utf-8')

    def limits(self):
        if self.leb() & 1:
            self.leb()
        self.leb()

    def read_imports(self):
        for _ in range(self.leb()):
            module, name, kind = self.string(), self.string(), self.leb()
            if kind == 0:       # function
                self.leb()
            elif kind == 1:     # table
                self.leb()
                self.limits()
            elif kind == 2:     # memory
                self.limits()
            elif kind == 3:     # global
                self.pos += 2
            elif kind == 4:     # tag
                self.leb()
                self.leb()
            self.imports.append((module, name))

    def read_export(self):
        name = self.string()
        self.leb()
        self.leb()
        return name


class ObjectFile:
    """Makes symbols of an object file private: everything what is defined there, except one function.

    The linker lets other modules replace inline and template functions of a side module (they are "weak"), so calls
    of them go through JavaScript, or worse, end up in the engine or in another plugin. C++ standard library is full
    of such functions. There is no linker flag against it, but it is just a few bits in the symbol table.
    """

    WEAK, LOCAL, HIDDEN, UNDEFINED, EXPORTED, EXPLICIT_NAME = 0x01, 0x02, 0x04, 0x10, 0x20, 0x40

    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.data = bytearray(f.read())
        self.pos = 0

    def leb(self):
        result = shift = 0
        while True:
            byte = self.data[self.pos]
            self.pos += 1
            result |= (byte & 0x7f) << shift
            shift += 7
            if not byte & 0x80:
                return result

    def string(self):
        size = self.leb()
        self.pos += size
        return bytes(self.data[self.pos - size:self.pos])

    def make_private(self, keep):
        self.pos = 8
        while self.pos < len(self.data):
            section = self.leb()
            end = self.leb()
            end += self.pos
            if section == 0 and self.string() == b'linking':
                self.leb()      # version
                while self.pos < end:
                    kind = self.leb()
                    next_pos = self.leb()
                    next_pos += self.pos
                    if kind == 8:
                        self.symbol_table(keep.encode())
                    self.pos = next_pos
            self.pos = end
        with open(self.path, 'wb') as f:
            f.write(self.data)

    def symbol_table(self, keep):
        for _ in range(self.leb()):
            kind = self.leb()
            flags_pos = self.pos
            flags = self.leb()
            undefined = flags & self.UNDEFINED
            name = b''
            if kind == 1:       # data: name, then segment, offset and size
                name = self.string()
                for _ in range(0 if undefined else 3):
                    self.leb()
            else:
                self.leb()
                if kind != 3 and (not undefined or flags & self.EXPLICIT_NAME):
                    name = self.string()
            if kind != 3 and not undefined and not flags & self.LOCAL and name != keep:
                self.data[flags_pos] = self.data[flags_pos] & ~(self.WEAK | self.EXPORTED) | self.HIDDEN


def check_version(emcc):
    text = subprocess.run([emcc, '--version'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout.decode('utf-8', 'replace')
    match = re.search(r'\b(\d+\.\d+\.\d+)\b', text)
    version = match.group(1) if match else 'unknown'
    if version != EMSCRIPTEN_VERSION:
        print('WARNING: the engine is built with Emscripten %s, this is %s. The plugin may fail to load.' % (EMSCRIPTEN_VERSION, version))


def check_symbols(path, symbols_path, open_function):
    wasm = Wasm(path)
    if open_function not in wasm.exports:
        fail("%s() is not found. The sources have to define it as 'CORONA_EXPORT int %s( lua_State *L )'." % (open_function, open_function))
    if not os.path.isfile(symbols_path):
        print("WARNING: %s is not found, can't check that the engine has everything the plugin needs" % symbols_path)
        return
    with open(symbols_path) as f:
        known = set(f.read().split()) | LOADER_SYMBOLS | set(wasm.exports)
    generated = re.compile(r'^(invoke_|__cxa_find_matching_catch_)')
    missing = sorted({name for _, name in wasm.imports if name not in known and not generated.match(name)})
    if missing:
        os.remove(path)
        fail('the engine does not provide:\n    ' + '\n    '.join(missing) +
             "\nAdd the missing library to the sources. If it is a C library function, it can be added to libc-exports.txt,"
             "\nbut then the plugin only works with a web template that is rebuilt after that.")


def main():
    parser = argparse.ArgumentParser(prog='build_plugin', description='Builds a Solar2D C/C++ plugin for HTML5.')
    parser.add_argument('name', help='what is passed to require(), for example plugin.name')
    parser.add_argument('sources', nargs='+', help='.c, .cc, .cpp, .cxx, .o and .a files')
    parser.add_argument('-o', '--output', default='.', help='output directory (default: current directory)')
    parser.add_argument('-I', dest='includes', action='append', default=[], metavar='DIR', help='add include directory')
    parser.add_argument('-D', dest='defines', action='append', default=[], metavar='NAME[=VALUE]', help='add macro definition')
    parser.add_argument('--flag', action='append', default=[], metavar='FLAG', help='pass a flag to the compiler, for example --flag=-std=c++17')
    parser.add_argument('--exceptions', action='store_true', help='support C++ try/catch (makes the plugin bigger and slower)')
    parser.add_argument('--debug', action='store_true', help='keep function names and do not optimize')
    parser.add_argument('--package', action='store_true', help='also create data.tgz to put into Solar2DPlugins/<publisher>/<plugin>/web')
    parser.add_argument('--symbols', default=os.path.join(HERE, 'engine-symbols.txt'), help='list of what the engine provides')
    parser.add_argument('-v', '--verbose', action='store_true', help='print commands')
    args = parser.parse_args()

    emcc, empp = tool('emcc'), tool('em++')
    check_version(emcc)

    module = args.name.replace('.', '_')
    open_function = 'luaopen_' + module
    optimize = ['-O0', '-g2'] if args.debug else ['-O2']
    exceptions = ['-fexceptions'] if args.exceptions else []

    flags = ['-fPIC', '-fvisibility=hidden', '-DRtt_EMSCRIPTEN_ENV'] + optimize + exceptions
    if not args.debug:
        flags.append('-DNDEBUG')
    flags += ['-I' + d for d in args.includes]
    flags += ['-I' + os.path.join(ROOT, *d) for d in (('librtt', 'Corona'), ('librtt',), ('external', 'lua-5.1.3', 'src'))]
    flags += ['-D' + d for d in args.defines] + args.flag

    os.makedirs(args.output, exist_ok=True)
    output = os.path.join(args.output, module + '.wasm')
    temp = tempfile.mkdtemp(prefix='solar2d-plugin-')
    try:
        objects = []
        cpp = False
        for index, source in enumerate(args.sources):
            if not os.path.isfile(source):
                fail("'%s' is not found" % source)
            ext = os.path.splitext(source)[1].lower()
            if ext in ('.o', '.a'):
                objects.append(source)
                cpp = True      # can't tell
                continue
            if ext not in ('.c', '.cc', '.cpp', '.cxx'):
                fail("don't know how to compile '%s'" % source)
            cpp = cpp or ext != '.c'
            obj = os.path.join(temp, '%d_%s.o' % (index, os.path.basename(source)))
            print('Compiling ' + source)
            run([emcc if ext == '.c' else empp] + flags + ['-c', source, '-o', obj], args.verbose)
            objects.append(obj)

        # The C library comes from the engine. The C++ library is linked into the plugin, only the parts it uses.
        # It keeps the engine small.
        libraries = []
        if cpp:
            suffix = '' if args.exceptions else '-noexcept'
            libraries = ['libc++' + suffix, 'libc++abi' + suffix]
            run([tool('embuilder'), 'build'] + libraries + ['--pic'], args.verbose)
            cache = subprocess.check_output([tool('em-config'), 'CACHE']).decode().strip()
            folder = os.path.join(cache, 'sysroot', 'lib', 'wasm32-emscripten', 'pic')
            libraries = [os.path.join(folder, name + '.a') for name in libraries]

        merged = os.path.join(temp, 'plugin.o')
        run([empp, '-r', '-Wno-emcc'] + objects + libraries + ['-o', merged], args.verbose)
        ObjectFile(merged).make_private(open_function)

        print('Linking ' + output)
        run([empp, merged] + optimize + exceptions +
            ['-s', 'ASSERTIONS=0', '-s', 'SIDE_MODULE=2', '-s', 'EXPORTED_FUNCTIONS=_' + open_function, '-o', output], args.verbose)
    finally:
        shutil.rmtree(temp, ignore_errors=True)

    check_symbols(output, args.symbols, open_function)
    print('Created %s (%d KB)' % (output, (os.path.getsize(output) + 1023) // 1024))

    if args.package:
        package = os.path.join(args.output, 'data.tgz')
        with tarfile.open(package, 'w:gz') as archive:
            archive.add(output, arcname=os.path.basename(output))
        print('Created ' + package)


if __name__ == '__main__':
    main()
