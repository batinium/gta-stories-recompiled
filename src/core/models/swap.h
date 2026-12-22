// [core] Models of another version of a game (a host mesh with host textures) drawn in place of the console model, by the native
// world renderer: no game address, no entity list. The console model is recognised by its geometry, as the VU1 receives it.
//
// A RenderWare PS2 model file holds its meshes as ready-made DMA packets (the Native Data PLG). Each mesh starts with a VU1 batch
// (MSCAL) whose first UNPACK is the batch's positions. firstBatchKeys() makes the key of those positions as the VU1 holds them
// (FNV-1a over the x, y, z words of every vertex); a native renderer computes the same key of a batch it is about to draw, looks it up
// here, and draws the host model with the batch's window matrix instead of the batch and of the rest of the console model.
//
// A model is loaded the first time it is seen (on a thread of its own): until then the console model is drawn.
#pragma once

#include "core/models/nif.h"
#include "core/rw/teximage.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class GS;

namespace core::modelswap
{
    // FNV-1a of position words, one step: the key a native renderer computes of a batch's positions
    constexpr uint64_t kKeyStart = 0xcbf29ce484222325ull;
    inline uint64_t keyStep(uint64_t key, uint32_t word) { return (key ^ word) * 0x100000001b3ull; }

    // the key of each mesh's first batch, in the order of the file's meshes; empty when it is no PS2 native geometry
    std::vector<uint64_t> firstBatchKeys(const uint8_t *file, size_t size);

    struct Vertex // the world shader's 32-byte vertex (GSNativeDraw::VcsWorld)
    {
        float pos[3];
        float uv[3];
        uint8_t colour[4];
        uint32_t unused;
    };

    struct HostMesh
    {
        std::vector<Vertex> strip; // one triangle strip, the triangles joined by degenerate ones
        uint64_t meshKey = 0;
        uint64_t texture = 0;      // a host texture (uploadPicture), 0: the mesh is left out
        bool blend = false;
    };

    struct HostModel
    {
        std::string name;
        std::vector<HostMesh> meshes;
        size_t textureBytes = 0;
    };

    // a host texture for native draws: at most `side` pixels a side (0: what the graphics chip takes), with mips; returns its key
    uint64_t uploadPicture(core::rw::teximage::Image image, uint32_t side = 0);
    // a mesh of a model file, its colours scaled by `colourScale` (the console's vertex colours are about half the host's)
    HostMesh meshOf(const nif::Mesh &mesh, uint64_t texture, float colourScale);

    using Loader = std::function<std::shared_ptr<const HostModel>(std::string &why)>;
    // Models to draw instead: `keys` are the console model's firstBatchKeys (the first one draws the host model, every one leaves
    // its console mesh out), `load` makes the host model on the loading thread.
    void addModel(const std::string &name, const std::vector<uint64_t> &keys, Loader load);
    size_t modelCount();

    // A native renderer's batch that starts a mesh (MSCAL): what to do with it and with the batches that continue the mesh.
    struct Hit
    {
        const HostModel *model = nullptr; // ready: draw this (when `first`) and leave the batch out
        bool first = false;
    };
    Hit findBatch(uint64_t key);
    void setDrawing(bool on); // off: every console model is drawn again (the loaded ones stay loaded)

    // Draws `model`. `constants`: the batch's VcsWorld constants as the caller would draw it (window and texture matrix 0..27,
    // fog 40..43, clip rows 44..59); `colour`: per lane the factor the batch's vertex colours get (28..31). prim: the batch's
    // TRISTRIP | IIP and FGE bits.
    bool submit(GS &gs, const HostModel &model, const float *constants, const float *colour, uint64_t prim);

    // what was loaded, drawn, left out (for a control command)
    std::string report();
}
