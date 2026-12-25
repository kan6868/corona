#!/usr/bin/env python3
"""Prepares files of a Corona project for build_app.sh. Replaces bin/mac/CopyResources.sh and bin/mac/car outside of macOS.

    copy_resources.py CONFIG PROJECT_DIR OUTPUT_DIR LUAC
"""

import os
import shutil
import struct
import subprocess
import sys


def u32(value):
    return struct.pack('<I', value)


def padded(data, size=None):
    size = len(data) if size is None else size
    return data.ljust((size + 3) & ~3, b'\0')


def write_car(path, entries):
    """The format is described in librtt/Rtt_Archive.cpp"""
    contents_size = 4 + sum(12 + len(padded(name, len(name) + 1)) for name, _ in entries)
    offset = 4 + 8 + contents_size
    contents, body = u32(len(entries)), b''
    for name, data in entries:
        contents += u32(1) + u32(offset + len(body)) + u32(len(name)) + padded(name, len(name) + 1)
        data_padded = padded(data)
        body += u32(2) + u32(4 + len(data_padded)) + u32(len(data)) + data_padded
    with open(path, 'wb') as f:
        f.write(b'rac\x01' + u32(1) + u32(contents_size) + contents + body + u32(0xFFFFFFFF) + u32(0))


def main(config, project, output, luac):
    entries = []
    for folder, folders, files in os.walk(project):
        folders[:] = sorted(name for name in folders if not name.startswith('.'))
        relative = os.path.relpath(folder, project)
        relative = '' if relative == '.' else relative
        os.makedirs(os.path.join(output, relative), exist_ok=True)
        for name in sorted(files):
            source = os.path.join(folder, name)
            if name.startswith('.') or name == 'build.settings':
                continue
            if not name.endswith('.lua'):
                shutil.copyfile(source, os.path.join(output, relative, name))
                continue
            # scripts/menu.lua becomes scripts.menu.lu
            module = os.path.join(relative, name)[:-4].replace(os.sep, '.') + '.lu'
            compiled = os.path.join(output, module)
            strip = ['-s'] if config.lower() != 'debug' else []
            if subprocess.call([luac] + strip + ['-o', compiled, source]) != 0:
                sys.exit(1)
            with open(compiled, 'rb') as f:
                entries.append((module.encode('utf-8'), f.read()))
            os.remove(compiled)
    if entries:
        write_car(os.path.join(output, 'resource.car'), entries)


if __name__ == '__main__':
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(*sys.argv[1:])
