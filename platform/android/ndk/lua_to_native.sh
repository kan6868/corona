#!/bin/bash

# See https://sites.google.com/a/anscamobile.com/dev/home/corona-specs/init-lua

path=$(dirname "$0")

# Save optional module name
if [ "$1" == "-m" ]
then
	MODULE_NAME="$2"
	shift 2
else
	MODULE_NAME=""
fi

if [ -z "$1" -o -z "$2" ]
then
        echo "USAGE: $0 [-m modulename] file.lua dstDir"
        exit 0
fi

SRC_DIR=$(dirname "$1")
SRCFILE=$(basename "$1")

# Remove extension
SRCNAME=$(basename -s .lua "$SRCFILE")

DST_DIR="$2"

case "$BUILD_CONFIG" in
	RELEASE)
		LUA_BUILD_TYPE=RELEASE
		;;
	*)
		LUA_BUILD_TYPE=DEBUG
		;;
esac

# Canonicalize paths
pushd "$path" > /dev/null
dir=$(pwd)
path=$dir
popd > /dev/null

pushd "$SRC_DIR" > /dev/null
dir=$(pwd)
SRC_DIR=$dir
popd > /dev/null

pushd "$DST_DIR" > /dev/null
dir=$(pwd)
DST_DIR=$dir
popd > /dev/null

SRC_PATH="$SRC_DIR/$SRCFILE"

# If the Lua is newer than the CPP, compile it
if [ "$SRC_PATH" -nt "$DST_DIR/$SRCNAME.cpp" ]
then
	TEMP_DIR=/tmp/$$
	mkdir $TEMP_DIR

	echo "Compiling $SRC_PATH to $DST_DIR/$SRCNAME.cpp"
	pushd "$path/../../../bin" > /dev/null

	# Directory holding the lua/luac that can run on this machine. Defaults to the macOS binaries.
	# Set SOLAR2D_HOST_LUA_DIR to an absolute path to build on another OS.
	HOST_LUA_DIR="${SOLAR2D_HOST_LUA_DIR:-mac}"

	LU_PATH=$TEMP_DIR/$SRCNAME.lu
	"$HOST_LUA_DIR/lua" rcc.lua -c "$HOST_LUA_DIR" -O$LUA_BUILD_TYPE -o "$LU_PATH" "$SRC_PATH"

	"$HOST_LUA_DIR/lua" -epackage.path="[[../external/loop-2.3-beta/lua/?.lua]]" ../external/loop-2.3-beta/lua/precompiler.constant.lua -d "$DST_DIR" -o "$SRCNAME" -l "$LU_PATH" -n -m "$MODULE_NAME" "$SRCNAME"

	popd > /dev/null

	rm -r "$TEMP_DIR"
fi
