#include "board.h"
#include "verilated_save.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {
constexpr uint32_t NEMU_UART = 0xa00003f8u;
constexpr uint32_t NEMU_TIME_LO = 0xa0000048u;
constexpr uint32_t NEMU_TIME_HI = 0xa000004cu;
constexpr std::size_t PAGE_WORDS = 4096 / sizeof(uint32_t);

uint64_t image_id(const std::vector<uint8_t> &bytes) {
    uint64_t hash = 14695981039346656037ull;
    for (auto byte : bytes) hash = (hash ^ byte) * 1099511628211ull;
    return hash;
}

std::vector<uint8_t> read_blob(const std::filesystem::path &path, std::size_t limit) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Cannot open " + path.string());
    const auto length = file.tellg();
    if (length <= 0 || static_cast<uint64_t>(length) > limit) {
        throw std::runtime_error("Invalid file size for " + path.string());
    }
    std::vector<uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char *>(bytes.data()), length)) {
        throw std::runtime_error("Cannot read " + path.string());
    }
    return bytes;
}

std::FILE *open_binary_output(const std::filesystem::path &path) {
#ifdef _WIN32
    auto *file = _wfopen(path.c_str(), L"wb");
#else
    auto *file = std::fopen(path.c_str(), "wb");
#endif
    if (!file) throw std::runtime_error("Cannot open output: " + path.string());
    return file;
}

bool is_video_memory(uint32_t address) {
    return address - NPC_GPU_FB < NPC_GPU_WIDTH * NPC_GPU_HEIGHT * sizeof(uint32_t);
}

void store_word(uint32_t &destination, uint32_t word, unsigned mask) {
    if (mask == 0xf) {
        destination = word;
        return;
    }
    for (unsigned lane = 0; lane < 4; ++lane) {
        if (!(mask & (1u << lane))) continue;
        const auto byte_mask = 0xffu << (8 * lane);
        destination = (destination & ~byte_mask) | (word & byte_mask);
    }
}
}

Board::Board(const std::filesystem::path &image, const std::filesystem::path &rom,
             const std::filesystem::path &uart_log, const std::filesystem::path &video_output,
             bool quiet, uint64_t cycles_per_us)
    : ram_(NPC_RAM_BYTES / 4), start_(std::chrono::steady_clock::now()),
      cycles_per_us_(cycles_per_us), quiet_(quiet || video_output == "-") {
    const auto program = read_blob(image, NPC_CART_BASE - NPC_RAM_BASE);
    image_id_ = image_id(program);
    write_bytes(NPC_RAM_BASE, program);
    if (!rom.empty()) {
        auto bytes = read_blob(rom, NPC_RAM_BASE + NPC_RAM_BYTES - NPC_CART_BASE - 4);
        if (bytes.size() < 16 || bytes[0] != 'N' || bytes[1] != 'E' ||
            bytes[2] != 'S' || bytes[3] != 0x1a) {
            throw std::runtime_error("Expected an iNES cartridge image: " + rom.string());
        }
        rom_id_ = image_id(bytes);
        ram_[(NPC_CART_BASE - NPC_RAM_BASE) / 4] = static_cast<uint32_t>(bytes.size());
        write_bytes(NPC_CART_BASE + 4, bytes);
    }
    if (!uart_log.empty()) uart_log_.reset(open_binary_output(uart_log));
    if (video_output == "-") {
        video_ = stdout;
    } else if (!video_output.empty()) {
        video_file_.reset(open_binary_output(video_output));
        video_ = video_file_.get();
    }
}

bool Board::is_ram(uint32_t address) {
    return address - NPC_RAM_BASE < NPC_RAM_BYTES;
}

void Board::write_bytes(uint32_t address, const std::vector<uint8_t> &bytes) {
    auto index = address - NPC_RAM_BASE;
    for (auto byte : bytes) {
        ram_[index / 4] |= static_cast<uint32_t>(byte) << (8 * (index % 4));
        ++index;
    }
}

Fetch Board::fetch(uint32_t address) const {
    if (!is_ram(address) || address >= NPC_CART_BASE) return {0, true};
    return {ram_[(address - NPC_RAM_BASE) / 4], false};
}

bool Board::can_write(uint32_t address, unsigned mask) const {
    if (is_ram(address) && address < NPC_CART_BASE) return true;
    if (video_ && is_video_memory(address)) return true;
    return (mask & 1) && (address == NPC_UART_TX || address == NEMU_UART ||
                          address == NPC_FRAME_SYNC || (video_ && address == NPC_GPU_SYNC));
}

uint64_t Board::uptime(uint64_t cycle) const {
    if (cycles_per_us_) return time_base_ + (clock_phase_ + cycle) / cycles_per_us_;
    const auto elapsed = std::chrono::steady_clock::now() - start_;
    return time_base_ + static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
}

Fetch Board::load(uint32_t address, uint64_t cycle) {
    const auto aligned = address & ~uint32_t{3};
    if (is_ram(address)) return {ram_[(aligned - NPC_RAM_BASE) / 4], false};
    if (video_ && is_video_memory(address)) return {frame_buffer_[(aligned - NPC_GPU_FB) / 4], false};
    switch (aligned) {
        case NPC_UART_STATUS: return {0x00006001u, false}; // Ready and 16550 LSR THRE/TEMT.
        case NPC_GPU_CONFIG: return {video_ ? (NPC_GPU_WIDTH << 16) | NPC_GPU_HEIGHT : 0u, false};
        case NPC_GPU_SYNC: return {0, false};
        case NPC_TIME_HI:
        case NEMU_TIME_HI:
            ++counters.time_reads;
            clock_snapshot_ = uptime(cycle);
            clock_latched_ = true;
            return {static_cast<uint32_t>(clock_snapshot_ >> 32), false};
        case NPC_TIME_LO:
        case NEMU_TIME_LO: {
            ++counters.time_reads;
            const auto value = clock_latched_ ? clock_snapshot_ : uptime(cycle);
            clock_latched_ = false;
            return {static_cast<uint32_t>(value), false};
        }
        case NPC_KEYBOARD: {
            if (keys_.empty()) {
                keys_in_scan_ = 0;
                return {0, false};
            }
            const auto value = keys_.front();
            const auto key_bit = 1u << (value & ~NPC_KEY_DOWN);
            // End this scan before delivering another edge of the same key.
            // FCEUX drains the queue before sampling the joypad state.
            if (keys_in_scan_ & key_bit) {
                keys_in_scan_ = 0;
                return {0, false};
            }
            keys_in_scan_ |= key_bit;
            keys_.pop_front();
            ++counters.keys_delivered;
            return {value, false};
        }
        default: return {0, true};
    }
}

void Board::store(uint32_t address, uint32_t word, unsigned mask) {
    if (is_ram(address)) {
        store_word(ram_[(address - NPC_RAM_BASE) / 4], word, mask);
    } else if (is_video_memory(address)) {
        store_word(frame_buffer_[(address - NPC_GPU_FB) / 4], word, mask);
        ++counters.pixel_writes;
    } else if (address == NPC_UART_TX || address == NEMU_UART) {
        const auto byte = static_cast<unsigned char>(word);
        ++counters.uart_bytes;
        if (!quiet_) std::putchar(byte);
        if (uart_log_ && std::fputc(byte, uart_log_.get()) == EOF) {
            throw std::runtime_error("Cannot write UART log");
        }
    } else if (address == NPC_FRAME_SYNC) {
        ++counters.frames;
        flush_output();
    } else if (address == NPC_GPU_SYNC && (word & 1)) {
        send_video_frame();
    }
}

void Board::send_video_frame() {
    for (std::size_t i = 0; i < frame_buffer_.size(); ++i) {
        const auto pixel = frame_buffer_[i];
        rgb_[3 * i] = static_cast<uint8_t>(pixel >> 16);
        rgb_[3 * i + 1] = static_cast<uint8_t>(pixel >> 8);
        rgb_[3 * i + 2] = static_cast<uint8_t>(pixel);
    }
    if (std::fwrite(rgb_.data(), 1, rgb_.size(), video_) != rgb_.size() || std::fflush(video_) == EOF) {
        throw std::runtime_error("Cannot write framebuffer output");
    }
    ++counters.video_frames;
    ++counters.frames;
    flush_output();
}

void Board::queue_key(char key, bool down) {
    uint32_t id;
    switch (key) {
        case 'w': id = NPC_UP; break;
        case 's': id = NPC_DOWN; break;
        case 'a': id = NPC_LEFT; break;
        case 'd': id = NPC_RIGHT; break;
        case 'u': id = NPC_SELECT; break;
        case 'i': id = NPC_START; break;
        case 'j': id = NPC_A; break;
        case 'k': id = NPC_B; break;
        case 'q': id = NPC_QUIT; break;
        default: throw std::runtime_error("Unknown AM keyboard key: " + std::string(1, key));
    }
    keys_.push_back(id | (down ? NPC_KEY_DOWN : 0));
}

void Board::flush_output() {
    if (!quiet_) std::fflush(stdout);
    if (uart_log_ && std::fflush(uart_log_.get()) == EOF) {
        throw std::runtime_error("Cannot flush UART log");
    }
}

void Board::save_state(VerilatedSerialize &stream, uint64_t cycle) const {
    const uint64_t phase = cycles_per_us_ ? (clock_phase_ + cycle) % cycles_per_us_ : 0;
    stream << image_id_ << rom_id_ << uptime(cycle) << cycles_per_us_ << phase;
    stream << clock_latched_ << clock_snapshot_ << keys_in_scan_ << static_cast<uint32_t>(keys_.size());
    for (const auto key : keys_) stream << key;
    stream.write(frame_buffer_.data(), sizeof(frame_buffer_));

    // The RAM is mostly zero. Record complete nonzero pages, then a sentinel.
    const auto pages = static_cast<uint32_t>(ram_.size() / PAGE_WORDS);
    for (uint32_t page = 0; page < pages; ++page) {
        const auto *words = ram_.data() + page * PAGE_WORDS;
        if (std::any_of(words, words + PAGE_WORDS, [](uint32_t word) { return word != 0; })) {
            stream << page;
            stream.write(words, PAGE_WORDS * sizeof(uint32_t));
        }
    }
    stream << pages;
}

void Board::restore_state(VerilatedDeserialize &stream) {
    uint64_t program_id, cartridge_id, old_rate, old_phase;
    stream >> program_id >> cartridge_id >> time_base_ >> old_rate >> old_phase;
    if (program_id != image_id_ || cartridge_id != rom_id_) {
        throw std::runtime_error("Checkpoint requires the same program and cartridge images");
    }
    clock_phase_ = (old_rate == cycles_per_us_) ? old_phase : 0;

    uint32_t key_count;
    stream >> clock_latched_ >> clock_snapshot_ >> keys_in_scan_ >> key_count;
    if (key_count > 4096) throw std::runtime_error("Invalid checkpoint key count");
    keys_.clear();
    for (uint32_t i = 0; i < key_count; ++i) {
        uint32_t key;
        stream >> key;
        if ((key & ~NPC_KEY_DOWN) < NPC_UP || (key & ~NPC_KEY_DOWN) > NPC_QUIT) {
            throw std::runtime_error("Invalid checkpoint key code");
        }
        keys_.push_back(key);
    }
    stream.read(frame_buffer_.data(), sizeof(frame_buffer_));

    std::fill(ram_.begin(), ram_.end(), 0);
    const auto pages = static_cast<uint32_t>(ram_.size() / PAGE_WORDS);
    uint32_t next_page = 0;
    while (true) {
        uint32_t page;
        stream >> page;
        if (page == pages) break;
        if (page >= pages || page < next_page) throw std::runtime_error("Invalid checkpoint RAM page");
        stream.read(ram_.data() + page * PAGE_WORDS, PAGE_WORDS * sizeof(uint32_t));
        next_page = page + 1;
    }
    start_ = std::chrono::steady_clock::now();
}
