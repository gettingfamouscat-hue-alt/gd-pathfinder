#pragma once

// Wire compatibility target: maxnut/GDReplayFormat, gdr2 branch, a55d2bf.
// The implementation there uses byte-counted strings and big-endian floats.
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace dapath::gdr2 {

struct Input {
    std::uint64_t frame = 0;
    std::uint8_t button = 1; // 1 jump, 2 left, 3 right
    bool player2 = false;
    bool down = false;
    std::uint16_t subframe = 0; // thousandths of this physics tick
    bool operator==(const Input&) const = default;
};

struct Replay {
    std::string levelName, author, description;
    std::uint32_t levelId = 0, gameVersion = 22091;
    float duration = 0; // seconds
    double framerate = 240; // physics ticks per second
    std::int32_t seed = 0;
    bool ldm = false, platformer = false;
    std::vector<Input> inputs;
    std::string botName = "DaPath";
    std::uint32_t botVersion = 1, coins = 0;
    std::vector<std::uint64_t> deaths;
    bool skippedExtensions = false;
    bool operator==(const Replay&) const = default;
};

namespace detail {

// A count in an external file must have both backing bytes and a bounded
// memory cost. The input budget holds over 26 minutes at 10,000 presses/s.
constexpr std::size_t maxBytes = 128u << 20;
constexpr std::size_t maxEvents = 32u << 20;
inline constexpr char subframeTag[] = "dapath.subframe.v1";

inline bool earlier(const Input& a, const Input& b) {
    return a.frame < b.frame || (a.frame == b.frame && a.subframe < b.subframe);
}

inline void check(bool valid, const char* error) {
    if (!valid) throw std::runtime_error(error);
}

inline void checkMetadata(const Replay& r) {
    check(std::isfinite(r.framerate) && r.framerate > 0, "GDR2: invalid tick rate");
    check(std::isfinite(r.duration) && r.duration >= 0, "GDR2: invalid duration");
    // Readers using libGDR's 32-bit integer fields cannot consume a
    // sign-extended ten-byte varint for a negative seed.
    check(r.seed >= 0, "GDR2: negative seed is not portable");
    check(r.gameVersion <= INT32_MAX && r.botVersion <= INT32_MAX &&
          r.coins <= INT32_MAX, "GDR2: metadata out of range");
}

struct Writer {
    std::vector<std::uint8_t> data;

    void integer(std::uint64_t value) {
        while (value >= 128) {
            data.push_back(static_cast<std::uint8_t>((value & 127) | 128));
            value >>= 7;
        }
        data.push_back(static_cast<std::uint8_t>(value));
    }

    void string(const std::string& s) {
        check(s.size() <= UINT16_MAX, "GDR2: metadata string too long");
        integer(s.size());
        data.insert(data.end(), s.begin(), s.end());
    }

    template<class UInt>
    void bigEndian(UInt bits) {
        for (auto n = sizeof(UInt); n > 0; --n)
            data.push_back(static_cast<std::uint8_t>(bits >> ((n - 1) * 8)));
    }
};

struct Reader {
    std::span<const std::uint8_t> bytes;

    std::span<const std::uint8_t> take(std::uint64_t count) {
        check(count <= bytes.size(), "GDR2: truncated payload");
        const auto n = static_cast<std::size_t>(count);
        auto result = bytes.first(n);
        bytes = bytes.subspan(n);
        return result;
    }

    std::uint64_t integer(std::uint64_t limit = UINT64_MAX) {
        std::uint64_t value = 0;
        for (unsigned shift = 0; ; shift += 7) {
            const auto byte = take(1)[0];
            check(shift < 63 || byte <= 1, "GDR2: varint overflow");
            value |= std::uint64_t(byte & 127) << shift;
            if (byte < 128) {
                check(shift == 0 || byte != 0, "GDR2: overlong varint");
                check(value <= limit, "GDR2: field out of range");
                return value;
            }
        }
    }

    std::uint32_t number() { return static_cast<std::uint32_t>(integer(UINT32_MAX)); }

    std::string string() {
        auto data = take(integer(UINT16_MAX));
        return {reinterpret_cast<const char*>(data.data()), data.size()};
    }

    template<class UInt>
    UInt bigEndian() {
        UInt bits = 0;
        for (auto byte : take(sizeof(UInt))) bits = (bits << 8) | byte;
        return bits;
    }
};

} // namespace detail

[[nodiscard]] inline std::vector<std::uint8_t> encode(const Replay& r) {
    using detail::check;
    detail::checkMetadata(r);
    check(!r.skippedExtensions, "GDR2: cannot re-export skipped extensions");
    check(r.inputs.size() <= detail::maxEvents && r.deaths.size() <= detail::maxEvents,
          "GDR2: too many events");
    detail::Writer w;
    w.data.reserve(128 + r.inputs.size() + r.deaths.size());
    const bool timed = std::any_of(r.inputs.begin(), r.inputs.end(),
                                   [](const Input& input) { return input.subframe != 0; });
    w.data.insert(w.data.end(), {'G', 'D', 'R', 2});
    w.string(timed ? detail::subframeTag : "");
    w.string(r.author);
    w.string(r.description);
    w.bigEndian(std::bit_cast<std::uint32_t>(r.duration));
    w.integer(r.gameVersion);
    w.bigEndian(std::bit_cast<std::uint64_t>(r.framerate));
    w.integer(static_cast<std::uint32_t>(r.seed));
    w.integer(r.coins);
    w.integer(r.ldm);
    w.integer(r.platformer);
    w.string(r.botName);
    w.integer(r.botVersion);
    w.integer(r.levelId);
    w.string(r.levelName);
    w.integer(0); // replay extension length
    w.integer(r.deaths.size());
    std::uint64_t previous = 0;
    for (auto frame : r.deaths) {
        check(frame >= previous, "GDR2: unsorted death frames");
        w.integer(frame - previous);
        previous = frame;
    }

    w.integer(r.inputs.size());
    const auto p1 = std::count_if(r.inputs.begin(), r.inputs.end(),
                                  [](const Input& input) { return !input.player2; });
    w.integer(static_cast<std::uint64_t>(p1));
    const unsigned shift = r.platformer ? 3 : 1;
    // Each player's clock starts at zero. A zero delta is significant and
    // keeps the original order of that player's same-tick press/release edges.
    for (bool second : {false, true}) {
        previous = 0;
        std::uint16_t lastOffset = 0;
        for (const auto& input : r.inputs) {
            if (input.player2 != second) continue;
            check(input.button >= 1 && input.button <= (r.platformer ? 3 : 1),
                  "GDR2: invalid button for mode");
            check(input.subframe < 1000, "GDR2: invalid subframe");
            check(input.frame > previous || (input.frame == previous && input.subframe >= lastOffset),
                  "GDR2: unsorted inputs");
            const auto delta = input.frame - previous;
            check(delta <= (UINT64_MAX >> shift), "GDR2: frame delta overflow");
            const unsigned button = r.platformer ? (unsigned(input.button) << 1) : 0;
            w.integer((delta << shift) | button | unsigned(input.down));
            if (timed) {
                w.integer(input.subframe < 128 ? 1 : 2); // length of the offset varint
                w.integer(input.subframe);
            }
            previous = input.frame;
            lastOffset = input.subframe;
        }
    }
    check(w.data.size() <= detail::maxBytes, "GDR2: file too large");
    return std::move(w.data);
}

[[nodiscard]] inline Replay decode(std::span<const std::uint8_t> data) {
    using detail::check;
    check(data.size() <= detail::maxBytes, "GDR2: file too large");
    detail::Reader in{data};
    const auto magic = in.take(3);
    check(magic[0] == 'G' && magic[1] == 'D' && magic[2] == 'R' && in.integer() == 2,
          "GDR2: bad signature or unsupported version");
    const auto tag = in.string();
    const bool timed = tag == detail::subframeTag;
    Replay r;
    r.author = in.string();
    r.description = in.string();
    r.duration = std::bit_cast<float>(in.bigEndian<std::uint32_t>());
    r.gameVersion = in.number();
    r.framerate = std::bit_cast<double>(in.bigEndian<std::uint64_t>());
    r.seed = static_cast<std::int32_t>(in.integer(INT32_MAX));
    r.coins = in.number();
    r.ldm = in.integer(1) != 0;
    r.platformer = in.integer(1) != 0;
    r.botName = in.string();
    r.botVersion = in.number();
    r.levelId = in.number();
    r.levelName = in.string();
    detail::checkMetadata(r);
    auto extension = in.take(in.integer());
    r.skippedExtensions = (!tag.empty() && !timed) || !extension.empty();

    const auto deaths = static_cast<std::size_t>(in.integer(detail::maxEvents));
    check(deaths <= in.bytes.size(), "GDR2: truncated deaths");
    r.deaths.reserve(deaths);
    std::uint64_t frame = 0;
    for (std::size_t i = 0; i < deaths; ++i) {
        frame += in.integer(UINT64_MAX - frame);
        r.deaths.push_back(frame);
    }
    const auto count = static_cast<std::size_t>(in.integer(detail::maxEvents));
    const auto p1 = static_cast<std::size_t>(in.integer(count));
    check(count <= in.bytes.size() / (timed ? 3 : tag.empty() ? 1 : 2), "GDR2: truncated inputs");
    r.inputs.reserve(count);
    frame = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (i == p1) frame = 0;
        const auto packed = in.integer();
        const auto delta = packed >> (r.platformer ? 3 : 1);
        const auto button = static_cast<std::uint8_t>(r.platformer ? ((packed >> 1) & 3) : 1);
        check(button != 0 && delta <= UINT64_MAX - frame, "GDR2: invalid input");
        frame += delta;
        Input input{frame, button, i >= p1, (packed & 1) != 0};
        if (!tag.empty()) {
            detail::Reader payload{in.take(in.integer())};
            if (timed) {
                input.subframe = static_cast<std::uint16_t>(payload.integer(999));
                check(payload.bytes.empty(), "GDR2: trailing subframe data");
                if (i && i != p1)
                    check(!detail::earlier(input, r.inputs.back()), "GDR2: unsorted subframes");
            }
        }
        r.inputs.push_back(input);
    }
    check(in.bytes.empty(), "GDR2: trailing data or incorrect input count");
    if (p1 && p1 != count) {
        std::inplace_merge(r.inputs.begin(), r.inputs.begin() + static_cast<std::ptrdiff_t>(p1),
                          r.inputs.end(), detail::earlier);
    }
    return r;
}

inline void save(const std::filesystem::path& path, const Replay& r) {
    const auto data = encode(r);
    auto temp = path;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
#if defined(_WIN32) || defined(__cpp_lib_ios_noreplace)
    std::ofstream out(temp, std::ios::binary | std::ios::noreplace);
    detail::check(out.good(), "GDR2: cannot create temporary output file");
#else
    // Older Apple libc++ versions lack ios::noreplace. Keep exclusive creation.
    auto* out = std::fopen(temp.c_str(), "wbx");
    detail::check(out != nullptr, "GDR2: cannot create temporary output file");
#endif
    try {
#if defined(_WIN32) || defined(__cpp_lib_ios_noreplace)
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        out.close();
        detail::check(out.good(), "GDR2: failed to write replay");
#else
        const auto n = std::fwrite(data.data(), 1, data.size(), out);
        const int status = std::fclose(out);
        detail::check(n == data.size() && status == 0, "GDR2: failed to write replay");
#endif
        std::filesystem::rename(temp, path);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw;
    }
}

[[nodiscard]] inline Replay load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = in.tellg();
    detail::check(size >= 0 && size <= static_cast<std::streamoff>(detail::maxBytes),
                  "GDR2: cannot open file or file too large");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    detail::check(in.good(), "GDR2: failed to read replay");
    return decode(data);
}

} // namespace dapath::gdr2
