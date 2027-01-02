"""Compile the Switch tile renderer directly from the Atmosphère patch."""
import os
from pathlib import Path
import subprocess
import tempfile

patch = Path(__file__).with_name('atmosphere-ns-online-badges.patch')
with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR', '.')) as directory:
    # Git skips paths outside the current prefix when CI creates this
    # temporary directory inside the checkout. Apply as a standalone patch.
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(Path(directory).resolve().parent))
    subprocess.run(['git', 'apply', '--include=*/ns_online_badge_core.hpp',
                    str(patch.resolve())], cwd=directory, env=env, check=True)
    header = next(Path(directory).rglob('ns_online_badge_core.hpp'))
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-include', str(header.resolve()), '-x', 'c++', '-', '-o', 'tiles'],
                   cwd=directory, check=True, text=True, input=r"""
#include <cassert>
#include <array>
using namespace openpak::ns_badge;
using Image = std::array<unsigned char, 256 * 256 * 3>;

Image render(uint8_t status, unsigned players, bool enabled) {
    Image rgb{};
    TileRenderSpec spec{players, 1, uint8_t(status | TileFlagEventLive), true,
                        enabled ? DefaultFeatureFlags : (DefaultFeatureFlags & ~FeatureSupportedMark)};
    CompositeHomeBadgesRgb(rgb.data(), 256, 256, spec);
    return rgb;
}
int main() {
    Image friends{}, normal{}, muted{};
    for (int w : {128, 256}) {
        CompositeHomeBadgesRgb(friends.data(), w,w,{42,1,0,false,DefaultFeatureFlags});
        CompositeHomeBadgesRgb(normal.data(), w,w,{42,0,0,false,DefaultFeatureFlags});
        CompositeHomeBadgesRgb(muted.data(), w,w,{42,1,0,false,DefaultFeatureFlags & ~FeatureFriendsAccent});
        assert(normal == muted);
        auto blue = [&](int y){ return friends[(y*w/(256)*w+31*w/256)*3+2]; };
        assert(blue(24)>180 && blue(30)<100 && blue(37)>180);
        for(int y=19*w/256;y<43*w/256;y++)
            for(int x=44*w/256;x<76*w/256;x++)
                for(int c=0;c<3;c++) assert(normal[(y*w+x)*3+c]==friends[(y*w+x)*3+c]);
        friends.fill(0); normal.fill(0); muted.fill(0);
    }
    Image event{};
    CompositeHomeBadgesRgb(event.data(), 256, 256, {0, 0, TileFlagEventLive, false, FeatureEventTag});
    assert(event != Image{});
    for (size_t i = 0; i < event.size(); ++i)
        if (event[i]) assert(i / 768 < 54 && (i / 3) % 256 > 202);
    const auto pixel = 3 * (30 * 256 + 238);
    assert(event[pixel + 2] > event[pixel] && event[pixel] > event[pixel + 1]);
    for (unsigned players : {0u, 42u}) {
        const auto plain = render(0, players, false);
        assert(render(TileFlagSupported, players, true) == plain);
        assert(render(TileLive | TileAlpha, players, true) == plain);
        for (auto status : {TileLive, TileBeta, TileAlpha}) {
            const auto tile = render(status, players, true);
            assert(tile != plain);
            assert(render(status, players, false) == plain);
            for (size_t i = 0; i < tile.size(); i++)
                if (tile[i] != plain[i]) assert(i / 768 > 200 && i % 768 < 300);
        }
        assert(render(TileLive, players, true) != render(TileBeta, players, true));
        assert(render(TileAlpha, players, true) != render(TileBeta, players, true));
    }
}
""")
    subprocess.run(['./tiles'], cwd=directory, check=True)
print('PASS: HOME status badges with and without active players')
