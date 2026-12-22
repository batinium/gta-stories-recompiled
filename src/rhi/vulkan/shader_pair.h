// [sa] The SPIR-V for the path below Vulkan 1.3 (legacy_vk.h). The game's shaders are SPIR-V 1.6 with demote-to-helper
// invocation, which such a driver cannot read, so a build that has this path holds each shader a second time, compiled for
// Vulkan 1.1 (tools/hlsl_spirv.py --legacy). The generated header names the pair here; the backend asks for the partner only
// on that path, so with Vulkan 1.3 the shaders are the same bytes as without it.
#pragma once

#include <cstddef>
#include <unordered_map>
#include <utility>

namespace rhi::legacy
{
    using ShaderPairs = std::unordered_map<const void *, std::pair<const void *, size_t>>;

    inline ShaderPairs &shaderPairs() // filled while the program's globals are set up, read only after
    {
        static ShaderPairs pairs;
        return pairs;
    }

    inline bool pairShader(const void *shader, const void *old, size_t oldSize)
    {
        shaderPairs()[shader] = {old, oldSize};
        return true;
    }
}
