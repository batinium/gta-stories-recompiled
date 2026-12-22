#pragma once

#include <cstddef>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace ps2x::iop::detail
{
    class IopMemory
    {
    public:
        static constexpr uint32_t RamSize = 2u * 1024u * 1024u;
        static constexpr uint32_t ScratchBase = 0x1F800000u;
        static constexpr uint32_t ScratchSize = 0x400u;
        static constexpr uint32_t HardwareBase = 0x1F801000u;
        static constexpr uint32_t HardwareEnd = 0x1F900000u;
        static constexpr uint32_t Spu2Base = 0x1F900000u;
        static constexpr uint32_t Spu2End = 0x1FA00000u;
        static constexpr uint32_t SifBase = 0x1D000000u;
        static constexpr uint32_t SifEnd = 0x1D001000u;
        // [gta-recomp] was 0x120000 (832 KB heap). VCS modules end near 0x5E000 and its
        // streaming code wants ~1 MB more, as on a retail IOP where modules and heap share RAM.
        static constexpr uint32_t HeapBase = 0x00080000u;
        static constexpr uint32_t HeapLimit = 0x001F0000u;

        struct Allocation
        {
            uint32_t address = 0;
            uint32_t size = 0;
        };

        struct DmaStart
        {
            int irq = 0;
            uint64_t delayCycles = 0;
        };

        IopMemory();

        void reset();

        [[nodiscard]] uint8_t read8(uint32_t address) const;
        [[nodiscard]] uint16_t read16(uint32_t address) const;
        [[nodiscard]] uint32_t read32(uint32_t address) const
        {
            const uint32_t phys = physicalAddress(address); // [sa] RAM inline: every instruction fetch comes here
            if ((phys & 3u) == 0u && phys + 3u < RamSize)
            {
                uint32_t value;
                std::memcpy(&value, m_ram.data() + phys, sizeof(value));
                return value;
            }
            return read32Slow(address);
        }
        void write8(uint32_t address, uint8_t value);
        void write16(uint32_t address, uint16_t value);
        void write32(uint32_t address, uint32_t value);

        template <typename T>
        void storeRam(uint32_t phys, T value) // [sa] write8 / 16 / 32 for an aligned RAM address, inline
        {
            std::memcpy(m_ram.data() + phys, &value, sizeof(value));
            std::memset(m_owned.data() + phys, 1, sizeof(value));
        }

        [[nodiscard]] bool readRam(uint32_t address, void *destination, size_t size) const;
        [[nodiscard]] bool writeRam(uint32_t address, const void *source, size_t size);
        [[nodiscard]] bool zeroRam(uint32_t address, size_t size);
        [[nodiscard]] bool ownsRamRange(uint32_t address, size_t size) const;
        [[nodiscard]] bool isHardwareAddress(uint32_t address) const;
        [[nodiscard]] std::string readString(uint32_t address, size_t limit = 1024u) const;

        [[nodiscard]] uint32_t allocate(uint32_t size, uint32_t alignment = 16u, std::optional<uint32_t> fixed = std::nullopt);
        [[nodiscard]] bool freeAllocation(uint32_t address);
        [[nodiscard]] uint32_t maxFreeMemory() const;
        [[nodiscard]] uint32_t totalFreeMemory() const; // [sa]
        [[nodiscard]] std::optional<Allocation> allocationContaining(uint32_t address) const;

        [[nodiscard]] uint32_t interruptStatus() const noexcept { return m_interruptStatus; }
        [[nodiscard]] uint32_t interruptMask() const noexcept { return m_interruptMask; }
        [[nodiscard]] uint32_t interruptControl() const noexcept { return m_interruptControl; }
        void setInterruptStatus(uint32_t value) noexcept { m_interruptStatus = value; }
        void setInterruptMask(uint32_t value) noexcept { m_interruptMask = value; }
        void setInterruptControl(uint32_t value) noexcept { m_interruptControl = value & 1u; }

        [[nodiscard]] std::optional<DmaStart> takeDmaStart() noexcept;
        [[nodiscard]] std::span<const uint8_t> ram() const noexcept { return m_ram; }

        [[nodiscard]] static constexpr uint32_t physicalAddress(uint32_t address) noexcept { return address & 0x1FFFFFFFu; }
        void setSpu2(class IopSpu2 *spu2) noexcept { m_spu2 = spu2; } // [gta-recomp]

    private:
        [[nodiscard]] uint32_t read32Slow(uint32_t address) const; // anything but aligned RAM
        // [sa] the last value written to a hardware register (0: never). The page the sound driver polls (DMA, timers) is
        // an array: the map's lookups were 1% of the game thread
        [[nodiscard]] uint32_t storedHardware(uint32_t address) const
        {
            if (address - HardwareBase < kPageWords * 4u)
                return m_hardwarePage[(address - HardwareBase) >> 2u];
            const auto it = m_hardware.find(address);
            return it != m_hardware.end() ? it->second : 0u;
        }
        void storeHardware(uint32_t address, uint32_t value)
        {
            if (address - HardwareBase < kPageWords * 4u)
                m_hardwarePage[(address - HardwareBase) >> 2u] = value;
            else
                m_hardware[address] = value;
        }
        [[nodiscard]] uint32_t readHardware32(uint32_t address) const;
        void writeHardware32(uint32_t address, uint32_t value);
        void markOwned(uint32_t address, size_t size);

        std::vector<uint8_t> m_ram;
        std::vector<uint8_t> m_owned;
        std::vector<uint8_t> m_scratch;
        static constexpr uint32_t kPageWords = 0x400u; // 0x1F801000..0x1F801FFF
        std::array<uint32_t, kPageWords> m_hardwarePage{};
        std::unordered_map<uint32_t, uint32_t> m_hardware; // the rest
        std::vector<Allocation> m_allocations;
        void forEachGap(const std::function<void(uint32_t)> &gap) const; // [sa]
        uint32_t m_heapCursor = HeapBase;
        uint32_t m_interruptStatus = 0;
        uint32_t m_interruptMask = 0;
        uint32_t m_interruptControl = 1;
        std::optional<DmaStart> m_dmaStart;
        class IopSpu2 *m_spu2 = nullptr; // [gta-recomp] SPU2 register window + DMA data
    };
}
