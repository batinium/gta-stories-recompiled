// The ffmpeg encoder of the recording (src/core/capture/record_ffmpeg.cpp) without the game. Run: python3 tools/record_ffmpeg_check.py
// argv: the folder to write in (its name has a space and a quote), then the programs: ffmpeg, one that stops early, one that does
// not join. Prints one line per case; the tool looks at the files.
#include "core/capture/record_encoder.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace core::record;

static void makeRecording(const char *name, const std::string &dir, const std::string &ffmpeg, int w, int h, int frames, int gapAt = -1, int gap = 0)
{
    EncoderConfig c;
    c.path = dir + "/" + name + ".mp4";
    c.width = w, c.height = h, c.fps = 30, c.videoKbps = 2000;
    c.ffmpeg = ffmpeg;
    std::unique_ptr<Encoder> e = makeFfmpegEncoder();
    std::string error;
    bool ok = e->start(c, error);
    if (ok)
    {
        const int pitch = w * 4 + 64; // a GPU row is longer than the picture's
        std::vector<uint8_t> px(static_cast<size_t>(pitch) * h);
        std::vector<int16_t> sound(1600 * 2);
        int64_t at = 0;
        for (int i = 0; i < frames && !e->broken(); ++i)
        {
            if (i == gapAt)
                at += gap;
            for (size_t k = 0; k < px.size(); ++k)
                px[k] = static_cast<uint8_t>(k / 7 + i * 5);
            for (size_t k = 0; k < sound.size(); ++k)
                sound[k] = static_cast<int16_t>((k * 331 + i) % 8000);
            e->video(px.data(), static_cast<uint32_t>(pitch), at);
            e->audio(sound.data(), 1600, at * 1600);
            ++at;
        }
        ok = e->finish(at, error);
    }
    std::printf("%s|%d|%s\n", name, ok ? 1 : 0, error.c_str());
}

int main(int argc, char **argv)
{
    if (argc < 5)
        return 2;
    const std::string dir = argv[1];
    makeRecording("even", dir, argv[2], 640, 448, 60);
    makeRecording("narrow", dir, argv[2], 1006, 1080, 30);
    makeRecording("small", dir, argv[2], 16, 16, 30);
    makeRecording("gap", dir, argv[2], 320, 240, 30, 15, 150);
    makeRecording("early", dir, argv[3], 640, 448, 90);
    makeRecording("nojoin", dir, argv[4], 640, 448, 30);
    makeRecording("bad", dir, argv[2], 641, 449, 30); // libx264 refuses odd sizes (recordingSize() never asks for one)
    makeRecording("missing", dir, dir + "/no such ffmpeg", 640, 448, 30);
    return 0;
}
