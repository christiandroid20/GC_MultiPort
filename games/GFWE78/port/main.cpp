#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "gcrecomp/runtime.h"
#include "gcrecomp/hw/gc_hw.h"

namespace fs = std::filesystem;
using namespace gcrecomp;

void register_recompiled_functions(FuncTable& table);

static uint32_t be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) |
           (uint32_t(p[1]) << 16) |
           (uint32_t(p[2]) << 8) |
           uint32_t(p[3]);
}

static bool load_dol(const fs::path& path, Memory& mem,
                     uint32_t& entry_point) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "[DOL] Cannot open: %s\n", path.string().c_str());
        return false;
    }

    uint8_t header[0x100] = {};
    file.read(reinterpret_cast<char*>(header), sizeof(header));
    if (file.gcount() != sizeof(header)) {
        std::fprintf(stderr, "[DOL] Invalid or incomplete header\n");
        return false;
    }

    const uint64_t ram_begin = Memory::MAIN_RAM_BASE;
    const uint64_t ram_end = ram_begin + mem.ram_size;
    const uint64_t file_size = fs::file_size(path);

    int loaded = 0;
    bool entry_in_text = false;

    auto load_section = [&](uint32_t offset, uint32_t address,
                            uint32_t size, const char* type, int index) {
        if (offset == 0 || address == 0 || size == 0) return true;

        const uint64_t end_address = uint64_t(address) + size;
        const uint64_t end_file = uint64_t(offset) + size;

        if (address < ram_begin || end_address > ram_end ||
            end_file > file_size) {
            std::fprintf(stderr,
                "[DOL] Invalid section %s%d: file=0x%X addr=0x%08X size=0x%X\n",
                type, index, offset, address, size);
            return false;
        }

        std::vector<uint8_t> data(size);
        file.seekg(offset, std::ios::beg);
        file.read(reinterpret_cast<char*>(data.data()), size);

        if (!file) {
            std::fprintf(stderr, "[DOL] Read failed for %s%d\n", type, index);
            return false;
        }

        std::memcpy(mem.translate(address), data.data(), size);

        if (type[0] == 'T' &&
            entry_point >= address &&
            uint64_t(entry_point) < end_address) {
            entry_in_text = true;
        }

        std::printf("[DOL] %s%d -> 0x%08X (%u bytes)\n",
                    type, index, address, size);
        ++loaded;
        return true;
    };

    entry_point = be32(header + 0xE0);

    for (int i = 0; i < 7; ++i) {
        uint32_t offset = be32(header + 0x00 + i * 4);
        uint32_t address = be32(header + 0x48 + i * 4);
        uint32_t size = be32(header + 0x90 + i * 4);

        if (!load_section(offset, address, size, "TEXT", i))
            return false;
    }

    for (int i = 0; i < 11; ++i) {
        uint32_t offset = be32(header + 0x1C + i * 4);
        uint32_t address = be32(header + 0x64 + i * 4);
        uint32_t size = be32(header + 0xAC + i * 4);

        if (!load_section(offset, address, size, "DATA", i))
            return false;
    }

    uint32_t bss_address = be32(header + 0xD8);
    uint32_t bss_size = be32(header + 0xDC);

    std::printf("[DOL] Loaded sections: %d\n", loaded);
    std::printf("[DOL] BSS declared: 0x%08X + 0x%X\n",
                bss_address, bss_size);
    std::printf("[DOL] Entry point: 0x%08X\n", entry_point);

    if (entry_point != 0x80003100 || !entry_in_text) {
        std::fprintf(stderr, "[DOL] Unexpected or unloaded entry point\n");
        return false;
    }

    return true;
}

static bool setup_low_memory(const fs::path& iso_path) {
    std::ifstream iso(iso_path, std::ios::binary);
    uint8_t disc_header[8] = {};

    if (!iso.read(reinterpret_cast<char*>(disc_header), 8)) {
        std::fprintf(stderr, "[BOOT] Cannot read disc identity\n");
        return false;
    }

    for (int i = 0; i < 4; ++i)
        g_mem.write8(hw::OS_DVD_GAME_ID + i, disc_header[i]);

    for (int i = 0; i < 2; ++i)
        g_mem.write8(hw::OS_DVD_COMPANY + i, disc_header[4 + i]);

    g_mem.write8(hw::OS_DVD_DISC_NUM, disc_header[6]);
    g_mem.write8(hw::OS_DVD_VERSION, disc_header[7]);

    g_mem.write32(hw::OS_BOOT_MAGIC, 0x0D15EA5E);
    g_mem.write32(hw::OS_BOOT_VERSION, 1);
    g_mem.write32(hw::OS_PHYSICAL_MEM_SIZE, Memory::DEFAULT_RAM_SIZE);
    g_mem.write32(hw::OS_SIMULATED_MEM_SIZE, Memory::DEFAULT_RAM_SIZE);
    g_mem.write32(hw::OS_CONSOLE_TYPE, 1);

    // Keep the initial arena clear of DOL data, SDA/SDA2, stack and FST.
    g_mem.write32(hw::OS_ARENA_LO, 0x80500000);
    g_mem.write32(hw::OS_ARENA_HI, 0x81500000);

    g_mem.write32(hw::OS_BUS_CLOCK, hw::BUS_CLOCK_HZ);
    g_mem.write32(hw::OS_CPU_CLOCK, hw::CPU_CLOCK_HZ);

    // Intentionally do not create the runtime's fixed-address main thread:
    // 0x80003800 overlaps executable FOP code.
    // OS_CURRENT_THREAD and 0x800000F4 remain zero for this initial test.

    std::printf("[BOOT] Disc ID: %.6s\n", disc_header);
    std::printf("[BOOT] Selective low-memory setup complete\n");
    return true;
}

int main(int argc, char** argv) {
    fs::path exe_path = fs::absolute(argv[0]);
    fs::path base_dir = exe_path.parent_path();

    fs::path iso_path = argc > 1
        ? fs::path(argv[1])
        : base_dir / "FairlyOddParents.iso";

    fs::path dol_path = argc > 2
        ? fs::path(argv[2])
        : base_dir / "main.dol";

    std::printf("========================================\n");
    std::printf(" Fairly OddParents - GC_MultiPort\n");
    std::printf(" Experimental Windows x64 boot test\n");
    std::printf("========================================\n");
    std::printf("[PATH] ISO: %s\n", iso_path.string().c_str());
    std::printf("[PATH] DOL: %s\n", dol_path.string().c_str());

    if (!fs::is_regular_file(iso_path)) {
        std::fprintf(stderr, "[ERROR] ISO not found\n");
        return 2;
    }

    if (!fs::is_regular_file(dol_path)) {
        std::fprintf(stderr, "[ERROR] main.dol not found\n");
        return 3;
    }

    if (!runtime_init()) {
        std::fprintf(stderr, "[ERROR] Runtime initialization failed\n");
        return 4;
    }

    auto fail = [](int code) {
        runtime_shutdown();
        return code;
    };

    uint32_t entry_point = 0;

    if (!load_dol(dol_path, g_mem, entry_point))
        return fail(5);

    if (!setup_low_memory(iso_path))
        return fail(6);

    if (!mount_disc_image(iso_path.string().c_str(), &g_mem)) {
        std::fprintf(stderr, "[ERROR] Disc mount failed\n");
        return fail(7);
    }

    std::printf("[RECOMP] Registering generated functions...\n");
    register_recompiled_functions(g_func_table);

    if (!g_func_table.lookup(entry_point)) {
        std::fprintf(stderr, "[ERROR] Entry point not registered\n");
        return fail(8);
    }

    std::printf("[RECOMP] Entry point registered\n");
    std::printf("[BOOT] Calling 0x%08X\n", entry_point);
    std::fflush(stdout);

    g_func_table.call(entry_point, &g_ctx, &g_mem);

    std::printf("[BOOT] Entry call returned\n");
    std::printf("[BOOT] r1=0x%08X r2=0x%08X r13=0x%08X\n",
                g_ctx.r[1], g_ctx.r[2], g_ctx.r[13]);

    runtime_shutdown();
    return 0;
}
