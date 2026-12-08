// Known-answer test for MangoHud's fps_metrics calculator (src/fps_metrics.h), built with the
// project's normal flags. Prints one line per metric ("NAME DISPLAY VALUE"); mayhem/test.sh compares
// the output against the expected values.
#include <cstdio>
#include <string>
#include <vector>

#include "fps_metrics.h"
#include "string_utils.h"

static void run(const char *cfg, const std::vector<float> &ft) {
    fpsMetrics m(str_tokenize(cfg), ft);
    printf("case %s n=%zu\n", cfg, ft.size());
    for (const auto &x : m.copy_metrics())
        printf("%s %s %.3f\n", x.name.c_str(), x.display_name.c_str(), x.value);
}

int main() {
    std::vector<float> ft;
    for (int i = 1; i <= 100; i++)
        ft.push_back(static_cast<float>(i));  // 1..100 ms
    run("avg,0.01,0.1,0.5", ft);
    run("AVG+0.5", std::vector<float>{10.f, 20.f, 40.f});
    run("abc:1.5:0.25", std::vector<float>{8.f, 16.f, 16.f, 33.f});
    return 0;
}
