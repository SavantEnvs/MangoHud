// Known-answer test of mangohud-next's YAML HUD config parser (mangohud-next/server/config.cpp),
// the code the yaml_config fuzz target covers. Built by mayhem/build.sh with NORMAL flags (no
// sanitizers, no SanCov) and run by mayhem/test.sh, which compares its output with
// mayhem/yaml_config_selftest.expected.
//
// Each case writes a fixed MangoHud.yml (or none) under a scratch XDG_CONFIG_HOME, runs a fresh
// Config's parse_table() on it, the call the server's maybe_reload_config() makes, and prints the
// options map (Config::get / is_blacklisted) and the parsed HudConfig: windows, tables, rows, cells.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <variant>
#include <sys/stat.h>

#include <spdlog/spdlog.h>

#include "config.h"

static std::string g_dir;

static std::string hex(const std::string &s) {
    std::string out;
    char buf[4];
    for (unsigned char c : s) {
        snprintf(buf, sizeof buf, "%02x", c);
        out += buf;
    }
    return out;
}

static std::string ref(const MetricRef &r) { return r.a + "." + r.b; }

static std::string bound(const ProgressBound &b) {
    if (const float *f = std::get_if<float>(&b)) {
        char buf[32];
        snprintf(buf, sizeof buf, "%g", (double)*f);
        return buf;
    }
    return ref(std::get<MetricRef>(b));
}

static void style(const CellStyle &s) {
    printf(" style{pad=%g sep=%d sep_text=<%s> sep_color=%s sep_thick=%g bg=<%s> font_size=%g font_scale=%g "
           "colspan=%d truncate=%d reserve=%d/%d align=%d}",
           (double)s.padding, (int)s.separator, s.separator_text.c_str(), s.separator_color.c_str(),
           (double)s.separator_thickness, s.background_color.c_str(), (double)s.font_size,
           (double)s.font_scale, s.colspan, s.truncate, s.value_reserve, (int)s.value_reserve_override,
           (int)s.align);
}

static void dump_table(const hudTable &t, const std::string &indent);

static void dump_cell(const Cell &cell, const std::string &indent) {
    std::visit(
        [&](const auto &c) {
            using T = std::decay_t<decltype(c)>;
            if constexpr (std::is_same_v<T, TextCell>) {
                printf("text <%s> hex=%s color=%s", c.text.c_str(), hex(c.text).c_str(), c.color.c_str());
            } else if constexpr (std::is_same_v<T, ValueCell>) {
                printf("value %s unit=<%s>/%d color=%s precision=%d", ref(c.ref).c_str(), c.unit.c_str(),
                       (int)c.unit_override, c.color.c_str(), c.precision);
            } else if constexpr (std::is_same_v<T, FormatCell>) {
                printf("format <%s> unit=<%s> values=[", c.format.c_str(), c.unit.c_str());
                for (size_t i = 0; i < c.values.size(); i++)
                    printf("%s%s", i ? "," : "", ref(c.values[i]).c_str());
                printf("] color=%s", c.color.c_str());
            } else if constexpr (std::is_same_v<T, GraphCell>) {
                printf("graph %s", ref(c.ref).c_str());
            } else if constexpr (std::is_same_v<T, ProgressCell>) {
                printf("progress %s min=%s max=%s unit=<%s>/%d text=<%s> color=%s bg=%s precision=%d",
                       ref(c.ref).c_str(), bound(c.min).c_str(), bound(c.max).c_str(), c.unit.c_str(),
                       (int)c.unit_override, c.text.c_str(), c.color.c_str(), c.background_color.c_str(),
                       c.precision);
            } else if constexpr (std::is_same_v<T, ExecCell>) {
                printf("exec <%s> unit=<%s> color=%s", c.command.c_str(), c.unit.c_str(), c.color.c_str());
            } else if constexpr (std::is_same_v<T, TableCell>) {
                printf("table");
            }
            style(c.style);
            printf("\n");
            if constexpr (std::is_same_v<T, TableCell>)
                dump_table(*c.table, indent + "    ");
        },
        cell);
}

static void dump_table(const hudTable &t, const std::string &indent) {
    printf("%stable font=<%s> font_size=%d cols=%d padding=%g col_gap=%g row_gap=%g debug=%d trim=%d rows=%zu\n",
           indent.c_str(), t.font.c_str(), t.font_size, t.cols, (double)t.padding, (double)t.col_gap,
           (double)t.row_gap, (int)t.debug_cell_boxes, (int)t.trim_background, t.rows.size());
    for (size_t r = 0; r < t.rows.size(); r++) {
        for (size_t c = 0; c < t.rows[r].size(); c++) {
            printf("%s  [%zu,%zu] ", indent.c_str(), r, c);
            if (!t.rows[r][c])
                printf("null\n");
            else
                dump_cell(*t.rows[r][c], indent);
        }
    }
}

static void dump(const char *name, const Config &cfg) {
    printf("case %s\n", name);
    printf("font=<%s> font_size=%d fps_limit=%g no_display=%d hide_hud=%d output=<%s> remember_focus=%d\n",
           cfg.get<std::string>("font").c_str(), cfg.get<int>("font_size"), cfg.get<double>("fps_limit"),
           (int)cfg.get<bool>("no_display"), (int)cfg.hide_hud.load(), cfg.get<std::string>("output").c_str(),
           (int)cfg.get<bool>("remember_focus"));
    printf("blacklist=[");
    const auto bl = cfg.get<std::vector<std::string>>("blacklist");
    for (size_t i = 0; i < bl.size(); i++)
        printf("%s%s", i ? "," : "", bl[i].c_str());
    printf("] blacklisted gamescope=%d game.exe=%d other=%d\n", (int)cfg.is_blacklisted("gamescope"),
           (int)cfg.is_blacklisted("game.exe"), (int)cfg.is_blacklisted("other"));
    printf("windows=%zu\n", cfg.hud->windows.size());
    for (size_t w = 0; w < cfg.hud->windows.size(); w++) {
        const HudWindow &win = cfg.hud->windows[w];
        printf("window %zu background=%d position=%g,%g\n", w, (int)win.background, (double)win.position.x,
               (double)win.position.y);
        dump_table(win.table, "  ");
    }
}

// Writes `yaml` to the config file (or removes it when yaml is null), parses it with a fresh Config.
static void yaml_case(const char *name, const char *yaml) {
    std::string path = g_dir + "/MangoHud/MangoHud.yml";
    if (yaml) {
        FILE *f = fopen(path.c_str(), "w");
        if (!f) {
            perror("fopen");
            exit(2);
        }
        fputs(yaml, f);
        fclose(f);
    } else {
        remove(path.c_str());
    }
    Config cfg;
    cfg.parse_table(path);
    dump(name, cfg);
}

int main() {
    spdlog::set_level(spdlog::level::off);
    const char *tmp = getenv("TMPDIR");
    g_dir = std::string(tmp && *tmp ? tmp : "/tmp") + "/mangohud-yamlkat-XXXXXX";
    if (!mkdtemp(&g_dir[0])) {
        perror("mkdtemp");
        return 2;
    }
    setenv("XDG_CONFIG_HOME", g_dir.c_str(), 1);
    if (mkdir((g_dir + "/MangoHud").c_str(), 0700) != 0) {
        perror("mkdir");
        return 2;
    }

    // 1. No config file: default options and the built-in HudYaml table.
    yaml_case("missing_file_uses_builtin_hud", nullptr);

    // 2. The built-in HudYaml written out as the user's file: same table, parsed from disk.
    yaml_case("builtin_hud_yaml_from_file", std::string(HudYaml).c_str());

    // 3. options map + a hud_table using every cell kind and the cell/table style keys.
    yaml_case("options_and_all_cell_kinds", R"YAML(
options:
  font: Hack
  font_size: 18
  fps_limit: 144.5
  no_display: 1
  output: server
  remember_focus: true
  blacklist: [game.exe, launcher]
hud_table:
  font: Mono
  padding: 2.5
  col_gap: -3
  row_gap: 1.5
  debug_cell_boxes: true
  trim_background: true
  rows:
    - [ {text: Hello, color: "112233", colspan: 2, align: right, separator: true},
        {value: [CPU, LOAD], unit: "%", precision: 2, value_reserve: 6, truncate: 4} ]
    - [ {progress: [GPU, 1, LOAD], min: 10, max: [GPU, 1, MAX], unit: false, text: bar,
         background_color: "000000", precision: 0, padding: 1.5},
        {format: "{} / {}", unit: MB, values: [[RAM, USED], FPS], separator: " | ",
         separator_color: "ff0000", separator_thickness: 0.2},
        null ]
    - [ {graph: FRAMETIMES, font_size: 12, font_scale: 1.5},
        {exec: "echo hi", unit: s, background_color: "445566", align: center},
        {icon: debian, color: "abcdef"},
        {icon: no-such-icon} ]
    - [ {table: {rows: [[{text: inner}, {value: FPS, unit: true}]], padding: 1}, colspan: 0, align: bogus} ]
)YAML");

    // 4. hud.windows form: two windows with background/position, plus out-of-range options.
    yaml_case("hud_windows_and_clamped_options", R"YAML(
options:
  font_size: -7
  fps_limit: -60
  no_display: maybe
  blacklist: not-a-list
hud:
  windows:
    - background: false
      position: [100, 250.5]
      table:
        rows:
          - [ {text: A}, {value: [GPU, 0, TEMP], unit: C} ]
    - table:
        font: Big
        rows:
          - [ {progress: FPS, min: [GPU, 0, MIN], max: 240} ]
)YAML");

    // 5. Invalid YAML: parse_table() falls back to defaults and the built-in HudYaml.
    yaml_case("invalid_yaml_falls_back", "hud_table: {rows: [ [ {text: \"unterminated ]\n");

    // 6. Valid YAML failing validate_yaml (rows not a list): the options still apply, the table
    //    falls back to HudYaml.
    yaml_case("validation_failure_keeps_options", R"YAML(
options:
  font_size: 30
  fps_limit: 60
hud_table:
  rows: 5
)YAML");

    // 7. hud.windows that fails validation (position has one item).
    yaml_case("bad_window_position_falls_back", R"YAML(
hud:
  windows:
    - position: [1]
      table: {rows: []}
)YAML");

    // 8. A cell error thrown from parse_table_node (format values not a list) after validation.
    yaml_case("format_cell_error_falls_back", R"YAML(
options: {font_size: 20}
hud_table:
  rows:
    - [ {format: "{}", values: FPS} ]
)YAML");
    return 0;
}
