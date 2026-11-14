// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <cassert>
#include <cstdio>
#include "video_core/renderer_vulkan/weapon_light_test.h"

int main() {
    using Vulkan::WeaponLightTest::SuppressInvalidContribution;
    std::array<std::uint32_t, 208> source{}, output;
    for (unsigned i = 0; i < source.size(); ++i) source[i] = 0x3f800000U + i;
    output.fill(0xdeadbeefU);
    assert(!SuppressInvalidContribution(true, 0xb0c866cd, source, output));
    assert(output[0] == 0xdeadbeefU);
    for (auto invalid : {0xffc00000U, 0x7fc00001U, 0x7f800000U, 0xff800000U}) {
        auto words = source;
        words[87] = invalid;
        assert(!SuppressInvalidContribution(false, 0xb0c866cd, words, output));
        assert(!SuppressInvalidContribution(true, 0xb0c866ce, words, output));
        assert(!SuppressInvalidContribution(true, 0xb0c866cd,
                                             std::span(words).first(207), output));
        assert(!SuppressInvalidContribution(true, 0xb0c866cd, words,
                                             std::span(output).first(207)));
        assert(SuppressInvalidContribution(true, 0xb0c866cd, words, output));
        for (unsigned i = 0; i < output.size(); ++i)
            assert(output[i] == ((i >= 86 && i < 89) ? 0U : words[i]));
    }
    // Other non-finite constants, finite negatives, zeros and subnormals survive.
    source[100] = 0x7fc00000U;
    source[86] = 0x80000000U;
    source[87] = 0xbf800000U;
    source[88] = 1;
    assert(!SuppressInvalidContribution(true, 0xb0c866cd, source, output));
    std::puts("Weapon light test: exact layout/title/shader, finite preservation, NaN/Inf scope PASS");
}
