#!/bin/bash
# run.sh <cmake build folder> <app folder> [seed]
# Runs an app with OpenGL and with Vulkan, without a screen or a graphics card, and compares the frames.
# Needs: xvfb mesa-vulkan-drivers vulkan-validationlayers python3-numpy python3-pil, and a build with -DSOLAR2D_VULKAN=ON
set -e
HERE=$(cd "$(dirname "$0")" && pwd); BUILD=$(realpath "$1"); APP=$(realpath "$2"); OUT=$PWD/frames
gcc -O2 -shared -fPIC -o "$HERE/capture.so" "$HERE/capture.c" -ldl
# n.b. without shared memory the software driver sends its frames in a way that capture.c can see
Xvfb :78 -screen 0 1280x1024x24 -extension MIT-SHM >/dev/null 2>&1 & XVFB=$!; trap 'kill $XVFB' EXIT; sleep 1
for backend in gl requireVulkan; do
	DIR=$(mktemp -d); mkdir -p "$DIR/Resources" "$OUT/$backend"; rm -f "$OUT/$backend"/*.rgb
	cp "$BUILD/Solar2D" "$DIR"; cp -r "$APP"/* "$DIR/Resources"
	(echo "SEED=${3:-1} FRAMES=${FRAMES:-600}"; cat "$APP/main.lua") > "$DIR/Resources/main.lua"
	echo "application.backend = \"$backend\"" >> "$DIR/Resources/config.lua"
	python3 "$HERE/mkcar.py" "$DIR/Resources/resource.car" "$BUILD/luac" "$DIR"/Resources/*.lua
	(cd "$DIR" && LD_PRELOAD="$HERE/capture.so" FRAMES_OUT="$OUT/$backend" EVERY=${EVERY:-6} PHASE=${PHASE:-4} DISPLAY=:78 HOME="$DIR" LUA_PATH=";;" \
		VK_DRIVER_FILES=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json | head -1) VK_INSTANCE_LAYERS=${LAYERS:-} \
		SDL_AUDIODRIVER=dummy ALSOFT_DRIVERS=null timeout -s KILL 300 ./Solar2D) > "$OUT/$backend.log" 2>&1 </dev/null || echo "$backend: exit code $?"
	rm -rf "$DIR"
done
grep -hE "ERROR|VUID" "$OUT/requireVulkan.log" | cut -c1-300 | head || true
python3 "$HERE/compare.py" "$OUT/gl" "$OUT/requireVulkan" "$OUT/worst.png"
