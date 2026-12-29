#ifndef SIM_BOARD_H
#define SIM_BOARD_H

#include "../guest/npc_board.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <memory>
#include <vector>

class VerilatedSerialize;
class VerilatedDeserialize;

struct BoardCounters {
    uint64_t uart_bytes = 0;
    uint64_t time_reads = 0;
    uint64_t keys_delivered = 0;
    uint64_t frames = 0;
    uint64_t video_frames = 0;
    uint64_t pixel_writes = 0;
};

struct Fetch {
    uint32_t word;
    bool fault;
};

class Board {
public:
    Board(const std::filesystem::path &image, const std::filesystem::path &rom,
          const std::filesystem::path &uart_log, const std::filesystem::path &video_output,
          bool quiet, uint64_t cycles_per_us);

    Fetch fetch(uint32_t address) const;
    bool can_write(uint32_t address, unsigned mask) const;
    Fetch load(uint32_t address, uint64_t cycle);
    void store(uint32_t address, uint32_t word, unsigned mask);
    void queue_key(char key, bool down);
    void flush_output();
    void save_state(VerilatedSerialize &stream, uint64_t cycle) const;
    void restore_state(VerilatedDeserialize &stream);
    BoardCounters counters;

private:
    static bool is_ram(uint32_t address);
    void write_bytes(uint32_t address, const std::vector<uint8_t> &bytes);
    void send_video_frame();
    uint64_t uptime(uint64_t cycle) const;

    static constexpr std::size_t Pixels = NPC_GPU_WIDTH * NPC_GPU_HEIGHT;
    std::vector<uint32_t> ram_;
    std::deque<uint32_t> keys_;
    std::array<uint32_t, Pixels> frame_buffer_{};
    std::array<uint8_t, Pixels * 3> rgb_{};
    std::chrono::steady_clock::time_point start_;
    uint64_t image_id_ = 0;
    uint64_t rom_id_ = 0;
    uint64_t cycles_per_us_;
    uint64_t time_base_ = 0;
    uint64_t clock_phase_ = 0;
    bool quiet_;
    bool clock_latched_ = false;
    uint64_t clock_snapshot_ = 0;
    uint32_t keys_in_scan_ = 0;
    std::unique_ptr<std::FILE, decltype(&std::fclose)> uart_log_{nullptr, &std::fclose};
    std::unique_ptr<std::FILE, decltype(&std::fclose)> video_file_{nullptr, &std::fclose};
    std::FILE *video_ = nullptr;
};

#endif
