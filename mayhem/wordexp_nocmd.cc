// Linked into the overlay_config/overlay_env harnesses with -Wl,--wrap=wordexp. MangoHud's
// parse_path() (src/overlay_params.cpp) expands "~..." option values (output_folder=, font_file=,
// ...) with wordexp(str, &e, 0), which runs $(...) / `...` command substitutions in /bin/sh. Under
// fuzzing that would run arbitrary shell commands per input, writing outside the scratch dir and
// leaking state between inputs. This shim mocks the libc call's environment only: it forwards to the
// real wordexp with WRDE_NOCMD added, so tilde/variable expansion still runs and a command
// substitution returns WRDE_CMDSUB, which parse_path() already handles (it keeps the raw string).
#include <wordexp.h>

extern "C" int __real_wordexp(const char *words, wordexp_t *pwordexp, int flags);
extern "C" int __wrap_wordexp(const char *words, wordexp_t *pwordexp, int flags) {
    return __real_wordexp(words, pwordexp, flags | WRDE_NOCMD);
}
