#!/bin/sh
# Builds a Solar2D C/C++ plugin for HTML5. Run without arguments to see the options.
# Run "source emsdk_env.sh" of Emscripten SDK 2.0.34 in the same terminal first.
exec "${EMSDK_PYTHON:-python3}" "$(dirname "$0")/build_plugin.py" "$@"
