// [sa] TOUCHICONS: a player's icon pack (a zip of <job>.svg files) unpacked into <data folder>/icon_packs/<name>.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace touch::icons
{
    // raw deflate of `size` bytes into `out`, at most `limit` bytes
    using Inflate = std::function<bool(const uint8_t *data, size_t size, size_t limit, std::vector<uint8_t> &out)>;

    // `bytes`: the chosen zip; `packs`: iconPacksDir(). "" and the pack's name in `name`, or one sentence why not.
    // A pack of the same name is replaced; after a failure nothing changes.
    std::string importPack(const std::string &bytes, const std::string &packs, const Inflate &inflate, std::string &name);
}
