// [sa] The asynchronous VIF1 chain walk completes the channel when the walk is done and not before (ps2_memory.cpp), and
// the write watch's ranges (ps2_write_watch_ranges.h) give a page a new generation whenever its bytes may have changed.
#include "MiniTest.h"
#include "runtime/ps2_chain_async.h"
#include "runtime/ps2_memory.h"
#include "runtime/ps2_render_worker.h"
#include "runtime/ps2_write_watch_ranges.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

namespace
{
    constexpr uint32_t kVif1 = 0x10009000u, kDStat = 0x1000E010u, kChain = 0x00030000u;
    constexpr uint32_t kGif = 0x1000A000u, kGifStat = 0x10003020u, kGifChain = 0x00060000u;

    void writeTag(PS2Memory &mem, uint32_t at, uint32_t id, uint32_t qwc, uint32_t addr)
    {
        mem.write32(at, (id << 28) | qwc);
        mem.write32(at + 4u, addr);
        mem.write32(at + 8u, 0u); // VIF NOPs
        mem.write32(at + 12u, 0u);
    }

    void kick(PS2Memory &mem, bool deferrable)
    {
        mem.writeIORegister(kVif1 + 0x30u, kChain);
        ps2chain::setKickDeferrable(deferrable);
        mem.writeIORegister(kVif1, 0x145u);
        ps2chain::setKickDeferrable(false);
    }

    void kickGif(PS2Memory &mem, bool deferrable)
    {
        mem.writeIORegister(kGif + 0x30u, kGifChain);
        mem.writeIORegister(kGif + 0x20u, 0u);
        ps2chain::setKickDeferrable(deferrable);
        mem.writeIORegister(kGif, 0x104u);
        ps2chain::setKickDeferrable(false);
    }
}

void register_ps2_chain_async_tests()
{
    MiniTest::Case("PS2ChainAsync", [](TestCase &tc)
    {
        tc.Run("write watch ranges: no changed page keeps its generation", [](TestCase &t)
        {
            constexpr uint32_t kPages = 3000u; // not a whole number of blocks
            std::vector<uint8_t> dirty(kPages, 0);
            std::vector<uint32_t> bytes(kPages, 0), gens(kPages, 1u); // a page's "bytes": a counter
            struct Kept
            {
                uint32_t page = 0, gen = 0, value = 0;
            };
            std::vector<Kept> kept;
            ps2writewatch::Ranges ranges;
            ranges.configure(kPages);
            uint64_t scanned = 0;
            auto scan = [&](uint32_t first, uint32_t pages) {
                scanned += pages;
                for (uint32_t p = first; p < first + pages; ++p)
                    if (dirty[p])
                    {
                        dirty[p] = 0;
                        ++gens[p];
                    }
            };
            std::mt19937 rng(7u);
            uint32_t wrong = 0, reused = 0;
            for (uint32_t kickNo = 0; kickNo < 4000u; ++kickNo)
            {
                for (int i = 0; i < 20; ++i)
                {
                    const uint32_t p = rng() % kPages;
                    ++bytes[p];
                    dirty[p] = 1;
                }
                ranges.beginKick();
                // long quiet spells for the upper blocks, so that blocks go idle and come back
                const uint32_t span = (kickNo / 600u) % 2u ? 700u : kPages;
                for (int i = 0; i < 12; ++i)
                {
                    const uint32_t p = rng() % span;
                    ranges.touch(p, 1u, gens, scan);
                    bool found = false;
                    for (Kept &k : kept)
                        if (k.page == p)
                        {
                            found = true;
                            if (k.gen == gens[p])
                            {
                                ++reused;
                                wrong += k.value != bytes[p];
                            }
                            k = {p, gens[p], bytes[p]};
                        }
                    if (!found)
                        kept.push_back({p, gens[p], bytes[p]});
                }
            }
            t.Equals(wrong, 0u, "a page with an unchanged generation holds the bytes it held then");
            t.IsTrue(reused > 1000u, "unchanged pages are recognised");
            t.IsTrue(scanned < uint64_t(kPages) * 4000u, "less than everything is scanned");
        });

        tc.Run("asynchronous walk: the channel is busy until the walk is done", [](TestCase &t)
        {
            // read once, at the first kick: both walks made and compared, the asynchronous one 5 ms late
#if defined(_WIN32)
            _putenv_s("PS2X_CHAIN_ASYNC", "verify");
            _putenv_s("PS2X_GIF_CHAIN_ASYNC", "1"); // default off since 0.1.3 work: the tests test the walk
            _putenv_s("PS2X_CHAIN_ASYNC_DELAY_US", "5000");
#else
            setenv("PS2X_CHAIN_ASYNC", "verify", 1);
            setenv("PS2X_GIF_CHAIN_ASYNC", "1", 1);
            setenv("PS2X_CHAIN_ASYNC_DELAY_US", "5000", 1);
#endif
            ps2_render_worker::configure(true);
            PS2Memory mem;
            t.IsTrue(mem.initialize(), "PS2Memory initialize should succeed");
            writeTag(mem, kChain, 3u, 2u, 0x00040000u); // REF
            writeTag(mem, kChain + 16u, 7u, 0u, 0u);    // END
            static std::vector<uint64_t> events;        // (the hook runs before the walk counts as done: read after it)
            events.clear();
            ps2chain::setAsyncDoneHook([](void *, uint64_t serial) { events.push_back(serial); }, nullptr);

            kick(mem, true);
            t.IsTrue(ps2chain::asyncWalkPending(), "the walk is in flight");
            t.IsFalse(mem.hasCompletedDmacCauses(), "no completion at the kick");
            ps2chain::waitAsyncWalk();
            t.IsFalse(mem.hasCompletedDmacCauses(), "nor when the walk is done, before its event");
            t.Equals(events.size(), size_t(1), "one event");
            ps2chain::completeAsyncWalk(events.empty() ? 0u : events[0] + 1u);
            t.IsTrue(ps2chain::asyncWalkPending(), "another walk's event does not complete it");
            ps2chain::completeAsyncWalk(events.empty() ? 0u : events[0]);
            t.IsFalse(ps2chain::asyncWalkPending(), "its event does");
            t.Equals(mem.consumeCompletedDmacCauses().size(), size_t(1), "one DMAC cause");
            t.Equals(mem.readIORegister(kVif1 + 0x30u), kChain + 16u, "TADR at the END tag, as a walk at the kick leaves it");

            kick(mem, true);
            t.Equals(mem.readIORegister(kVif1) & 0x100u, 0u, "a CHCR read waits for the walk: STR clear");
            t.IsFalse(ps2chain::asyncWalkPending(), "and the channel has completed");
            t.Equals(mem.consumeCompletedDmacCauses().size(), size_t(1), "with its cause");

            mem.writeIORegister(kDStat, 2u); // the bit of channel 1 cleared
            kick(mem, true);
            t.Equals(mem.readIORegister(kDStat) & 2u, 0u, "D_STAT has no bit for a busy channel");
            t.IsTrue(ps2chain::asyncWalkPending(), "and reading it does not wait");
            ps2chain::finishAsyncWalk();
            t.Equals(mem.readIORegister(kDStat) & 2u, 2u, "it has it once the DMA is done");
            mem.consumeCompletedDmacCauses();

            kick(mem, true);
            kick(mem, true); // the second waits for the first
            t.Equals(mem.consumeCompletedDmacCauses().size(), size_t(1), "the first completed before the second began");
            ps2chain::finishAsyncWalk();
            t.Equals(mem.consumeCompletedDmacCauses().size(), size_t(1), "then the second");

            kick(mem, false);
            t.IsFalse(ps2chain::asyncWalkPending(), "a kick from anywhere else is walked at once");
            t.Equals(mem.consumeCompletedDmacCauses().size(), size_t(1), "and completes at once");

            // the check itself: equal walks count as equal, data overwritten before the DMA is done is found
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            const ps2chain::VerifyCounts clean = ps2chain::asyncVerifyCounts();
            t.Equals(clean.compared, uint64_t(5), "every asynchronous walk was compared");
            t.Equals(clean.differed, uint64_t(0), "and nothing changed under them");
            kick(mem, true);
            mem.write32(0x00040010u, 0x12345678u); // the payload, while the channel is busy
            ps2chain::finishAsyncWalk();
            mem.consumeCompletedDmacCauses();
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            t.Equals(ps2chain::asyncVerifyCounts().differed, uint64_t(1), "a write into a busy chain is found");

            // a texture: the asynchronous walk takes it from the image store, compared as the bytes it stands for
            const auto kickTexture = [&] {
                writeTag(mem, kChain, 3u, 32u, 0x00050000u);
                mem.write32(kChain + 12u, 0x50000020u); // DIRECT of the payload's 32 qwords
                kick(mem, true);
            };
            const ps2chain::VerifyCounts before = ps2chain::asyncVerifyCounts();
            for (uint32_t i = 0; i < 3u; ++i) // made, reused, written in between
            {
                if (i == 2u)
                    mem.write32(0x00050100u, 77u);
                kickTexture();
                ps2chain::finishAsyncWalk();
                mem.consumeCompletedDmacCauses();
            }
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            t.Equals(ps2chain::asyncVerifyCounts().compared - before.compared, uint64_t(3), "three texture chains compared");
            t.Equals(ps2chain::asyncVerifyCounts().differed - before.differed, uint64_t(0), "a stored texture is what RAM holds");
            kickTexture();
            mem.write32(0x00050100u, 78u);
            ps2chain::finishAsyncWalk();
            mem.consumeCompletedDmacCauses();
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            t.Equals(ps2chain::asyncVerifyCounts().differed - before.differed, uint64_t(1), "a texture written under the walk is found");

            // an observer's marks (PC models): made from the chain's record they are the same however late the walk is; made from
            // the game's state at the time of the walk they are not
            static std::atomic<uint32_t> state{1u};
            static std::atomic<bool> observing{false}, live{false};
            ps2chain::setKickRecordSource([](uint32_t) -> ps2chain::KickRecord { return std::make_shared<const uint32_t>(state.load()); });
            ps2chain::setObserverActive([] { return observing.load(); });
            ps2chain::setAsyncWithObserver(true);
            ps2chain::addTagObserver([](uint32_t, uint32_t id, uint32_t, uint32_t, uint32_t, uint64_t, uint32_t, bool) -> uint32_t {
                if (!observing || id != 3u)
                    return 0u;
                const uint32_t value = live ? state.load() : *static_cast<const uint32_t *>(ps2chain::kickRecord().get());
                return ps2chain::kReplaceWithMark | ps2chain::kSkipWithMark | value;
            });
            observing = true;
            writeTag(mem, kChain, 3u, 2u, 0x00040000u);
            const auto kickObserved = [&] {
                const uint64_t differed = ps2chain::asyncVerifyCounts().differed;
                for (int i = 0; i < 3; ++i) // (the first chain parsed again makes no marks)
                {
                    kick(mem, true);
                    t.IsTrue(ps2chain::asyncWalkPending(), "an observed chain is walked beside the game");
                    ++state;
                    ps2chain::finishAsyncWalk();
                    mem.consumeCompletedDmacCauses();
                }
                ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
                return ps2chain::asyncVerifyCounts().differed - differed;
            };
            t.Equals(kickObserved(), uint64_t(0), "marks from the record do not change with the game");
            live = true;
            t.Equals(kickObserved(), uint64_t(3), "marks from the live state do, and the compare finds it");
            observing = live = false;
            ps2chain::setKickRecordSource(nullptr);

            // the GIF channel's texture chain (PS2X_GIF_CHAIN_ASYNC): beside a VIF1 walk, with an end of its own
            static std::vector<uint8_t> gifSeen; // (render worker; read after a fence)
            gifSeen.clear();
            mem.setGifPacketCallback([](const uint8_t *data, uint32_t bytes) { gifSeen.insert(gifSeen.end(), data, data + bytes); });
            std::vector<uint8_t> expected;
            for (uint32_t i = 0; i < 128u; i += 4u)
            {
                mem.write32(0x00061000u + i, 0x01010101u * (i / 4u + 1u));
                expected.insert(expected.end(), 4u, static_cast<uint8_t>(i / 4u + 1u));
            }
            writeTag(mem, kGifChain, 3u, 8u, 0x00061000u); // REF of 8 qwords
            writeTag(mem, kGifChain + 16u, 7u, 0u, 0u);    // END
            kickGif(mem, false); // at the kick: what the asynchronous one must leave too
            t.IsFalse(ps2chain::asyncWalkPending(), "a GIF kick from anywhere else is walked at once");
            t.IsTrue(mem.consumeCompletedDmacCauses() == std::vector<uint32_t>{2u}, "its cause at once");
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            t.IsTrue(gifSeen == expected, "the GIF gets the payload");
            const uint32_t chcr = mem.readIORegister(kGif), tadr = mem.readIORegister(kGif + 0x30u), gifStat = mem.readIORegister(kGifStat);
            gifSeen.clear();

            const ps2chain::VerifyCounts gifBefore = ps2chain::asyncVerifyCounts();
            events.clear();
            mem.writeIORegister(kDStat, 4u);
            kickGif(mem, true);
            kick(mem, true);
            t.Equals(mem.readIORegister(kDStat) & 4u, 0u, "no D_STAT bit while the GIF channel is busy");
            t.IsFalse(mem.hasCompletedDmacCauses(), "both channels are busy, neither kick waited");
            ps2chain::waitAsyncWalk();
            t.Equals(events.size(), size_t(2), "an event for each");
            if (events.size() == 2u)
            {
                ps2chain::completeAsyncWalk(events[0]);
                t.IsTrue(mem.consumeCompletedDmacCauses() == std::vector<uint32_t>{2u}, "the GIF channel's end first");
                t.IsTrue(ps2chain::asyncWalkPending(), "the VIF1 channel is still busy");
                ps2chain::completeAsyncWalk(events[1]);
                t.IsTrue(mem.consumeCompletedDmacCauses() == std::vector<uint32_t>{1u}, "then the VIF1 channel's");
            }
            t.IsFalse(ps2chain::asyncWalkPending(), "none left");
            t.Equals(mem.readIORegister(kGif), chcr, "CHCR as a walk at the kick leaves it");
            t.Equals(mem.readIORegister(kGif + 0x30u), tadr, "TADR too");
            t.Equals(mem.readIORegister(kGif + 0x20u), 0u, "QWC 0");
            t.Equals(mem.readIORegister(kGifStat), gifStat, "GIF_STAT too");
            t.Equals(mem.readIORegister(kDStat) & 4u, 4u, "D_STAT has the bit");
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            t.IsTrue(gifSeen == expected, "the GIF gets the same bytes, once");

            kickGif(mem, true);
            kick(mem, true);
            t.Equals(mem.readIORegister(kGif) & 0x100u, 0u, "a CHCR read waits for the GIF channel");
            t.IsTrue(mem.consumeCompletedDmacCauses() == std::vector<uint32_t>{2u}, "and for that one only");
            t.IsTrue(ps2chain::asyncWalkPending(), "the VIF1 walk is still in flight");
            kickGif(mem, true);
            ps2chain::finishAsyncWalk();
            t.IsTrue(mem.consumeCompletedDmacCauses() == std::vector<uint32_t>{2u, 1u}, "finishAsyncWalk ends both");
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            ps2chain::VerifyCounts gifNow = ps2chain::asyncVerifyCounts();
            t.Equals(gifNow.gifCompared - gifBefore.gifCompared, uint64_t(3), "every asynchronous GIF walk was compared");
            t.Equals(gifNow.differed - gifBefore.differed, uint64_t(0), "and nothing differed");
            kickGif(mem, true);
            mem.write32(0x00061010u, 0x12345678u);
            ps2chain::finishAsyncWalk();
            mem.consumeCompletedDmacCauses();
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            gifNow = ps2chain::asyncVerifyCounts();
            t.Equals(gifNow.gifDiffered - gifBefore.gifDiffered, uint64_t(1), "a write into a busy GIF chain is found");

            // a texture rewritten in place right after the kick (the game's rain grain, 0x51A7E0): the write waits for the walks, and a
            // chain kicked during the write is walked at the kick
            mem.write32(0x00061010u, 0x05050505u);
            const ps2chain::VerifyCounts writeBefore = ps2chain::asyncVerifyCounts();
            for (uint32_t i = 0; i < 20u; ++i)
            {
                kickGif(mem, true);
                kick(mem, true);
                ps2chain::beginTextureWrite(0x00061000u);
                t.IsTrue(ps2chain::asyncWalkPending(), "the write waits for the bytes, it does not complete the channels");
                for (uint32_t at = 0; at < 128u; at += 4u)
                    mem.write32(0x00061000u + at, 0x01000000u * i + at);
                if (i == 10u)
                {
                    ps2chain::finishAsyncWalk();
                    mem.consumeCompletedDmacCauses();
                    kickGif(mem, true);
                    t.IsFalse(ps2chain::asyncWalkPending(), "kicked while the texture is written: at the kick");
                    mem.write32(0x00061000u, 0x0BADF00Du);
                }
                ps2chain::endTextureWrite(0x00061000u);
                t.IsFalse(ps2chain::textureWriteOpen(), "the write is over");
                ps2chain::finishAsyncWalk();
                mem.consumeCompletedDmacCauses();
            }
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            gifNow = ps2chain::asyncVerifyCounts();
            t.Equals(gifNow.gifCompared - writeBefore.gifCompared, uint64_t(20), "twenty GIF walks beside the game");
            t.Equals(gifNow.differed - writeBefore.differed, uint64_t(0), "a texture written in place does not reach the chain before it");
            for (uint32_t i = 0; i < 128u; i += 4u)
                mem.write32(0x00061000u + i, 0x01010101u * (i / 4u + 1u));

            // switched while a GIF walk is in flight (`gifchain off`): that walk ends as it began, the next kick is the old way
            mem.write32(0x00061010u, 0x05050505u);
            gifSeen.clear();
            const ps2chain::GifCounts flip = ps2chain::gifCounts();
            t.IsTrue(flip.on && flip.possible, "on by default");
            kickGif(mem, true);
            ps2chain::setGifAsync(false);
            t.IsTrue(ps2chain::asyncWalkPending(), "switching does not end a walk");
            t.IsFalse(mem.hasCompletedDmacCauses(), "nor complete the channel");
            kickGif(mem, true);
            t.IsFalse(ps2chain::asyncWalkPending(), "off: walked at the kick");
            t.IsTrue(mem.consumeCompletedDmacCauses() == std::vector<uint32_t>{2u, 2u}, "after the walk before it");
            kick(mem, true);
            t.IsTrue(ps2chain::asyncWalkPending(), "the VIF1 chains go on beside the game");
            ps2chain::finishAsyncWalk();
            mem.consumeCompletedDmacCauses();
            ps2chain::setGifAsync(true);
            kickGif(mem, true);
            t.IsTrue(ps2chain::asyncWalkPending(), "and on again from the next kick");
            ps2chain::finishAsyncWalk();
            mem.consumeCompletedDmacCauses();
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            const std::vector<uint8_t> once = expected;
            for (int i = 0; i < 2; ++i)
                expected.insert(expected.end(), once.begin(), once.end());
            t.IsTrue(gifSeen == expected, "each of the three chains reached the GIF once, unchanged");
            t.Equals(ps2chain::gifCounts().kicks - flip.kicks, uint64_t(3), "three kicks counted");
            t.Equals(ps2chain::gifCounts().async - flip.async, uint64_t(2), "two of them beside the game");

            ps2chain::setWalkNowPredicate([] { return true; });
            kickGif(mem, true);
            t.IsFalse(ps2chain::asyncWalkPending(), "a GIF chain is not deferred while the game waits");
            mem.consumeCompletedDmacCauses();
            kick(mem, true);
            t.IsFalse(ps2chain::asyncWalkPending(), "nor deferred while the game waits for it");
            ps2chain::setWalkNowPredicate(nullptr);
            ps2chain::stopAsyncWalks();
            ps2_render_worker::fence(ps2_render_worker::FenceReason::Other);
            ps2_render_worker::configure(false);
        });
    });
}
