// Known-answer test of MangoHud's config parsers (src/overlay_params.cpp, src/config.cpp), built by
// mayhem/build.sh against a NORMAL-flags (no sanitizers, no SanCov) build of libMangoHud.a and run
// by mayhem/test.sh, which compares its output to mayhem/overlay_params_selftest.expected.
//
// Each case runs parse_overlay_config() exactly as the layer does, on either a fixed MangoHud.conf
// (MANGOHUD_CONFIGFILE, env == nullptr: parseConfigFile + parseConfigLine) or a fixed
// MANGOHUD_CONFIG string (parse_overlay_env + parse_string), and prints chosen overlay_params fields.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

#include <spdlog/spdlog.h>

#include "overlay_params.h"

static std::string g_dir;

template <class V> static void print_vec(const char *name, const V &v) {
    printf("%s=[", name);
    for (size_t i = 0; i < v.size(); i++) {
        if (i) printf(",");
        if constexpr (std::is_same_v<typename V::value_type, std::string>)
            printf("%s", v[i].c_str());
        else if constexpr (std::is_floating_point_v<typename V::value_type>)
            printf("%g", (double)v[i]);
        else
            printf("%lld", (long long)v[i]);
    }
    printf("]\n");
}

static void dump(const char *name, overlay_params &p) {
    printf("case %s\n", name);
    printf("position=%d\n", (int)p.position);
    printf("gpu_color=%06x cpu_color=%06x text_color=%06x background_color=%06x\n", p.gpu_color,
           p.cpu_color, p.text_color, p.background_color);
    print_vec("fps_limit", p.fps_limit);
    printf("fps_limit_method=%d\n", (int)p.fps_limit_method);
    print_vec("preset", p.preset);
    print_vec("fps_metrics", p.fps_metrics);
    print_vec("fps_value", p.fps_value);
    print_vec("gpu_load_color", p.gpu_load_color);
    printf("font_size=%g background_alpha=%g offset_x=%d offset_y=%d width=%u table_columns=%u\n",
           p.font_size, p.background_alpha, p.offset_x, p.offset_y, p.width, p.table_columns);
    printf("enabled fps=%d frame_timing=%d cpu_stats=%d gpu_stats=%d histogram=%d\n",
           (int)p.enabled[OVERLAY_PARAM_ENABLED_fps], (int)p.enabled[OVERLAY_PARAM_ENABLED_frame_timing],
           (int)p.enabled[OVERLAY_PARAM_ENABLED_cpu_stats], (int)p.enabled[OVERLAY_PARAM_ENABLED_gpu_stats],
           (int)p.enabled[OVERLAY_PARAM_ENABLED_histogram]);
    printf("no_display=%d\n", (int)p.no_display);
    auto ct = p.options.find("custom_text");
    printf("options.custom_text=<%s>\n", ct == p.options.end() ? "(none)" : ct->second.c_str());
    printf("fps_text=<%s>\n", p.fps_text.c_str());
    print_vec("gpu_text", p.gpu_text);
}

static void file_case(const char *name, const char *conf) {
    std::string path = g_dir + "/" + name + ".conf";
    FILE *f = fopen(path.c_str(), "w");
    if (!f) { perror("fopen"); exit(2); }
    fputs(conf, f);
    fclose(f);
    setenv("MANGOHUD_CONFIGFILE", path.c_str(), 1);
    overlay_params p;
    parse_overlay_config(&p, nullptr, false);
    dump(name, p);
}

static void env_case(const char *name, const char *env) {
    setenv("MANGOHUD_CONFIGFILE", (g_dir + "/none.conf").c_str(), 1);
    overlay_params p;
    parse_overlay_config(&p, env, false);
    dump(name, p);
}

int main() {
    const char *tmp = getenv("TMPDIR");
    std::string t = std::string(tmp && *tmp ? tmp : "/tmp") + "/mangohud-kat-XXXXXX";
    if (!mkdtemp(&t[0])) { perror("mkdtemp"); return 2; }
    g_dir = t;
    spdlog::set_level(spdlog::level::off);  // log lines carry timestamps; keep the output exact
    setenv("MANGOHUD_PRESETSFILE", (g_dir + "/no-presets.conf").c_str(), 1);
    unsetenv("MANGOHUD_CONFIG");
    unsetenv("MANGOHUD_FPS_LIMIT");

    file_case("file-basic",
              "# comment line\n"
              "gpu_color=ff0000\n"
              "cpu_color = 00ff80\n"
              "position=bottom-right\n"
              "fps_limit=60,30,0\n"
              "fps_limit_method=early\n"
              "fps_metrics=avg,0.01\n"
              "font_size=30\n"
              "background_alpha=0.25\n"
              "offset_x=12\n"
              "frame_timing=0\n"
              "histogram\n"
              "custom_text=a,b c\n"
              "fps_text=FRAMES\n"
              "gpu_text=GPU0,GPU1\n");
    file_case("file-preset", "preset=1\n");
    file_case("file-loadcolors",
              "fps_value=30,60\n"
              "gpu_load_color=0000ff,00ff00,ff0000\n"
              "table_columns=4\n"
              "no_display\n");
    env_case("env-basic", "position=top-right,gpu_color=00ff00,fps_limit=144+72,font_size=18,"
                          "offset_y=7,fps_metrics=avg+0.001,cpu_stats=0");
    env_case("env-escaped", "fps_text=hello\\,world\\:x,custom_text=a\\=b,text_color=abcdef,width=300");
    env_case("env-preset", "preset=0,fps");
    env_case("env-full", "full,gpu_stats=0");
    return 0;
}
