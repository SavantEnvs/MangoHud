// Fuzz MangoHud's MANGOHUD_CONFIG environment-string parser: every layer entry point
// (src/vulkan.cpp, src/gl/gl_hud.cpp, src/keybinds.cpp, ...) calls
// parse_overlay_config(&params, getenv("MANGOHUD_CONFIG"), false). With a non-null env string,
// parse_overlay_config() runs parse_overlay_env() (src/overlay_params.cpp), whose own tokenizer
// parse_string() splits "key=value,key2:key3=value" into fixed-size key/value buffers, then the
// built-in presets and every option parser. This is a different tokenizer from the config-file
// path (parseConfigLine in src/config.cpp) that the overlay_config target fuzzes.
//
// The input is the env string itself. An environment variable is a NUL-terminated C string
// (getenv(3)), so an input with an embedded NUL can't be a MANGOHUD_CONFIG value: it is rejected.
// MANGOHUD_CONFIGFILE names a scratch path that never exists, so an input with read_cfg=1 reads no
// config file, and MANGOHUD_PRESETSFILE likewise, so only the built-in presets apply. The globals
// parse_overlay_config() replaces (params, HUDElements option lists, logger, fps limiter, fps
// metrics) are reset and rebuilt from this input on each call.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

#include "overlay_params.h"

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
    const char *tmp = getenv("TMPDIR");
    std::string dir = std::string(tmp && *tmp ? tmp : "/tmp") + "/mangohud-envfuzz-XXXXXX";
    if (!mkdtemp(&dir[0])) {
        perror("mkdtemp");
        abort();
    }
    setenv("MANGOHUD_CONFIGFILE", (dir + "/no-config.conf").c_str(), 1);
    setenv("MANGOHUD_PRESETSFILE", (dir + "/no-presets.conf").c_str(), 1);
    unsetenv("MANGOHUD_CONFIG");
    unsetenv("MANGOHUD_FPS_LIMIT");
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (memchr(data, 0, size))
        return -1;
    std::string env(reinterpret_cast<const char *>(data), size);

    static overlay_params params;
    parse_overlay_config(&params, env.c_str(), false);
    // control=<name> makes parse_control() open a listening abstract socket and store it in
    // params.control; parse_overlay_config() resets the field to -1 on the next call without closing
    // it. Close it here, as the layer's owner does (destroy_instance_data, src/vulkan.cpp), so no fd
    // or bound name survives into the next input.
    if (params.control >= 0) {
        close(params.control);
        params.control = -1;
    }
    return 0;
}
