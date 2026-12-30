// SPDX-License-Identifier: GPL-3.0-or-later
// What the host gives a running macOS beside its files: its network, a battery, and a way in to its shell. Each
// function serves until `alive` is false, on a thread of its own.
#pragma once

#include <atomic>
#include <filesystem>

namespace russet {

// A Unix socket's descriptor, or -1. Paths may be longer than a socket address holds.
int listen_at(const std::filesystem::path& socket);
int connect_to(const std::filesystem::path& socket);

// The host's IPv4 address, route and name servers, in the files beside macOS's root that iCore reads.
void publish_network(const std::filesystem::path& machine, const std::atomic<bool>& alive);

// A battery that is always full, on its charger.
void serve_battery(const std::filesystem::path& socket, const std::atomic<bool>& alive);

// Passes each connection to `socket` on to `guest`, a socket in macOS's files, which only the session sees.
void forward(const std::filesystem::path& socket, const std::filesystem::path& guest, const std::atomic<bool>& alive);

}  // namespace russet
