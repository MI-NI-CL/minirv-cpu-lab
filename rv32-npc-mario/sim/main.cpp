#include "board.h"
#ifdef NPC_MINI_CORE
#include "Vminirv_core.h"
using NpcCore = Vminirv_core;
constexpr bool dedicated_mini = true;
#else
#include "Vrv32_core.h"
using NpcCore = Vrv32_core;
constexpr bool dedicated_mini = false;
#endif
#ifdef NPC_FAST_CORE
#include "Vrv32_core___024root.h"
#include "fast_rv32.h"
constexpr bool fast_backend = true;
#else
constexpr bool fast_backend = false;
#endif
#include "verilated.h"
#include "verilated_save.h"
#include "verilated_vcd_c.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cinttypes>
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <poll.h>
#include <unistd.h>
#endif

namespace {
constexpr uint32_t checkpoint_format = 0x4e504301u;
volatile std::sig_atomic_t interrupted = 0;
void interrupt(int) { interrupted = 1; }

struct Options {
    std::filesystem::path image, rom, uart_log, video, stats, vcd, keys;
    std::filesystem::path save_state, resume;
    uint64_t max_cycles = 200'000'000;
    uint64_t max_frames = 0;
    uint64_t trace_cycles = 512;
    uint64_t cycles_per_us = 0;
    bool mini = dedicated_mini;
    bool quiet = false;
    bool input_pipe = false;
    bool help = false;
};

struct KeyEvent {
    uint64_t frame;
    char key;
    bool down;
};

struct CpuStatus {
    uint32_t pc;
    uint32_t instruction;
    uint32_t a0;
    int cause;
};

uint64_t number(std::string_view value) {
    uint64_t result;
    const auto end = value.data() + value.size();
    auto parsed = std::from_chars(value.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        throw std::runtime_error("Invalid number: " + std::string(value));
    }
    return result;
}

template <typename Char>
Options parse(int argc, Char **argv) {
    Options opts;
    for (int i = 1; i < argc; ++i) {
        const auto option = std::filesystem::path(argv[i]).string();
        auto value = [&]() {
            if (++i >= argc) throw std::runtime_error("Missing value for " + option);
            return std::filesystem::path(argv[i]);
        };
        if (option == "--image") opts.image = value();
        else if (option == "--rom") opts.rom = value();
        else if (option == "--uart-log") opts.uart_log = value();
        else if (option == "--video") opts.video = value();
        else if (option == "--stats") opts.stats = value();
        else if (option == "--vcd") opts.vcd = value();
        else if (option == "--keys") opts.keys = value();
        else if (option == "--save-state") opts.save_state = value();
        else if (option == "--resume") opts.resume = value();
        else if (option == "--cycles") opts.max_cycles = number(value().string());
        else if (option == "--frames") opts.max_frames = number(value().string());
        else if (option == "--trace-cycles") opts.trace_cycles = number(value().string());
        else if (option == "--cycles-per-us") opts.cycles_per_us = number(value().string());
        else if (option == "--mini") opts.mini = true;
        else if (option == "--quiet") opts.quiet = true;
        else if (option == "--pipe-input") opts.input_pipe = true;
        else if (option == "--help" || option == "-h") opts.help = true;
        else throw std::runtime_error("Unknown argument: " + option);
    }
    if (!opts.help && opts.image.empty()) throw std::runtime_error("--image is required (see --help)");
    if (!opts.save_state.empty() && !opts.max_frames) throw std::runtime_error("--save-state requires --frames N");
    if (fast_backend && (opts.mini || !opts.vcd.empty() || !opts.save_state.empty())) {
        throw std::runtime_error("Use the RTL executable for MiniRV, VCD or capturing a checkpoint");
    }
    return opts;
}

std::vector<KeyEvent> load_key_script(const std::filesystem::path &path) {
    std::vector<KeyEvent> result;
    if (path.empty()) return result;
    std::ifstream file(path);
    if (!file) throw std::runtime_error("Cannot open key script: " + path.string());
    std::string line;
    unsigned line_number = 0;
    while (std::getline(file, line)) {
        ++line_number;
        if (const auto comment = line.find('#'); comment != line.npos) line.resize(comment);
        std::istringstream input(line);
        std::string frame, action, extra;
        char key;
        if (!(input >> frame)) continue;
        if (!(input >> key >> action) || input >> extra || (action != "down" && action != "up")) {
            throw std::runtime_error("Malformed key script line " + std::to_string(line_number));
        }
        const auto frame_number = number(frame);
        if (!result.empty() && frame_number < result.back().frame) {
            throw std::runtime_error("Key script frame numbers must be nondecreasing");
        }
        if (std::string_view("wsaduijkq").find(key) == std::string_view::npos) {
            throw std::runtime_error("Unknown key in script: " + std::string(1, key));
        }
        result.push_back({frame_number, key, action == "down"});
    }
    return result;
}

void poll_input(Board &board) {
    std::array<char, 128> bytes{};
    std::size_t length = 0;
#ifdef _WIN32
    auto handle = GetStdHandle(STD_INPUT_HANDLE);
    DWORD available = 0;
    if (!PeekNamedPipe(handle, nullptr, 0, nullptr, &available, nullptr)) {
        interrupted = 1;
        return;
    }
    if (available) {
        DWORD read = 0;
        auto requested = static_cast<DWORD>(std::min<std::size_t>(available, bytes.size()));
        if (!ReadFile(handle, bytes.data(), requested, &read, nullptr)) {
            interrupted = 1;
            return;
        }
        length = read;
    }
#else
    pollfd input{STDIN_FILENO, POLLIN, 0};
    if (poll(&input, 1, 0) <= 0) return;
    const auto count = read(STDIN_FILENO, bytes.data(), bytes.size());
    if (count <= 0) {
        interrupted = 1;
        return;
    }
    length = static_cast<std::size_t>(count);
#endif
    for (std::size_t i = 0; i < length; ++i) {
        const char value = bytes[i];
        const bool down = value >= 'a' && value <= 'z';
        const char key = down ? value : static_cast<char>(value - 'A' + 'a');
        if (std::string_view("wsaduijkq").find(key) != std::string_view::npos) {
            board.queue_key(key, down);
        }
    }
}

void write_stats(const Options &opts, const BoardCounters &counts, const char *reason,
                 uint64_t cycles, uint64_t retired, const CpuStatus &cpu) {
    if (opts.stats.empty()) return;
    std::ofstream output(opts.stats);
    output << "{\n"
           << "  \"reason\": \"" << reason << "\",\n"
           << "  \"executor\": \"" << (fast_backend ? "interpreter" : "rtl") << "\",\n"
           << "  \"mode\": \"" << (opts.mini ? "minirv" : "rv32im") << "\",\n"
           << "  \"dedicated_minirv\": " << (dedicated_mini ? "true" : "false") << ",\n"
           << "  \"resumed\": " << (opts.resume.empty() ? "false" : "true") << ",\n"
           << "  \"cycles\": " << cycles << ",\n"
           << "  \"retired\": " << retired << ",\n"
           << "  \"pc\": " << cpu.pc << ",\n"
           << "  \"instruction\": " << cpu.instruction << ",\n"
           << "  \"cause\": " << cpu.cause << ",\n"
           << "  \"a0\": " << cpu.a0 << ",\n"
           << "  \"uart_bytes\": " << counts.uart_bytes << ",\n"
           << "  \"clock_reads\": " << counts.time_reads << ",\n"
           << "  \"key_events\": " << counts.keys_delivered << ",\n"
           << "  \"video_frames\": " << counts.video_frames << ",\n"
           << "  \"pixel_writes\": " << counts.pixel_writes << ",\n"
           << "  \"frames\": " << counts.frames << "\n}\n";
    if (!output) throw std::runtime_error("Cannot write statistics: " + opts.stats.string());
}

void restore_checkpoint(const Options &opts, Board &board, NpcCore &cpu) {
    VerilatedRestore state;
    state.open(opts.resume.string());
    if (!state.isOpen()) throw std::runtime_error("Cannot open checkpoint: " + opts.resume.string());
    uint32_t format;
    uint8_t core_id;
    state >> format >> core_id;
    if (format != checkpoint_format || core_id != (dedicated_mini ? 2 : opts.mini ? 1 : 0)) {
        throw std::runtime_error("Checkpoint format or core mismatch");
    }
    board.restore_state(state);
    state >> cpu;
    state.close();
}

#ifndef NPC_FAST_CORE
void save_checkpoint(const Options &opts, const Board &board, NpcCore &cpu, uint64_t cycles) {
    VerilatedSave state;
    state.open(opts.save_state.string());
    if (!state.isOpen()) throw std::runtime_error("Cannot create checkpoint: " + opts.save_state.string());
    state << checkpoint_format << static_cast<uint8_t>(dedicated_mini ? 2 : opts.mini ? 1 : 0);
    board.save_state(state, cycles);
    state << cpu;
    state.close();
}
#endif

int run(const Options &opts) {
    std::signal(SIGINT, interrupt);
    Board board(opts.image, opts.rom, opts.uart_log, opts.video, opts.quiet, opts.cycles_per_us);
    const auto events = load_key_script(opts.keys);
    auto event = events.cbegin();
    VerilatedContext context;
    context.threads(1);
    context.traceEverOn(!opts.vcd.empty());
    NpcCore cpu(&context);
    VerilatedVcdC wave;
    if (!opts.vcd.empty()) {
        cpu.trace(&wave, 10);
        wave.open(opts.vcd.string().c_str());
    }

    cpu.clk = 0;
    cpu.reset = 1;
#ifndef NPC_MINI_CORE
    cpu.mini_mode = opts.mini;
#endif
    cpu.instruction = 0;
    cpu.instruction_fault = 0;
    cpu.data_rdata = 0;
    cpu.data_fault = 0;
    context.time(0);
    cpu.eval();
    if (wave.isOpen() && opts.resume.empty()) wave.dump(0);
    cpu.clk = 1;
    context.time(5);
    cpu.eval();
    if (wave.isOpen() && opts.resume.empty()) wave.dump(5);
    cpu.reset = 0;
    if (!opts.resume.empty()) {
        restore_checkpoint(opts, board, cpu);
        if (wave.isOpen()) wave.dump(5);
    }

    uint64_t cycles = 0, retired = 0;
    const auto running = [&]() {
        return !interrupted && (!opts.max_cycles || cycles < opts.max_cycles) &&
               (!opts.max_frames || board.counters.frames < opts.max_frames);
    };
    const auto deliver_input = [&]() {
        if (opts.input_pipe && cycles % 4096 == 0) poll_input(board);
        while (event != events.cend() && event->frame <= board.counters.frames) {
            board.queue_key(event->key, event->down);
            ++event;
        }
    };

#ifdef NPC_FAST_CORE
    std::array<uint32_t, 32> registers{};
    for (unsigned i = 0; i < registers.size(); ++i) {
        registers[i] = cpu.rootp->rv32_core__DOT__registers__DOT__gpr[i];
    }
    FastRv32 fast(cpu.pc, registers);
    while (running() && !fast.halted) {
        deliver_input();
        if (fast.step(board, cycles)) ++retired;
        ++cycles;
    }
    const CpuStatus end{fast.pc, fast.instruction, fast.a0(),
                        fast.halted ? static_cast<int>(fast.stop_cause) : -1};
#else
    while (running() && !cpu.halted) {
        deliver_input();

        const auto inst = board.fetch(cpu.pc);
        cpu.clk = 0;
        cpu.instruction = inst.word;
        cpu.instruction_fault = inst.fault;
        cpu.data_fault = 0;
        if (wave.isOpen()) context.time(10 * (cycles + 1));
        cpu.eval();

        const auto address = cpu.data_addr;
        const auto data = cpu.data_wdata;
        const auto mask = cpu.data_wmask;
        const bool write = cpu.data_write;
        if (cpu.data_read) {
            const auto value = board.load(address, cycles);
            cpu.data_rdata = value.word;
            cpu.data_fault = value.fault;
            cpu.eval();
        } else if (write && !board.can_write(address, mask)) {
            cpu.data_fault = 1;
            cpu.eval();
        }

        const bool commit = cpu.commit;
        if (wave.isOpen()) wave.dump(10 * (cycles + 1));
        cpu.clk = 1;
        if (wave.isOpen()) context.time(10 * (cycles + 1) + 5);
        cpu.eval();
        if (wave.isOpen()) {
            wave.dump(10 * (cycles + 1) + 5);
            if (cycles + 1 >= opts.trace_cycles) wave.close();
        }
        if (commit) {
            ++retired;
            if (write) board.store(address, data, mask);
        }
        ++cycles;
    }
    if (wave.isOpen()) wave.close();
    if (!opts.save_state.empty() && !cpu.halted && board.counters.frames >= opts.max_frames) {
        save_checkpoint(opts, board, cpu, cycles);
    }
    const CpuStatus end{cpu.pc, cpu.instruction, cpu.a0,
                        cpu.halted ? static_cast<int>(cpu.stop_cause) : -1};
#endif
    board.flush_output();
    cpu.final();

    const char *reason = "cycle_limit";
    int result = 124;
    if (end.cause >= 0) {
        reason = end.cause == 3 ? "ebreak" : "trap";
        result = end.cause == 3 && end.a0 == 0 ? 0 : 1;
    } else if (opts.max_frames && board.counters.frames >= opts.max_frames) {
        reason = "frame_limit";
        result = 0;
    } else if (interrupted) {
        reason = "interrupted";
        result = 130;
    }
    std::fprintf(stderr, "NPC %s %s | %s | cycles=%" PRIu64 " retired=%" PRIu64
                        " frames=%" PRIu64 " uart=%" PRIu64 " clock=%" PRIu64 " keys=%" PRIu64
                        " | pc=0x%08" PRIx32 " cause=%d a0=%" PRIu32 "\n",
                 opts.mini ? "minirv" : "rv32im", fast_backend ? "interpreter" : "RTL",
                 reason, cycles, retired, board.counters.frames,
                 board.counters.uart_bytes, board.counters.time_reads, board.counters.keys_delivered,
                 end.pc, end.cause, end.a0);
    write_stats(opts, board.counters, reason, cycles, retired, end);
    return result;
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
    _set_fmode(_O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#else
int main(int argc, char **argv) {
#endif
    try {
        const auto opts = parse(argc, argv);
        if (opts.help) {
            std::puts("npc --image guest.bin [--rom cartridge.nes] [--mini]\n"
                      "  --frames N | --cycles N (0 means no limit)\n"
                      "  --save-state FILE after the requested --frames N, or --resume FILE\n"
                      "  --video FILE (use - for raw RGB24 on stdout)\n"
                      "  --uart-log FILE --stats FILE --quiet\n"
                      "  --vcd FILE --trace-cycles N\n"
                      "  --cycles-per-us N --keys FILE --pipe-input");
            return 0;
        }
        return run(opts);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "NPC error: %s\n", error.what());
        return 2;
    }
}
