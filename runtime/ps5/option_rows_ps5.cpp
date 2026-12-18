// The desktop's ImGui two-pane option rows (runtime/ui/option_rows.mm) are not part of the PS5 title: its Options
// screen uses the game's own pages (runtime/ui/game_options.mm), and the overlay menu is stubbed. game_options.mm
// still carries the F1 menu's row renderer in shared source, so these three entries answer unused.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>
#include "../ui/option_rows.h"

bool opt_toggle(const char *label, bool *v, bool def, const char *desc) {
    (void)label; (void)v; (void)def; (void)desc;
    return false;
}
bool opt_choice_item(const char *label, int *v, const char *const *names, int n, int def, const char *desc,
                     bool wrap, bool upper) {
    (void)label; (void)v; (void)names; (void)n; (void)def; (void)desc; (void)wrap; (void)upper;
    return false;
}
bool opt_choice_avail(const char *label, int *v, int *shown, const char *const *names, const bool *avail, int n, int def,
                      const char *desc, bool wrap) {
    (void)label; (void)v; (void)shown; (void)names; (void)avail; (void)n; (void)def; (void)desc; (void)wrap;
    return false;
}
