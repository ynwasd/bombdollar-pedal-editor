#pragma once
// Saved effect choice in the Seed's external QSPI flash.
//
// Where: the second-to-last 4 KiB sector of the 8 MiB chip, offset 0x7FE000
// (CPU address 0x907FE000). Not the last sector: on Steve's Seed 1.2 a
// memory-mapped read of the chip's final bytes froze the processor (2026-10-10
// USB trace; consistent with the STM32H7 QUADSPI erratum on reading the last
// address in memory-mapped mode). Never read the last sector here. Why it is safe:
//  - Daisy bootloader: keeps its program image at 0x40000 and erases only the
//    64 KiB blocks the image needs; a BOOT_SRAM image is at most 480 KiB, so it
//    ends by 0xB8000.
//  - SourcePorts / PedalEditions preset libraries: 0x100000-0x701FFF.
//  - Older standalone effects (Mars, Saturn, Jupiter, Neptune PersistentStorage;
//    TerrariumSynth DSY_QSPI_BSS) use the start of the chip.
//
// Format: an append-only log of 16-byte records. A save writes the next blank
// record; it erases the sector only when every record in it is ours and the
// sector is full. Anything unknown in the sector stops all writes (we never
// erase data we did not write) and loading falls back to effect 1.
#include <cstddef>
#include <cstdint>

namespace bundle {

constexpr uint32_t kStoreOffset = 0x7FE000;
constexpr uint32_t kStoreBytes = 4096;
constexpr uint32_t kChipBytes = 0x800000;
// The chip's last 4 KiB sector: never read, written or erased by any part of
// the bundle (reading the chip's final bytes froze Steve's Seed 1.2).
constexpr uint32_t kForbiddenStart = 0x7FF000;
// The Daisy bootloader keeps the program image from 0x40000; a BOOT_SRAM image
// is at most 480 KiB.
constexpr uint32_t kImageStart = 0x40000, kImageEnd = 0x40000 + 480 * 1024;
static_assert(kStoreOffset + kStoreBytes == kChipBytes - 4096, "store ends one sector before the chip end");
static_assert(kStoreOffset >= 0x702000, "clear of the SourcePorts preset library");
static_assert(kStoreOffset >= 0x40000 + 480 * 1024, "clear of the bootloader's SRAM program image");

struct Record {
    uint32_t magic, slotId, sequence, crc;
};
static_assert(sizeof(Record) == 16, "record size");
constexpr uint32_t kRecordMagic = 0x4C444E42; // "BNDL"
constexpr uint32_t kRecordCount = kStoreBytes / sizeof(Record);

inline uint32_t crc32(const void* data, size_t n, uint32_t c = 0xffffffffu) {
    const auto* p = static_cast<const uint8_t*>(data);
    for(size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for(int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return c;
}
inline uint32_t recordCrc(const Record& r) { return ~crc32(&r, 12); }
inline bool recordBlank(const Record& r) {
    return r.magic == 0xffffffffu && r.slotId == 0xffffffffu && r.sequence == 0xffffffffu && r.crc == 0xffffffffu;
}
inline bool recordValid(const Record& r) { return r.magic == kRecordMagic && r.crc == recordCrc(r); }

// Flash must provide: bool read(uint32_t offset, void*, size_t),
// bool write(uint32_t offset, const void*, size_t), bool eraseSector(uint32_t offset).
template <class Flash> class SelectionStore {
public:
    enum class State { Blank, Ours, Foreign, ReadError };
    struct Scan {
        State state = State::ReadError;
        bool hasValue = false;
        Record last{};
        uint32_t nextFree = 0; // == kRecordCount when full
    };

    explicit SelectionStore(Flash& flash) : flash_(flash) {}

    Scan scan() const {
        Scan s;
        Record r;
        uint32_t i = 0;
        for(; i < kRecordCount; ++i) {
            if(!flash_.read(kStoreOffset + i * sizeof(Record), &r, sizeof(r))) return s;
            if(recordBlank(r)) break;
            if(recordValid(r)) { s.last = r; s.hasValue = true; continue; }
            // A torn record (power lost mid-write) is still ours when it starts
            // with our magic, or when it follows one of our records and the
            // next record is blank or ours; skip it. Anything else is foreign.
            bool ours = r.magic == kRecordMagic;
            if(!ours && s.hasValue) {
                Record next;
                ours = i + 1 == kRecordCount
                       || (flash_.read(kStoreOffset + (i + 1) * sizeof(Record), &next, sizeof(next))
                           && (recordBlank(next) || recordValid(next)));
            }
            if(!ours) { s.state = State::Foreign; s.hasValue = false; return s; }
        }
        if(i < kRecordCount && !restBlank(i)) { s.state = State::Foreign; s.hasValue = false; return s; }
        s.nextFree = i;
        s.state = i == 0 ? State::Blank : State::Ours;
        return s;
    }

    // Saved slot id, if a valid one exists.
    bool load(uint32_t& slotId) const {
        const Scan s = scan();
        if(!s.hasValue) return false;
        slotId = s.last.slotId;
        return true;
    }

    // Returns true when `slotId` is the saved value afterwards.
    bool save(uint32_t slotId) {
        Scan s = scan();
        if(s.state == State::Foreign || s.state == State::ReadError) return false;
        if(s.hasValue && s.last.slotId == slotId) return true; // unchanged: no write
        if(s.nextFree >= kRecordCount) {
            if(!flash_.eraseSector(kStoreOffset)) return false;
            if(!restBlank(0)) return false;
            s.nextFree = 0;
        }
        Record r{kRecordMagic, slotId, s.hasValue ? s.last.sequence + 1 : 1, 0};
        r.crc = recordCrc(r);
        const uint32_t at = kStoreOffset + s.nextFree * sizeof(Record);
        if(!flash_.write(at, &r, sizeof(r))) return false;
        Record check;
        return flash_.read(at, &check, sizeof(check)) && recordValid(check) && check.slotId == slotId;
    }

private:
    bool restBlank(uint32_t from) const {
        Record r;
        for(uint32_t i = from; i < kRecordCount; ++i)
            if(!flash_.read(kStoreOffset + i * sizeof(Record), &r, sizeof(r)) || !recordBlank(r)) return false;
        return true;
    }
    Flash& flash_;
};

} // namespace bundle
