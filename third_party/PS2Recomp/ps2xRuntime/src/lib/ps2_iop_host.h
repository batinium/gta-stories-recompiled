#pragma once

#include "ps2x/iop/iop_host.h"
#include "runtime/ps2_host_std.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

class PS2Runtime;
namespace ps2_iop_native
{
    // [sa] a native driver runs (setClock): the emulated IOP stays on the game thread. Here, not in runtime/ps2_iop_native.h:
    // the headers in include/ are the recompiled code's interface (tools/pack_abi_check.py)
    [[nodiscard]] bool hasClock();
}
namespace ps2x::iop
{
    class IopSubsystem;
}
struct R5900Context;

class PS2IopHostAdapter final : public ps2x::iop::IopHost
{
public:
    class CallScope
    {
    public:
        CallScope() = default;
        CallScope(PS2IopHostAdapter &owner, R5900Context *context, uint8_t *rdram);
        ~CallScope();

        CallScope(const CallScope &) = delete;
        CallScope &operator=(const CallScope &) = delete;
        CallScope(CallScope &&other) noexcept;
        CallScope &operator=(CallScope &&other) noexcept;

        [[nodiscard]] uint64_t token() const { return m_token; }

    private:
        void release();

        std::unique_lock<std::recursive_mutex> m_lock;
        PS2IopHostAdapter *m_owner = nullptr;
        R5900Context *m_previousContext = nullptr;
        uint8_t *m_previousRdram = nullptr;
        uint64_t m_previousToken = 0;
        uint64_t m_token = 0;
    };

    // [sa] The IOP thread (PS2X_IOP_THREAD, default on; docs/PERFORMANCE.md "The sound processor on its own thread").
    // The emulated IOP and its SPU2 run on a thread of their own, paced by the host clock, in slices of 0.25 ms of IOP
    // time. Everything else that touches the IOP (an RPC, a transfer, its memory, a module load, a reset) holds this
    // lock and so runs between two slices. What the IOP thread sends to the EE (memory writes, SIF commands) waits in a
    // mailbox, in order, and the game thread delivers it where the IOP used to run: at its checkpoints, and before every
    // access of its own. The IOP thread never waits for the game thread.
    class Access
    {
    public:
        explicit Access(PS2IopHostAdapter &owner, bool rpc = false);
        ~Access();
        Access(const Access &) = delete;
        Access &operator=(const Access &) = delete;

    private:
        PS2IopHostAdapter &m_owner;
        int64_t m_startNs = 0; // PS2X_IOP_STATS, an RPC
    };
    // For threads that only look (debug panel, watchdog): false when the IOP stayed busy for `ms`. unlock() after true.
    bool tryAccess(int ms);
    void endTryAccess() { m_iopMutex.unlock(); }

    // Game thread: `eeCycles` passed. Starts the thread the first time, delivers the mailbox. `iop` is what it runs.
    void feedThread(ps2x::iop::IopSubsystem &iop, uint64_t eeCycles);
    // Game thread: gives an RPC to the IOP thread and returns (false: not possible now, call it here). Its data is taken
    // now, as the DMA does; `done` runs on the game thread when the reply is in EE memory. Every later access of the game
    // thread comes after it: one that is still waiting by then is run by that access.
    bool startRpc(const ps2x::iop::RpcRequest &request, std::function<void(const ps2x::iop::RpcResult &)> done);
    void finishRpcs(); // game thread: all of them are done when it returns
    void stopThread(); // joins it; the next feedThread starts it again
    static bool statsOn(); // PS2X_IOP_STATS=1: a line every 5 s
    void noteInlineRun(int64_t ns); // PS2X_IOP_THREAD=0: time of one IOP batch on the game thread (statistics)

    explicit PS2IopHostAdapter(PS2Runtime &runtime);
    ~PS2IopHostAdapter() override;

    [[nodiscard]] CallScope enterCall(R5900Context *context,
                                      uint8_t *rdram = nullptr);

    bool readGuest(uint32_t address, void *destination, size_t size) const override;
    bool writeGuest(uint32_t address, const void *source, size_t size) override;
    bool zeroGuest(uint32_t address, size_t size) override;
    bool normalizeGuestAddress(uint32_t address, uint32_t &normalized) const override;
    bool readIopMemory(uint32_t address, void *destination, size_t size) const override;
    bool writeIopMemory(uint32_t address, const void *source, size_t size) override;
    bool zeroIopMemory(uint32_t address, size_t size) override;
    bool normalizeIopAddress(uint32_t address, uint32_t &normalized) const override;
    uint32_t allocateIopHandle(ps2x::iop::IopHandleKind kind) override;
    uint32_t allocateGuest(uint32_t size, uint32_t alignment) override;
    void freeGuest(uint32_t address) override;

    void audioSamples(const int16_t *stereo, uint32_t frames) override; // [gta-recomp] SPU2 mix -> host
    void audioCommand(uint32_t sid,
                      uint32_t function,
                      ps2x::iop::GuestBuffer send,
                      ps2x::iop::GuestBuffer receive) override;

    std::string hostPath(ps2x::iop::HostPathKind kind) const override;
    std::string translateGuestPath(std::string_view path) const override;
    uint64_t openHostFile(std::string_view path) override;
    bool hostFileSize(uint64_t handle, uint64_t &size) const override;
    bool readHostFile(uint64_t handle,
                      uint64_t offset,
                      void *destination,
                      size_t size,
                      size_t &bytesRead) override;
    void closeHostFile(uint64_t handle) override;
    bool findDiscFile(std::string_view path, uint32_t &lsn, uint32_t &size, bool &isDirectory) const override; // [gta-recomp]
    bool readDiscSectors(uint32_t lsn, uint32_t sectors, void *destination) const override;               // [gta-recomp]

    int32_t memoryCard(const ps2x::iop::MemoryCardRequest &request) override;

    bool hasGuestFunction(uint32_t address) const override;
    bool invokeGuestFunction(uint64_t callToken,
                             uint32_t address,
                             uint32_t a0,
                             uint32_t a1,
                             uint32_t a2,
                             uint32_t a3,
                             uint32_t *resultAddress) override;
    bool sendSifCommand(uint32_t commandId, const void *packet, size_t packetSize) override;
    uint32_t eeRpcServer(uint32_t sid) const override; // [sa]

    void log(ps2x::iop::LogLevel level, std::string_view message) override;

private:
    friend class CallScope;

    struct Mail // IOP thread -> EE, delivered by the game thread
    {
        enum class Kind : uint8_t { Write, Zero, Command, Done } kind = Kind::Write;
        uint32_t address = 0; // Command: the command id
        uint32_t size = 0;
        std::vector<uint8_t> data;
        std::function<void()> done; // Done: an RPC's end
    };
    struct Rpc // game thread -> IOP
    {
        ps2x::iop::RpcRequest request;
        std::vector<uint8_t> payload;
        std::function<void(const ps2x::iop::RpcResult &)> done;
    };
    bool runRpcs(); // m_iopMutex held, either thread
    static bool onIopThread();
    void post(Mail &&mail);
    void deliverMail();
    void threadMain(ps2x::iop::IopSubsystem &iop, ps2x::FpControl fp);
    void reportStats(bool threaded);

    ps2x::RecursiveMutex m_iopMutex;
    std::atomic<int> m_iopWaiters{0}; // threads that want m_iopMutex: the IOP thread lets them in between slices
    ps2x::Thread m_thread;
    std::thread::id m_eeThread{};     // the game thread (set by feedThread)
    std::atomic<bool> m_threadStop{false};
    std::mutex m_sleepMutex;
    std::condition_variable m_sleepCv;
    alignas(64) std::atomic<uint64_t> m_fedCycles{0}; // written by the game thread only
    std::atomic<bool> m_hasMail{false};
    alignas(64) std::mutex m_mailMutex;
    std::deque<Mail> m_mail;
    std::deque<Rpc> m_rpcs; // m_mailMutex; taken out with m_iopMutex held, so who has that knows none is half done
    std::atomic<bool> m_hasRpc{false};
    const Rpc *m_runningRpc = nullptr; // m_iopMutex: readGuest gives its payload
    ps2x::iop::IopSubsystem *m_iop = nullptr;
    struct Stats
    {
        std::atomic<uint64_t> rpcs{0}, accesses{0}, waits{0}, mails{0}, mailBytes{0}, slices{0}, capped{0}, frozen{0}, async{0}, helped{0};
        std::atomic<int64_t> rpcNs{0}, waitNs{0}, waitMaxNs{0}, busyNs{0}, sliceMaxNs{0};
    } m_iopStats;

    bool guestRange(uint32_t address, size_t size, uint8_t *&begin) const;

    PS2Runtime &m_runtime;
    std::recursive_mutex m_callMutex;
    R5900Context *m_activeContext = nullptr;
    uint8_t *m_activeRdram = nullptr;
    uint64_t m_activeToken = 0;
    uint64_t m_nextToken = 1;
    struct HostFile
    {
        std::FILE *stream = nullptr;
        uint64_t size = 0u;
        bool onDisc = false;      // [gta-recomp] served from the mapped disc image
        uint64_t discOffset = 0u; // byte offset of the file in the image
    };
    mutable std::mutex m_hostFileMutex;
    std::unordered_map<uint64_t, HostFile> m_hostFiles;
    uint64_t m_nextHostFileHandle = 1u;
};
