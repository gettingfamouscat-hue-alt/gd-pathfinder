#include <dapath/gdr2.hpp>

#include <initializer_list>
#include <iostream>
#include <limits>

#ifdef DAPATH_TEST_LIBGDR
#include <gdr/gdr.hpp>
#endif

using namespace dapath::gdr2;

namespace {

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

template<class Function>
void reject(Function fn) {
    try { fn(); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Expected rejection of invalid replay");
}

void roundTrip(const Replay& r) {
    auto bytes = encode(r);
    require(decode(bytes) == r, "Round trip changed replay");
#ifdef DAPATH_TEST_LIBGDR
    auto result = gdr::Replay<>::importData(bytes);
    require(result.isOk(), "Reference importer rejected export");
    auto other = result.unwrap();
    require(other.inputs.size() == r.inputs.size(), "Reference input count");
    for (std::size_t i = 0; i < r.inputs.size(); ++i) {
        const auto& b = other.inputs[i];
        require(r.inputs[i] == Input{b.frame, b.button, b.player2, b.down}, "Reference input mismatch");
    }
    require(other.exportData().unwrap() == bytes, "Reference writer changed export");
#endif
}

void referenceFixture() {
    // Generated independently by libGDR a55d2bf, using gdr::Replay<>.
    const std::vector<std::uint8_t> reference = {
        0x47, 0x44, 0x52, 0x02, 0x00, 0x04, 0x74, 0x65, 0x73, 0x74, 0x02, 0x32, 0x50,
        0x3f, 0xc0, 0x00, 0x00, 0xcb, 0xac, 0x01, 0x40, 0xd3, 0x88, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x9b, 0x07, 0x02, 0x01, 0x00, 0x06, 0x44, 0x61, 0x50, 0x61, 0x74,
        0x68, 0x01, 0x95, 0x9a, 0xef, 0x3a, 0x04, 0x44, 0x65, 0x6d, 0x6f, 0x00, 0x04,
        0x28, 0x57, 0x01, 0x84, 0x3f, 0x06, 0x04, 0x01, 0x04, 0x01, 0x80, 0x02, 0x03,
        0x80, 0x01
    };
    Replay r;
    r.author = "test";
    r.description = "2P";
    r.duration = 1.5f;
    r.framerate = 20'000;
    r.levelName = "Demo";
    r.levelId = 123456789;
    r.seed = 923;
    r.coins = 2;
    r.ldm = true;
    r.deaths = {40, 127, 128, 8196};
    r.inputs = {{0, 1, false, true}, {1, 1, true, true}, {2, 1, false, false},
                {2, 1, false, true}, {65, 1, true, false}, {130, 1, false, false}};
    require(encode(r) == reference, "Bytes differ from libGDR fixture");
    roundTrip(r);

    for (std::size_t i = 0; i < reference.size(); ++i)
        reject([&] { (void)decode(std::span(reference).first(i)); });
    auto corrupt = reference;
    corrupt[58] = 7; // P1 count > total
    reject([&] { (void)decode(corrupt); });
    corrupt = reference;
    corrupt[3] = 3;
    reject([&] { (void)decode(corrupt); });
    corrupt = reference;
    corrupt.insert(corrupt.end(), 0);
    reject([&] { (void)decode(corrupt); });
    corrupt.assign(16, 0xff);
    corrupt[0] = 'G'; corrupt[1] = 'D'; corrupt[2] = 'R';
    reject([&] { (void)decode(corrupt); });
}

void inputCases() {
    Replay r;
    roundTrip(r);
    r.framerate = 239.99975;
    r.description.assign(300, 'x');
    r.platformer = true;
    r.inputs = {{0, 3, false, true}, {0, 2, true, true}, {20, 2, true, false},
                {3210, 3, false, false}, {3210, 1, false, true}, {3210, 1, true, true}};
    roundTrip(r);
    r.inputs = {{12, 1, true, true}, {12, 1, true, false}};
    roundTrip(r);
    r.inputs[1].frame = 11;
    reject([&] { (void)encode(r); });
    r.inputs[1].frame = UINT64_MAX;
    reject([&] { (void)encode(r); });
    r.inputs = {{0, 2, false, true}};
    r.platformer = false;
    reject([&] { (void)encode(r); });
    r.inputs.clear();
    r.framerate = std::numeric_limits<double>::infinity();
    reject([&] { (void)encode(r); });
    r.framerate = 0;
    reject([&] { (void)encode(r); });

    Replay spam;
    spam.framerate = 20'000;
    spam.duration = 1;
    for (std::uint64_t tick = 0; tick < 20'000; ++tick)
        spam.inputs.push_back({tick, 1, false, tick % 2 == 0});
    roundTrip(spam);
    require(encode(spam).size() < 20'100, "Excessive size for dense 10,000 CPS replay");
    spam.framerate = 240;
    for (auto& input : spam.inputs) input.frame = input.frame * 240 / 20'000;
    roundTrip(spam); // preserves order even with many edges in the same tick
}

void extensions() {
    Replay r;
    r.inputs = {{0, 1, false, true}, {1, 1, false, false}};
    auto bytes = encode(r);
    // Replace the two bare events with events carrying opaque extensions.
    bytes.resize(bytes.size() - 2);
    bytes.insert(bytes.end(), {1, 2, 98, 99, 2, 1, 100});
    bytes[4] = 1;
    bytes.insert(bytes.begin() + 5, 'X');
    auto imported = decode(bytes);
    require(imported.skippedExtensions && imported.inputs == r.inputs, "Extension parsing");
    reject([&] { (void)encode(imported); });
    bytes.pop_back();
    reject([&] { (void)decode(bytes); });
}

#ifdef DAPATH_TEST_LIBGDR
struct TimedInput : gdr::Input<"dapath.subframe.v1"> {
    std::uint16_t offset = 0;
    void parseExtension(binary_reader& in) override { in >> offset; }
    void saveExtension(binary_writer& out) const override { out << offset; }
};
#endif

void subframes() {
    Replay r;
    r.inputs = {{10, 1, false, true}, {10, 1, false, false, 1},
                {10, 1, true, true, 1}, {10, 1, true, false, 128},
                {10, 1, false, true, 999}, {11, 1, false, false}};
    auto bytes = encode(r);
    require(decode(bytes) == r, "Subframe order or timing changed");
#ifdef DAPATH_TEST_LIBGDR
    auto plain = gdr::Replay<>::importData(bytes);
    require(plain.isOk() && plain.unwrap().inputs.size() == r.inputs.size(), "Plain libGDR reader");
    auto timed = gdr::Replay<void, TimedInput>::importData(bytes);
    require(timed.isOk(), "libGDR rejected subframes");
    auto other = timed.unwrap();
    require(other.exportData().unwrap() == bytes, "libGDR changed subframes");
#endif
    r.inputs = {{0, 1, false, true, 999}, {0, 1, false, false, 1}};
    reject([&] { (void)encode(r); });
    r.inputs[0].subframe = 1000;
    r.inputs[1].frame = 1;
    reject([&] { (void)encode(r); });

    r.inputs = {{0, 1, false, true}, {0, 1, false, false, 1}};
    bytes = encode(r);
    const std::vector<std::uint8_t> edges{1, 1, 0, 0, 1, 1};
    require(std::equal(edges.rbegin(), edges.rend(), bytes.rbegin()), "Expected a 0.001 tick tap");
    bytes[bytes.size() - 4] = 2; // down after release
    reject([&] { (void)decode(bytes); });
    bytes.resize(bytes.size() - edges.size());
    auto corrupt = [&](std::initializer_list<std::uint8_t> payload) {
        auto bad = bytes;
        bad.insert(bad.end(), {1, 1, 0, 0});
        bad.insert(bad.end(), payload);
        reject([&] { (void)decode(bad); });
    };
    corrupt({2, 0xe8, 7}); // 1000
    corrupt({2, 1, 0}); // trailing data
    corrupt({2, 0x80, 0}); // noncanonical varint
    corrupt({2, 0x80}); // truncated payload
    corrupt({0});
}

void files() {
    const auto name = "dapath-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".gdr2";
    const auto path = std::filesystem::temp_directory_path() / name;
    Replay r;
    save(path, r);
    r.inputs.push_back({1, 1, false, true});
    save(path, r);
    require(load(path) == r, "Saved replay differs");
    auto broken = r;
    broken.duration = -1;
    reject([&] { save(path, broken); });
    require(load(path) == r, "Failed export damaged previous file");
    std::filesystem::remove(path);
    reject([&] { (void)load(path); });
}

} // namespace

int main() {
    try {
        referenceFixture();
        inputCases();
        extensions();
        subframes();
        files();
        std::cout << "GDR2 tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
