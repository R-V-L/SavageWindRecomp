#!/usr/bin/env bash
# Host-side PS5 checks for the 0.7.1 triage: settings filtering, storage-broker paths and static manifest/release checks.
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
cd "$root"

cc="${CC:-clang}"
out="${PS5_TRIAGE_OUT:-build/ps5-triage}"
mkdir -p "$out"
common=(-std=gnu11 -O2 -Wall -Wextra -Wno-macro-redefined -Wno-missing-field-initializers -Wno-unused-function
        -D_GNU_SOURCE -D__PROSPERO__ -DROMFS_PACKAGE
        -Itests/ps5_test_include -Iruntime -Iruntime/ps5/include -Iruntime/nvn -Ithird_party/stb -Ips5/storagebroker)

"$cc" "${common[@]}" tests/test_ps5_settings.c runtime/settings.c tests/ps5_test_runtime.c -lm \
    -o "$out/test_ps5_settings"
"$cc" "${common[@]}" tests/test_ps5_imageload.c runtime/imageload.c runtime/storage_ps5.c \
    tests/ps5_storage_mock.c tests/ps5_test_runtime.c -o "$out/test_ps5_imageload"
"$cc" "${common[@]}" tests/test_ps5_game_flags.c runtime/game_flags.c runtime/storage_ps5.c \
    tests/ps5_storage_mock.c tests/ps5_test_runtime.c -o "$out/test_ps5_game_flags"
"$cc" "${common[@]}" tests/test_ps5_text_redraw.c runtime/storage_ps5.c tests/ps5_storage_mock.c \
    tests/ps5_test_runtime.c -ffunction-sections -fdata-sections -Wl,--gc-sections -lm \
    -o "$out/test_ps5_text_redraw"
"$cc" "${common[@]}" tests/test_ps5_control_game.c runtime/storage_ps5.c tests/ps5_storage_mock.c \
    tests/ps5_test_runtime.c -ffunction-sections -fdata-sections -Wl,--gc-sections -lm \
    -o "$out/test_ps5_control_game"
"$cc" "${common[@]}" tests/test_ps5_prof_storage.c runtime/prof.c runtime/prof_sampler.c runtime/storage_ps5.c \
    tests/ps5_storage_mock.c tests/ps5_test_runtime.c -lpthread -o "$out/test_ps5_prof_storage"

"$out/test_ps5_settings"
"$out/test_ps5_imageload"
"$out/test_ps5_game_flags"
"$out/test_ps5_text_redraw"
"$out/test_ps5_control_game"
"$out/test_ps5_prof_storage"
python3 tools/test_ps5_manifest.py
