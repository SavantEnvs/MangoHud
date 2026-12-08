// Fuzz MangoHud's config parser: a MangoHud.conf file (the format users download and share) goes
// through parse_overlay_config() (src/overlay_params.cpp), which reads it with parseConfigFile()
// (src/config.cpp), applies the built-in presets and runs every option parser (colors, keybinds,
// lists, fps_limit, fps_metrics, ...), exactly as the Vulkan/OpenGL layer does when it loads.
//
// The input is written to a scratch file named by MANGOHUD_CONFIGFILE, the variable upstream itself
// uses to select a config file. MANGOHUD_PRESETSFILE points at a path that never exists, so only the
// built-in presets apply and nothing outside the scratch dir is read. parse_overlay_config() resets
// the overlay_params it is given and the HUDElements option lists on every call; the globals it
// replaces (logger, fps limiter, fps metrics, g_params) are rebuilt from this input on each call.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

#include "overlay_params.h"

static std::string g_cfg_path;

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
    const char *tmp = getenv("TMPDIR");
    std::string dir = std::string(tmp && *tmp ? tmp : "/tmp") + "/mangohud-fuzz-XXXXXX";
    if (!mkdtemp(&dir[0])) {
        perror("mkdtemp");
        abort();
    }
    g_cfg_path = dir + "/MangoHud.conf";
    setenv("MANGOHUD_CONFIGFILE", g_cfg_path.c_str(), 1);
    setenv("MANGOHUD_PRESETSFILE", (dir + "/no-presets.conf").c_str(), 1);
    unsetenv("MANGOHUD_CONFIG");
    unsetenv("MANGOHUD_FPS_LIMIT");
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    FILE *f = fopen(g_cfg_path.c_str(), "wb");
    if (!f)
        abort();
    if (size && fwrite(data, 1, size, f) != size)
        abort();
    fclose(f);

    static overlay_params params;
    parse_overlay_config(&params, nullptr, false);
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
