// Fuzz MangoHud's fps_metrics percentile calculator (src/fps_metrics.h).
//
// Input layout, mirroring how MangoHud feeds the class:
//   <fps_metrics config value>\n<raw frame times>
// The first line is the value of the `fps_metrics=` option from MangoHud.conf / MANGOHUD_CONFIG,
// tokenized exactly like parse_fps_metrics() in src/overlay_params.cpp (str_tokenize on ",:+").
// The rest is read as native 32-bit floats, the frame times (ms) the logger collects; they are
// handed to the fpsMetrics(values, frametimes) constructor Logger::calculate_benchmark_data()
// uses, which runs calculate() synchronously (the code changed by upstream fix d4a66ccf7e).
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "fps_metrics.h"
#include "string_utils.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const uint8_t *nl = static_cast<const uint8_t *>(memchr(data, '\n', size));
    size_t cfg_len = nl ? static_cast<size_t>(nl - data) : size;
    std::string cfg(reinterpret_cast<const char *>(data), cfg_len);
    std::vector<std::string> values = str_tokenize(cfg);

    std::vector<float> frametimes;
    if (nl) {
        const uint8_t *p = nl + 1;
        size_t rest = size - cfg_len - 1;
        // Logger keeps at most this many samples per benchmark window in practice; bound the work.
        size_t n = rest / sizeof(float);
        if (n > 10000)
            n = 10000;
        frametimes.resize(n);
        if (n)
            memcpy(frametimes.data(), p, n * sizeof(float));
    }

    fpsMetrics metrics(values, frametimes);
    std::vector<metric_t> out = metrics.copy_metrics();
    volatile float sink = 0;
    for (const auto &m : out)
        sink += m.value + static_cast<float>(m.display_name.size());
    (void)sink;
    return 0;
}
