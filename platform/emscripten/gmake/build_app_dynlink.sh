#!/usr/bin/env bash
#
# Builds a Solar2D HTML5 app with the engine linked as an Emscripten MAIN MODULE,
# so native plugins can be loaded at runtime as SIDE MODULES (.so) instead of
# being compiled into the engine wasm.
#
# Same arguments as build_app.sh, plus optional plugin .so files:
#
#   ./build_app_dynlink.sh CORONA_PROJECT_DIR [OUTPUT_HTML [CONFIG [PLUGIN.so ...]]]
#
# Example:
#   ../dynlink/sample_plugin/build_plugin.sh
#   ./build_app_dynlink.sh ../dynlink/testapp out_dynlink/index.html Release \
#       ../dynlink/sample_plugin/plugin_dynsample.so
#
# Differences from build_app.sh:
#   * all engine libraries compiled with -fPIC -DRtt_EMSCRIPTEN_DYNLINK
#   * link: -sMAIN_MODULE=2 -sEXPORTED_FUNCTIONS=@../dynlink/exports_main.txt
#   * plugin .so files are packaged into the FS and pre-compiled
#     (--use-preload-plugins), then checked with dynlink/check_plugin.py
#   * object files are cleaned automatically when switching between this script
#     and build_app.sh (PIC and non-PIC objects must not be mixed)

set -u

path=$(cd "$(dirname "$0")" && pwd)
DYNLINK_DIR="$path/../dynlink"

CORONA_PROJECT_DIR=${1:-}
OUTPUT_HTML=${2:-a.html}
CONFIG=${3:-Debug}
shift $(( $# < 3 ? $# : 3 ))
PLUGINS=("$@")

usage() {
	echo ""
	echo "USAGE: $0 CORONA_PROJECT_DIR [OUTPUT_HTML [CONFIG [PLUGIN.so ...]]]"
	exit 255
}

checkError() {
	if [ $? -ne 0 ]; then
		echo "Exiting due to errors (above)"
		exit 233
	fi
}

[ -d "$CORONA_PROJECT_DIR" ] || usage
CORONA_PROJECT_DIR=$(cd "$CORONA_PROJECT_DIR" && pwd)

if ! command -v emcc >/dev/null; then
	echo "ERROR: emcc not found. Run emsdk_env (e.g. 'source <emsdk>/emsdk_env.sh') first."
	exit 200
fi

CC_FLAGS=-g
if [ "$CONFIG" = "Release" ]; then
	CC_FLAGS=-O2
fi

mkdir -p "$(dirname "$OUTPUT_HTML")"
OUTPUT_HTML=$(cd "$(dirname "$OUTPUT_HTML")" && pwd)/$(basename "$OUTPUT_HTML")

if [ -z "${TMP_DIR:-}" ]; then
	TMP_DIR=$(mktemp -d "${TMPDIR:-/tmp}/CoronaWebDyn-XXXXXXXX")
	checkError
fi

echo "Using following settings:"
echo "	Emscripten     = $(dirname "$(command -v emcc)")"
echo "	Configuration  = $CONFIG"
echo "	Output         = $OUTPUT_HTML"
echo "	Tmp dir        = $TMP_DIR"
echo "	Plugins        = ${PLUGINS[*]:-(none)}"

pushd "$path" > /dev/null

# -----------------------------------------------------------------------------
# PIC and non-PIC objects must not be mixed: clean when the build mode changes.
STAMP="obj/$CONFIG/.buildmode"
if [ "$(cat "$STAMP" 2>/dev/null)" != "dynlink" ]; then
	echo ""
	echo "Build mode changed -> make clean config=$CONFIG"
	make clean config="$CONFIG" > /dev/null
fi

# -----------------------------------------------------------------------------
echo ""
echo "Building Corona libraries (PIC):"
DYN_FLAGS="-fPIC -DRtt_EMSCRIPTEN_DYNLINK"
make AR=emar CC=emcc CXX=em++ verbose=1 config="$CONFIG" \
	CFLAGS="$DYN_FLAGS" \
	CXXFLAGS="$DYN_FLAGS -s USE_SDL=2 -I\"$path/hack_includes\""
checkError
mkdir -p "obj/$CONFIG"
echo "dynlink" > "$STAMP"

# -----------------------------------------------------------------------------
echo ""
echo "Export list (Corona Web ABI):"
if command -v python3 >/dev/null || command -v python >/dev/null; then
	PY=$(command -v python3 || command -v python)
	"$PY" "$DYNLINK_DIR/gen_exports.py" "$path/../../.." -o "$DYNLINK_DIR/exports_main.txt"
	checkError
else
	echo "	python not found, using committed $DYNLINK_DIR/exports_main.txt"
fi

# -----------------------------------------------------------------------------
echo ""
echo "Copying project files:"
BIN_DIR=$path/../../../bin/mac
"$BIN_DIR/CopyResources.sh" $CONFIG "$CORONA_PROJECT_DIR" "$TMP_DIR" --preserve "$BIN_DIR"
checkError

if [[ -n $(find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu") ]]; then
	echo "Generate resource.car:"
	find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu" | "$BIN_DIR/car" -f - "$TMP_DIR/resource.car"
	checkError
	find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu" -print0 | xargs -0 rm -f
fi

for so in "${PLUGINS[@]}"; do
	[ -f "$so" ] || { echo "ERROR: plugin not found: $so"; exit 201; }
	echo "	plugin -> $(basename "$so")"
	cp "$so" "$TMP_DIR/"
	checkError
done

# -----------------------------------------------------------------------------
echo ""
echo "Building HTML (MAIN_MODULE=2):"
O="obj/$CONFIG"
emcc "$O/libratatouille.a" "$O/librtt.a" "$O/libBox2D.a" "$O/liblua.a" "$O/libpng.a" \
	"$O/libjpeg.a" "$O/libz.a" "$O/liblfs.a" "$O/liblpeg.a" "$O/libRenderer.a" \
	$CC_FLAGS -O3 \
	-sMAIN_MODULE=2 \
	-sEXPORTED_FUNCTIONS=@"$DYNLINK_DIR/exports_main.txt" \
	-sEXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString \
	-sUSE_SDL=2 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=128MB \
	--js-library ../Rtt_PlatformWebAudioPlayer.js \
	--js-library ../Rtt_EmscriptenPlatform.js \
	--js-library ../Rtt_EmscriptenVideo.js \
	-lidbfs.js \
	--use-preload-plugins \
	--preload-file "$TMP_DIR"@/ \
	-o "$OUTPUT_HTML"
checkError

OUT_BASE="${OUTPUT_HTML%.*}"

# -----------------------------------------------------------------------------
if [ ${#PLUGINS[@]} -gt 0 ] && [ -n "${PY:-}" ]; then
	echo ""
	echo "Checking plugin imports against engine exports:"
	"$PY" "$DYNLINK_DIR/check_plugin.py" "$OUT_BASE.wasm" "$OUT_BASE.js" "${PLUGINS[@]}"
	checkError
fi

echo ""
echo "Sizes:"
for f in "$OUT_BASE.wasm" "$OUT_BASE.js" "$OUT_BASE.data" "${PLUGINS[@]}"; do
	[ -f "$f" ] && printf "	%10d  %s\n" "$(wc -c < "$f")" "$(basename "$f")"
done

echo ""
echo "SUCCESS! Run with:"
echo "	emrun \"$OUTPUT_HTML\""

popd > /dev/null
