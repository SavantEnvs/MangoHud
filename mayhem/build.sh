#!/usr/bin/env bash
# mayhem/build.sh — build MangoHud's fuzz harnesses and the known-answer self-test.
#
# 1) MangoHud itself is built with its own meson build, instrumented with $SANITIZER_FLAGS, into
#    mayhem/out/meson (gitignored); the harnesses link its static lib (src/libMangoHud.a). The meson
#    wrap subprojects come from the in-image package cache (Dockerfile) with --wrap-mode=nodownload,
#    so the build is offline and re-runnable. spdlog/fmt and the other libraries come from apt.
# 2) fps_metrics' code (src/fps_metrics.h, src/string_utils.h) is header-only, so its harness is
#    compiled directly with $SANITIZER_FLAGS.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${STANDALONE_FUZZ_MAIN:=/opt/mayhem/StandaloneFuzzTargetMain.c}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"
OUT="$SRC/mayhem/out"          # gitignored build dir (mayhem/.gitignore)
mkdir -p "$OUT"

SPDLOG_CFLAGS=$(pkg-config --cflags spdlog)
SPDLOG_LIBS=$(pkg-config --libs spdlog)
CXXSTD="-std=c++20"
# SanCov for the project code and harnesses — $SANITIZER_FLAGS carries no coverage flags, so without
# this the fuzzed code is uninstrumented (0 edges). Unconditional, also for an empty SANITIZER_FLAGS.
COV_FLAGS="-fsanitize=fuzzer-no-link"
INC="-I$SRC/src"

# Shared objects: LSan-off hook and the standalone driver (compiled as C so its
# LLVMFuzzerTestOneInput reference keeps C linkage).
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$OUT/lsan_off.o"
$CC  $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$OUT/standalone_main.o"

# --- MangoHud (meson), sanitized --------------------------------------------------------------
WRAPS=/opt/toolchains/deps/mangohud-wraps/packagecache
mkdir -p "$SRC/subprojects/packagecache"            # gitignored upstream
cp -n "$WRAPS"/*.tar.gz "$SRC/subprojects/packagecache/" 2>/dev/null || true
MB="$OUT/meson"
MESON_COMMON=(
  --wrap-mode=nodownload --buildtype=plain -Ddefault_library=static -Db_lundef=false
  -Dwith_x11=enabled -Dwith_wayland=disabled -Dwith_dbus=disabled -Dwith_xnvctrl=disabled
  -Dwith_nvml=disabled -Dmangoplot=disabled -Dinclude_doc=false -Dtests=disabled
  -Dwith_mangohud_next=false -Dwith_server=false -Duse_system_spdlog=enabled
  -Dmangoapp=false -Dmangohudctl=false
)
MESON_OPTS=("${MESON_COMMON[@]}"
  "-Dc_args=-O1 $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS" "-Dcpp_args=-O1 $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS"
)
meson_setup() {  # <builddir> <meson options...>
  local d="$1"; shift
  if [ -f "$d/build.ninja" ]; then meson setup --reconfigure "$d" "$@"; else meson setup "$d" "$@"; fi
}
meson_setup "$MB" "${MESON_OPTS[@]}"
IMGUI_A=subprojects/imgui-1.92.5/libimgui.a
IMPLOT_A=subprojects/implot-0.17/libimplot.a
WRAPPER_A=mangohud-next/legacy_gpu_wrapper/libMangoHud_LegacyGPUWrapper.a
ninja -C "$MB" -j"$MAYHEM_JOBS" src/libMangoHud.a "$WRAPPER_A" "$IMGUI_A" "$IMPLOT_A"
MANGOHUD_LIBS=("$MB/src/libMangoHud.a" "$MB/$WRAPPER_A" "$MB/$IMPLOT_A" "$MB/$IMGUI_A")
SYS_LIBS="$SPDLOG_LIBS $(pkg-config --libs libdrm x11 xkbcommon vulkan gl) -ldl -lrt -lpthread"
# Compile the harness with exactly the -D/-I/-std flags meson used for src/overlay_params.cpp in
# libMangoHud.a: overlay_params' layout depends on them (HAVE_FTRACE, HAVE_X11, ...).
overlay_flags() {  # <compile_commands.json> -> NUL-separated -D/-I/-std flags of overlay_params.cpp
  python3 -I - "$1" <<'PY'
import json, os, shlex, sys
for e in json.load(open(sys.argv[1])):
    if e["file"].endswith("src/overlay_params.cpp") and "libMangoHud.a.p" in e.get("output", e["command"]):
        for a in shlex.split(e["command"]):
            if a.startswith("-I"):
                a = "-I" + os.path.normpath(os.path.join(e["directory"], a[2:]))
            if a.startswith(("-D", "-I", "-std=")):
                sys.stdout.write(a + "\0")
        break
else:
    sys.exit("overlay_params.cpp not found in compile_commands.json")
PY
}
mapfile -d '' CFG_FLAGS < <(overlay_flags "$MB/compile_commands.json")

# wordexp() shim (WRDE_NOCMD): parse_path() would otherwise run "~$(...)" option values as shell
# commands for every fuzz input. See mayhem/wordexp_nocmd.cc.
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/wordexp_nocmd.cc" -o "$OUT/wordexp_nocmd.o"
WRAP_LDFLAGS="-Wl,--wrap=wordexp $OUT/wordexp_nocmd.o"

for h in overlay_config overlay_env; do
  $CXX $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS "${CFG_FLAGS[@]}" -c \
      "$SRC/mayhem/fuzz_$h.cpp" -o "$OUT/fuzz_$h.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/fuzz_$h.o" "$OUT/lsan_off.o" $WRAP_LDFLAGS \
      -Wl,--start-group "${MANGOHUD_LIBS[@]}" -Wl,--end-group $SYS_LIBS -o "$OUT/fuzz_$h"
  $CXX $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS "$OUT/fuzz_$h.o" "$OUT/standalone_main.o" "$OUT/lsan_off.o" \
      $WRAP_LDFLAGS -Wl,--start-group "${MANGOHUD_LIBS[@]}" -Wl,--end-group $SYS_LIBS -o "$OUT/fuzz_$h-standalone"
done

# --- header-only fps_metrics ----------------------------------------------------------------------
for h in fps_metrics; do
  $CXX $CXXSTD $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS $INC $SPDLOG_CFLAGS -c \
      "$SRC/mayhem/fuzz_$h.cpp" -o "$OUT/fuzz_$h.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/fuzz_$h.o" "$OUT/lsan_off.o" \
      $SPDLOG_LIBS -lpthread -o "$OUT/fuzz_$h"
  $CXX $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS "$OUT/fuzz_$h.o" "$OUT/standalone_main.o" "$OUT/lsan_off.o" \
      $SPDLOG_LIBS -lpthread -o "$OUT/fuzz_$h-standalone"
done

# Known-answer self-test with NORMAL flags (no sanitizers) — run by mayhem/test.sh.
$CXX $CXXSTD -O2 $COVERAGE_FLAGS $INC $SPDLOG_CFLAGS "$SRC/mayhem/fps_metrics_selftest.cpp" \
    $SPDLOG_LIBS -lpthread -o "$OUT/fps_metrics_selftest"

# --- mangohud-next YAML HUD config (mangohud-next/server/config.cpp) -----------------------------
# Only the mangohud-next server executable needs EGL/Wayland; its config parser needs just yaml-cpp
# (apt), spdlog, the imgui headers (common/table_structs.h) and icon_lookup.cpp, so it is compiled
# here directly with the sanitizer and coverage flags instead of enabling mangohud-next in meson.
IMGUI_SRC=$(ls -d "$SRC"/subprojects/imgui-1.92.5)
NEXT="$SRC/mangohud-next"
NEXT_FLAGS="$CXXSTD -I$NEXT/server -I$NEXT/utils -I$SRC/include -I$IMGUI_SRC $SPDLOG_CFLAGS $(pkg-config --cflags yaml-cpp)"
YAML_LIBS="$(pkg-config --libs yaml-cpp) $SPDLOG_LIBS -lpthread"
for f in config icon_lookup; do
  $CXX $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS $NEXT_FLAGS -c "$NEXT/server/$f.cpp" -o "$OUT/next_$f.o"
done
NEXT_OBJS=("$OUT/next_config.o" "$OUT/next_icon_lookup.o")
$CXX $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS $NEXT_FLAGS -c "$SRC/mayhem/fuzz_yaml_config.cpp" -o "$OUT/fuzz_yaml_config.o"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "$OUT/fuzz_yaml_config.o" "${NEXT_OBJS[@]}" "$OUT/lsan_off.o" \
    "$MB/$IMGUI_A" $YAML_LIBS -o "$OUT/fuzz_yaml_config"
$CXX $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS "$OUT/fuzz_yaml_config.o" "${NEXT_OBJS[@]}" "$OUT/standalone_main.o" \
    "$OUT/lsan_off.o" "$MB/$IMGUI_A" $YAML_LIBS -o "$OUT/fuzz_yaml_config-standalone"

# Known-answer test of the same parser with NORMAL flags (no sanitizers, no SanCov): config.cpp and
# icon_lookup.cpp compiled a second time and linked with mayhem/yaml_config_selftest.cpp. Run by test.sh.
for f in config icon_lookup; do
  $CXX -O2 $COVERAGE_FLAGS $NEXT_FLAGS -c "$NEXT/server/$f.cpp" -o "$OUT/next_${f}_normal.o"
done
$CXX -O2 $COVERAGE_FLAGS $NEXT_FLAGS "$SRC/mayhem/yaml_config_selftest.cpp" \
    "$OUT/next_config_normal.o" "$OUT/next_icon_lookup_normal.o" $COVERAGE_FLAGS $YAML_LIBS \
    -o "$OUT/yaml_config_selftest"

# --- Known-answer test of the config parsers, NORMAL flags (no sanitizers, no SanCov) -------------
# A second meson build of libMangoHud.a with upstream's flags (plus the optional $COVERAGE_FLAGS),
# and mayhem/overlay_params_selftest.cpp compiled with that build's own -D/-I flags. Run by test.sh.
MN="$OUT/meson-normal"
meson_setup "$MN" "${MESON_COMMON[@]}" "-Dc_args=-O2 $COVERAGE_FLAGS" "-Dcpp_args=-O2 $COVERAGE_FLAGS"
ninja -C "$MN" -j"$MAYHEM_JOBS" src/libMangoHud.a "$WRAPPER_A" "$IMGUI_A" "$IMPLOT_A"
mapfile -d '' KAT_FLAGS < <(overlay_flags "$MN/compile_commands.json")
$CXX -O2 $COVERAGE_FLAGS "${KAT_FLAGS[@]}" "$SRC/mayhem/overlay_params_selftest.cpp" $COVERAGE_FLAGS \
    -Wl,--start-group "$MN/src/libMangoHud.a" "$MN/$WRAPPER_A" "$MN/$IMPLOT_A" "$MN/$IMGUI_A" -Wl,--end-group \
    $SYS_LIBS -o "$OUT/overlay_params_selftest"
