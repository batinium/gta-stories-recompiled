// See png_picture.h.
#include "ui/png_picture.h"

#include "platform/platform.h" // inflate
#include "util/bytes.h"
#include "util/png.h"

#include <algorithm>
#include <cstring>

namespace ui
{
    bool thumbnailOfPng(const std::vector<uint8_t> &f, int &width, int &height, std::vector<uint8_t> &rgba, std::string &why)
    {
        static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        if (f.size() < 33 || std::memcmp(f.data(), sig, 8) != 0)
        {
            why = "not a PNG (JPEG previews are not supported)";
            return false;
        }
        uint32_t w = 0, h = 0;
        int depth = 0, ctype = 0, interlace = 0;
        std::vector<uint8_t> idat, plte, trns;
        size_t o = 8;
        while (o + 12 <= f.size())
        {
            const uint32_t len = sa_util::be32(&f[o]);
            const std::string type(reinterpret_cast<const char *>(&f[o + 4]), 4);
            if (o + 12ull + len > f.size())
                break;
            const uint8_t *d = &f[o + 8];
            if (type == "IHDR" && len >= 13)
            {
                w = sa_util::be32(d);
                h = sa_util::be32(d + 4);
                depth = d[8];
                ctype = d[9];
                interlace = d[12];
            }
            else if (type == "PLTE")
                plte.assign(d, d + len);
            else if (type == "tRNS")
                trns.assign(d, d + len);
            else if (type == "IDAT")
                idat.insert(idat.end(), d, d + len);
            else if (type == "IEND")
                break;
            o += 12ull + len;
        }
        if (!w || !h || w > 8192 || h > 8192)
        {
            why = "bad or huge size";
            return false;
        }
        if (interlace || (depth != 8 && depth != 16))
        {
            why = "interlaced or low bit depth PNG not supported";
            return false;
        }
        const int channels = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
        if (!channels || (ctype == 3 && (depth != 8 || plte.empty())))
        {
            why = "unsupported PNG colour type";
            return false;
        }
        const int bps = depth / 8, bpp = channels * bps;
        const size_t stride = static_cast<size_t>(w) * bpp;
        std::vector<uint8_t> raw;
        if (!platform::inflate(idat.data(), idat.size(), false, (stride + 1) * h + 16, raw) || raw.size() < (stride + 1) * h)
        {
            why = "damaged PNG data";
            return false;
        }
        std::vector<uint8_t> img(stride * h);
        for (uint32_t y = 0; y < h; ++y)
        {
            const uint8_t ft = raw[y * (stride + 1)];
            const uint8_t *src = &raw[y * (stride + 1) + 1];
            uint8_t *dst = &img[y * stride];
            const uint8_t *up = y ? &img[(y - 1) * stride] : nullptr;
            sa_util::pngUnfilterRow(ft, src, dst, up, stride, static_cast<size_t>(bpp));
        }
        // RGBA, downscaled by box averaging to at most 256 px
        const uint32_t step = std::max<uint32_t>(1, (std::max(w, h) + 255) / 256);
        width = static_cast<int>(w / step);
        height = static_cast<int>(h / step);
        rgba.assign(static_cast<size_t>(width) * height * 4, 255);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                unsigned acc[4] = {0, 0, 0, 0};
                for (uint32_t dy = 0; dy < step; ++dy)
                    for (uint32_t dx = 0; dx < step; ++dx)
                    {
                        const uint8_t *p = &img[(static_cast<size_t>(y) * step + dy) * stride + (static_cast<size_t>(x) * step + dx) * bpp];
                        unsigned px[4] = {0, 0, 0, 255};
                        if (ctype == 0)
                            px[0] = px[1] = px[2] = p[0];
                        else if (ctype == 2)
                            px[0] = p[0], px[1] = p[bps], px[2] = p[2 * bps];
                        else if (ctype == 3)
                        {
                            const size_t i = p[0] * 3ull;
                            if (i + 2 < plte.size())
                                px[0] = plte[i], px[1] = plte[i + 1], px[2] = plte[i + 2];
                            if (p[0] < trns.size())
                                px[3] = trns[p[0]];
                        }
                        else if (ctype == 4)
                            px[0] = px[1] = px[2] = p[0], px[3] = p[bps];
                        else
                            px[0] = p[0], px[1] = p[bps], px[2] = p[2 * bps], px[3] = p[3 * bps];
                        for (int k = 0; k < 4; ++k)
                            acc[k] += px[k];
                    }
                uint8_t *q = &rgba[(static_cast<size_t>(y) * width + x) * 4];
                for (int k = 0; k < 4; ++k)
                    q[k] = static_cast<uint8_t>(acc[k] / (step * step));
            }
        return true;
    }
}
