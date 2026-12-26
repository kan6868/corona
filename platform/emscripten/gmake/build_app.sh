#!/bin/bash

# print "\t" as tab, the same way /bin/sh does on macOS
shopt -s xpg_echo

path=$(dirname "$0")
CORONA_PROJECT_DIR=$1
OUTPUT_HTML=$2
CONFIG=$3
BIN_DIR=$path/../../../bin/mac

# -----------------------------------------------------------------------------

#
# Prints usage
# 
usage() {
	echo ""
	echo "USAGE: $0 CORONA_PROJECT_DIR [OUTPUT_HTML [CONFIG]]"
	echo ""
	echo "Set SOLAR2D_PLUGIN_ENGINE=1 to build the engine that can load C/C++ plugins (see ../plugin/README.md)"
	exit 255
}

#
# Checks exit value for error
# 
checkError() {
	if [ $? -ne 0 ]
	then
		echo "Exiting due to errors (above)"
		exit 233
	fi
}

# -----------------------------------------------------------------------------

if [ ! -d "$CORONA_PROJECT_DIR" ]
then
	usage
fi

# -----------------------------------------------------------------------------

# 
# Canonicalize relative paths to absolute paths
# 
pushd $path > /dev/null
dir=`pwd`
path=$dir
popd > /dev/null

pushd $CORONA_PROJECT_DIR > /dev/null
dir=`pwd`
CORONA_PROJECT_DIR=$dir
popd > /dev/null

# -----------------------------------------------------------------------------

echo "Using following settings:"

if which emcc >/dev/null; then
    echo "\t Emscripten path = '$(dirname "$(which emcc)")'"
else
	echo "\t ERROR: Unable to find EMSCRIPTEN_ROOT."
	exit 200
fi

if [ -z "$CONFIG" ]
then
	CONFIG=Debug
fi
echo "\t Configuration = '$CONFIG'"

# The engine able to load C/C++ plugins at run time has to be compiled as position independent code,
# so its object files are kept separately.
OBJROOT=obj
MAKE_CFLAGS=
if [ -n "$SOLAR2D_PLUGIN_ENGINE" ]
then
	OBJROOT=obj/plugins
	MAKE_CFLAGS=-fPIC
	echo "\t Engine = with C/C++ plugins support"
fi
LIB_DIR=$OBJROOT/$CONFIG

JOBS=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)

CC_FLAGS=-g
LUA2C_CONFIGURATION="DEBUG"
if [ "$CONFIG" = "Release" ]
then
	CC_FLAGS=-O2
	LUA2C_CONFIGURATION="RELEASE"
fi
echo "\t CC flags = '$CC_FLAGS'"

if [ -z "$OUTPUT_HTML" ]
then
	OUTPUT_HTML=a.html
fi
echo "\t Output = '$OUTPUT_HTML'"

# Create output directory
mkdir -p `dirname "$OUTPUT_HTML"`

if [ -z "$TMP_DIR" ]
then
	TMP_DIR=`mktemp -d /tmp/CoronaWeb-XXXXXXXX`
	checkError
fi
echo "\t Tmp dir = '$TMP_DIR'"

# -----------------------------------------------------------------------------

pushd $path > /dev/null

	echo " "
	echo "Building Corona libraries:"

	echo '\t' make -j$JOBS AR=emar CC=emcc CXX=em++ verbose=1 config="$CONFIG" OBJROOT="$OBJROOT" CFLAGS="$MAKE_CFLAGS" CXXFLAGS="-s USE_SDL=2"
	make -j$JOBS AR=emar CC=emcc CXX=em++ verbose=1 config="$CONFIG" OBJROOT="$OBJROOT" CFLAGS="$MAKE_CFLAGS" CXXFLAGS="-s USE_SDL=2 -I\"$path/hack_includes\""
	checkError

	echo " "
	echo "Copying project files:"
	if [ "$(uname -s)" != "Darwin" ]
	then
		"${EMSDK_PYTHON:-python3}" copy_resources.py "$CONFIG" "$CORONA_PROJECT_DIR" "$TMP_DIR" obj/host/luac
		checkError
	else
		BIN_DIR=$path/../../../bin/mac
		echo '\t' "$BIN_DIR/CopyResources.sh" $CONFIG "$CORONA_PROJECT_DIR" "$TMP_DIR" "$BIN_DIR"
		"$BIN_DIR/CopyResources.sh" $CONFIG "$CORONA_PROJECT_DIR" "$TMP_DIR" --preserve "$BIN_DIR"
		checkError

		if [[ -n $(find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu") ]]
		then
			echo " "
			echo "Generate resource.car:"
			find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu" | "$path"/../../../bin/mac/car -f - "$TMP_DIR/resource.car"
			checkError
			find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu" -print0 | xargs -0 rm -f 
			checkError
		else
			echo "Skipping .car"
		fi
	fi

	echo " "
	echo "Building HTML:"
	LINK_FLAGS=(
		"$LIB_DIR"/libratatouille.a "$LIB_DIR"/librtt.a "$LIB_DIR"/libBox2D.a "$LIB_DIR"/liblua.a "$LIB_DIR"/libpng.a
		"$LIB_DIR"/libjpeg.a "$LIB_DIR"/libz.a "$LIB_DIR"/liblfs.a "$LIB_DIR"/liblpeg.a "$LIB_DIR"/libRenderer.a
		$CC_FLAGS
		-s "EXTRA_EXPORTED_RUNTIME_METHODS=['ccall','cwrap']"
		-O3
		-s USE_SDL=2
		-s ALLOW_MEMORY_GROWTH=1
		-s INITIAL_MEMORY=128MB
		-s MAX_WEBGL_VERSION=2
		--js-library ../Rtt_PlatformWebAudioPlayer.js
		--js-library ../Rtt_EmscriptenPlatform.js
		--js-library ../Rtt_EmscriptenVideo.js
		--js-library ../Rtt_EmscriptenCPluginLoader.js
		-lidbfs.js
		--preload-file "$TMP_DIR"@/
	)
	if [ -n "$SOLAR2D_PLUGIN_ENGINE" ]
	then
		"${EMSDK_PYTHON:-python3}" engine_exports.py exports "$LIB_DIR" "$OBJROOT/exports.json"
		checkError
		# MAIN_MODULE=2: only keep what the engine uses itself and what is listed for plugins.
		# Exception catching is only for plugins, the engine is compiled with -fno-exceptions.
		LINK_FLAGS+=(-s MAIN_MODULE=2 -s DISABLE_EXCEPTION_CATCHING=0 -s "EXPORTED_FUNCTIONS=@$path/$OBJROOT/exports.json")
	fi
	echo '\t' emcc "${LINK_FLAGS[@]}" -o "$OUTPUT_HTML"
	emcc "${LINK_FLAGS[@]}" -o "$OUTPUT_HTML"
	checkError

	if [ -n "$SOLAR2D_PLUGIN_ENGINE" ] && [ "$CONFIG" = "Release" ]
	then
		"${EMSDK_PYTHON:-python3}" engine_exports.py symbols "${OUTPUT_HTML%.html}.js" "${OUTPUT_HTML%.html}.wasm" ../plugin/engine-symbols.txt
		checkError
	fi


	echo "SUCCESS! Run with command:"
	echo '\t' emrun $OUTPUT_HTML
	
	# pushd `dirname "$OUTPUT_HTML"` > /dev/null
	# OUT_PATH=`pwd`
	# OUT_FILE=`basename "$OUTPUT_HTML"`
	# FULL_OUTPUT_PATH="$OUT_PATH/$OUT_FILE"
	# popd > /dev/null
	# echo '\t' "\"$EMSCRIPTEN_ROOT/emrun\" \"$FULL_OUTPUT_PATH\""

popd > /dev/null

