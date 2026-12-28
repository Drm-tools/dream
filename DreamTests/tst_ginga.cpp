// SPDX-License-Identifier: GPL-2.0-or-later
#include "../src/datadecoding/GingaCarousel.h"
#include <cassert>

// Single-segment MOT groups, with the directory format emitted by WSCS.
static void send(CGingaCarousel& decoder, int type, int id, const std::string& payload)
{
    CVector<_BINARY> bits(8 * (9 + payload.size()));
    bits.ResetBitAccess();
    bits.Enqueue(0x30 | type, 8);
    bits.Enqueue(0x0f, 8);
    bits.Enqueue(0x8000, 16);
    bits.Enqueue(0x12, 8);
    bits.Enqueue(id, 16);
    bits.Enqueue(payload.size(), 16);
    for (unsigned char c : payload)
        bits.Enqueue(c, 8);
    decoder.AddDataUnit(bits);
}

int main()
{
    using namespace std::string_literals;
    const auto directory =
        "\x00\x00\x00\x4a\x00\x02\x00\x00\x00\x00\x00\x00\x0c"
        "\x00\xe2\x09\x01main.ncl"
        "\x00\x00\x00\x00\x00\x30\x09\x00\x00\xcc\x09\x40main.ncl"
        "\x00\x01\x00\x00\x00\x40\x0d\x80\x00\xcc\x12\x40scripts/radio.lua"s;
    CGingaCarousel rx(1);
    send(rx, 4, 1, "Lua!");
    send(rx, 6, 2, directory);
    send(rx, 4, 1, "Lua!");
    assert(!rx.snapshot(true).ready());
    assert(rx.snapshot(false).received == 1);
    send(rx, 4, 0, "NCL");
    const auto app = rx.snapshot(true);
    assert(app.ready() && app.directory == 2 && app.entry == "main.ncl");
    assert(app.files.at("main.ncl") == "NCL");
    assert(app.files.at("scripts/radio.lua") == "Lua!");
    assert(rx.snapshot(false).files.empty());
    assert(!rx.NewObjectAvailable());

    auto changed = directory;
    changed[46] = 3; // new TransportId for the Lua file
    send(rx, 6, 4, changed);
    assert(!rx.snapshot(true).ready());
    send(rx, 4, 3, "new!");
    assert(rx.snapshot(true).files.at("scripts/radio.lua") == "new!");

    changed[16] = 2; // unsupported DirectoryIndex profile
    send(rx, 6, 5, changed);
    assert(!rx.snapshot(true).ready());
    assert(CGingaCarousel::validPath("images/logo.png"));
    for (auto path : {"", "/", "../a", "foo/../a", "a//b", "C:/a", "a\\b", "file:x", "/logo"})
        assert(!CGingaCarousel::validPath(path));
    assert(!CGingaCarousel::validPath("a\0b"s));
}
