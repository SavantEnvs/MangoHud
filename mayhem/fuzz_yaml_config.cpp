// Fuzz mangohud-next's YAML HUD config parser (mangohud-next/server/config.cpp). The server reads
// $XDG_CONFIG_HOME/MangoHud/MangoHud.yml (a file users write and share) with Config::parse_table():
// YAML::LoadFile, the "options" map (Config::update/load_yaml), validate_yaml(), then
// parse_table_yaml()/parse_table_node() build the HUD windows, rows, cells, metric references,
// colors, progress bounds and icons.
//
// The input is written to a scratch MangoHud.yml and passed to a fresh Config's parse_table(), the
// call maybe_reload_config() makes. XDG_CONFIG_HOME points at the scratch dir (Config's constructor
// needs it or HOME, config.h get_config_dir). Each input gets a new Config object, so no parsed state
// survives into the next input. spdlog's level is set to off once: it is a constant, not input state.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <spdlog/spdlog.h>

#include "config.h"

static std::string g_path;

extern "C" int LLVMFuzzerInitialize(int *, char ***) {
    const char *tmp = getenv("TMPDIR");
    std::string dir = std::string(tmp && *tmp ? tmp : "/tmp") + "/mangohud-yamlfuzz-XXXXXX";
    if (!mkdtemp(&dir[0])) {
        perror("mkdtemp");
        abort();
    }
    setenv("XDG_CONFIG_HOME", dir.c_str(), 1);
    g_path = dir + "/MangoHud.yml";
    spdlog::set_level(spdlog::level::off);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    FILE *f = fopen(g_path.c_str(), "wb");
    if (!f)
        abort();
    if (size && fwrite(data, 1, size, f) != size)
        abort();
    fclose(f);

    Config cfg;
    cfg.parse_table(g_path);
    // Read back what the options map produced, as the server does.
    (void)cfg.get<int>("font_size");
    (void)cfg.get<double>("fps_limit");
    (void)cfg.is_blacklisted("game");
    return 0;
}
