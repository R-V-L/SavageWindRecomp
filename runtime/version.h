// The version of this build (also names the release files; the build scripts read this line).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#define SAVAGEWIND_VERSION "0.7.2-beta.1"
// A nightly build (Makefile NIGHTLY, .github/workflows/nightly.yml): this version plus the build's UTC time,
// "0.7.0-beta.1-nightly.202611281530". Everything that names this build uses SW_VERSION.
#ifdef SW_NIGHTLY
#define SW_VERSION SAVAGEWIND_VERSION "-nightly." SW_NIGHTLY
#else
#define SW_VERSION SAVAGEWIND_VERSION
#endif
