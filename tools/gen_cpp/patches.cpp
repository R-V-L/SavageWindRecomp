// SPDX-License-Identifier: GPL-3.0-or-later
#include "patches.h"
#include <optional>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace {
std::string hex(uint64_t value)
{
    std::ostringstream out;
    out << "0x" << std::hex << value;
    return out.str();
}

uint32_t word(const PatchContext &ctx, uint64_t address)
{
    if (address < ctx.base || address - ctx.base > ctx.size || ctx.size - (address - ctx.base) < 4)
        throw std::runtime_error("patch instruction outside image: " + hex(address));
    const uint8_t *p = ctx.image + (address - ctx.base);
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

void validate(bool ok, uint64_t address, uint32_t instruction)
{
    if (!ok)
        throw std::runtime_error("invalid patch instruction " + hex(instruction) + " at " + hex(address));
}

int64_t sext(uint64_t value, unsigned bits)
{
    return int64_t(value ^ (uint64_t(1) << (bits - 1))) - int64_t(uint64_t(1) << (bits - 1));
}

uint64_t adrp_page(uint32_t w, uint64_t a)
{
    uint32_t immediate = ((w >> 29) & 3) | (((w >> 5) & 0x7ffff) << 2);
    return (a & ~uint64_t(0xfff)) + sext(immediate, 21) * 4096;
}

std::string patch_fn(const PatchContext &ctx, const std::string &name)
{
    return "f_" + hex(ctx.sites.at(name)).substr(2);
}

uint32_t previous_aim_word(const PatchContext &ctx, uint64_t a)
{
    for (unsigned i = 1; i <= 4; ++i) {
        uint32_t w = word(ctx, a - 4 * i);
        if ((w & 0xffc003ff) == 0xf9400268)
            return w;
    }
    throw std::runtime_error("camera pitch parameter load not found at " + hex(a));
}

template <typename T, typename = std::enable_if_t<std::is_integral_v<T>>>
std::string to_text(T value)
{
    if constexpr (std::is_same_v<T, bool>)
        return value ? "True" : "False";
    else
        return std::to_string(value);
}

std::string to_text(const std::string &value)
{
    return value;
}

uint64_t lift_target(const PatchContext &ctx, uint64_t a)
{
    uint32_t w = word(ctx, a);
    if ((w & 0x7c000000u) == 0x14000000u)  // b, bl
        return uint64_t(int64_t(a) + sext(w & 0x03ffffffu, 26) * 4);
    if ((w & 0x7e000000u) == 0x34000000u)  // cbz, cbnz
        return uint64_t(int64_t(a) + sext((w >> 5) & 0x7ffffu, 19) * 4);
    if ((w & 0xff000010u) == 0x54000000u)  // b.cond
        return uint64_t(int64_t(a) + sext((w >> 5) & 0x7ffffu, 19) * 4);
    if ((w & 0x7e000000u) == 0x36000000u)  // tbz, tbnz
        return uint64_t(int64_t(a) + sext((w >> 5) & 0x3fffu, 14) * 4);
    throw std::runtime_error("unsupported branch target at " + hex(a));
}

std::string adrp_add_cstr(const PatchContext &ctx, uint64_t a)
{
    uint32_t w0 = word(ctx, a), w1 = word(ctx, a + 4);
    validate((w0 & 0x9f000000u) == 0x90000000u, a, word(ctx, a));
    validate((w1 & 0xffc00000u) == 0x91000000u && ((w1 >> 5) & 31u) == (w0 & 31u), a, word(ctx, a));
    uint64_t va = adrp_page(w0, a) + ((w1 >> 10) & 0xfffu);
    if (va < ctx.base || va - ctx.base >= ctx.size)
        throw std::runtime_error("string address outside image at " + hex(a));
    uint64_t off = va - ctx.base;
    uint64_t end = off;
    while (end < ctx.size && ctx.image[end] != 0)
        ++end;
    if (end >= ctx.size)
        throw std::runtime_error("unterminated string at " + hex(va));
    return std::string(reinterpret_cast<const char *>(ctx.image + off), size_t(end - off));
}

uint64_t _cbnz_target(const PatchContext &ctx, uint64_t a)
{
    uint32_t w = word(ctx, a);
    validate((w & 0xff00001fu) == 0x35000009u, a, w);
    return uint64_t(int64_t(a) + sext((w >> 5) & 0x7ffffu, 19) * 4);
}

uint64_t _stale_flag_false(const PatchContext &ctx, uint64_t a)
{
    auto match = [&](int64_t d) {
        uint64_t b = uint64_t(int64_t(a) + d);
        return word(ctx, b) == 0x2a1f03e0u && (word(ctx, b + 4) & 0xfc000000u) == 0x14000000u;
    };
    if (match(0))
        return a;
    for (int64_t step = 4; step <= 0x80; step += 4) {
        if (match(-step))
            return uint64_t(int64_t(a) - step);
        if (match(step))
            return uint64_t(int64_t(a) + step);
    }
    throw std::runtime_error("stale actor flag: no mov w0, wzr; b near " + hex(a));
}

uint64_t _stale_target_exit(const PatchContext &ctx, uint64_t a)
{
    uint64_t b = a, low = uint64_t(int64_t(a) - 0x80);
    while (b > low) {
        b -= 4;
        uint32_t w = word(ctx, b);
        if ((w & 0xff00001fu) == 0xb5000013u)
            return b + 4;
    }
    throw std::runtime_error("stale target: no cbnz x19 above " + hex(a));
}

#include "patches_generated.h"
}

std::string apply_patch(const PatchContext &ctx, const std::string &name, uint64_t address)
{
    return generated_patches::apply(ctx, name, address);
}

std::map<uint64_t, std::string> make_patches(const PatchContext &ctx)
{
    std::map<uint64_t, std::vector<std::string>> grouped;
    for (const char *name : generated_patches::names) {
        auto site = ctx.sites.find(name);
        if (site != ctx.sites.end())
            grouped[site->second].emplace_back(name);
    }
    std::map<uint64_t, std::string> result;
    for (const auto &entry : grouped) {
        const auto &names = entry.second;
        if (names.size() == 1) {
            result[entry.first] = names[0];
            continue;
        }
        std::string key;
        if (names.size() == 2) {
            for (const auto &shared : generated_patches::shared_patches) {
                if (!shared.a)
                    continue;
                if ((names[0] == shared.a && names[1] == shared.b) ||
                    (names[0] == shared.b && names[1] == shared.a)) {
                    key = shared.name;
                    break;
                }
            }
        }
        if (key.empty()) {
            std::string list;
            for (const auto &name : names)
                list += (list.empty() ? "" : ", ") + name;
            throw std::runtime_error("sites " + list + " share " + hex(entry.first));
        }
        result[entry.first] = key;
    }
    return result;
}
