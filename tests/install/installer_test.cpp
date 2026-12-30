// SPDX-License-Identifier: GPL-3.0-or-later
// The installer against a small stand-in for an IPSW, a local web server and a stand-in for fwprep:
// download, resume, damage, low space, cancelling, wrong files, and that nothing is touched outside its folders.
#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>

#include "check.hpp"
#include "install/error.hpp"
#include "install/files.hpp"
#include "install/installer.hpp"
#include "install/source.hpp"
#include "install/zip.hpp"

namespace fs = std::filesystem;
using namespace russet;

namespace {

fs::path g_dir;  // this test's own
std::string g_sources;

std::string slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
void spit(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

struct Setup {
  Firmware firmware;
  InstallOptions options;
  explicit Setup(const Firmware& f, const std::string& name) : firmware(f) {
    options.firmware_folder = g_dir / name / "firmware";
    options.system_folder = g_dir / name / "systems";
    options.fwprep = g_sources + "/fake_fwprep.sh";
    fs::create_directories(g_dir / name);
  }
  fs::path system() const { return options.system_folder / firmware.id(); }
  fs::path download() const { return options.firmware_folder / firmware.id(); }
};

// The error's text, "" when it went well
std::string install(Setup& s, std::stop_token stop = {}, uint64_t free = 1ull << 50, OnProgress progress = {}) {
  Installer i(s.firmware, s.options);
  i.free_space = [free](const fs::path&) { return free; };
  try {
    i.run(progress ? progress : [](const Progress&) {}, stop);
    return "";
  } catch (const InstallError& e) {
    return *e.what() ? e.what() : "?";
  }
}
bool has(const std::string& text, const char* part) {
  const bool yes = text.find(part) != std::string::npos;
  if (!yes) std::fprintf(stderr, "\"%s\" does not say \"%s\"\n", text.c_str(), part);
  return yes;
}

}  // namespace

int main(int, char** argv) {
  g_sources = argv[1];
  char name[] = "/tmp/russet-install-test-XXXXXX";
  g_dir = mkdtemp(name);
  const fs::path ipsw = g_dir / "test.ipsw";

  Firmware f{.version = "1.0", .build = "1A1", .device = "Mac", .url = "", .ipsw_size = 0, .members = {},
             .system_image = "system.dmg.aea", .prepared_size = 100'000'000, .room_for_use = 50'000'000};
  FILE* p = popen((g_sources + "/make_ipsw.py " + ipsw.string()).c_str(), "r");
  char member[128];
  unsigned long long packed, unpacked;
  while (std::fscanf(p, "%127s %llu %llu", member, &packed, &unpacked) == 3)
    if (std::string(member) != "other.bin") f.members.push_back({member, packed, unpacked});
  pclose(p);
  f.ipsw_size = fs::file_size(ipsw);
  CHECK(f.members.size() == 2 && f.members[0].packed < f.members[0].unpacked);

  int out[2];
  CHECK(pipe(out) == 0);
  const pid_t server = fork();
  if (server == 0) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    dup2(out[1], 1);
    const std::string script = g_sources + "/range_server.py";
    execl(script.c_str(), script.c_str(), ipsw.c_str(), nullptr);
    _exit(127);
  }
  FILE* port_pipe = fdopen(out[0], "r");
  int port = 0;
  CHECK(std::fscanf(port_pipe, "%d", &port) == 1);
  f.url = "http://127.0.0.1:" + std::to_string(port) + "/test.ipsw";
  const fs::path mode = ipsw.string() + ".mode";
  const std::string archive = slurp(ipsw);
  const std::string image = [&] {
    const auto s = open_file_source(ipsw);
    const auto m = find_members(*s, f.members, {});
    CHECK(m[0].deflated && !m[1].deflated);
    return s->read_all(m[1].data, m[1].packed, {});
  }();

  {  // a download, kept
    Setup s(f, "download");
    s.options.keep_download = true;
    uint64_t last = 0;
    bool forward = true;
    CHECK(install(s, {}, 1ull << 50, [&](const Progress& p) {
            if (p.step != Progress::Step::kDownload) return;
            forward &= p.done >= last;
            last = p.done;
          }) == "");
    CHECK(forward && last == f.download_size());
    CHECK(fs::exists(s.system() / ".ready") && fs::exists(s.system() / "root/private/readonly/file"));
    CHECK(slurp(s.download() / "system.dmg.aea") == image);
    CHECK(slurp(s.download() / "tree.im4p").substr(0, 12) == "device tree ");
    CHECK(has(slurp(s.system() / "root/seen"), "system.dmg.aea"));
    CHECK(install(s) == "");  // again: nothing to do

    // Uninstalling takes the system only, read-only folders and all.
    uninstall(s.options.system_folder, f);
    CHECK(!fs::exists(s.system()) && fs::exists(s.download() / "system.dmg.aea"));
  }
  {  // a connection that breaks again and again; the download goes afterwards
    Setup s(f, "drops");
    spit(mode, "drop 1100000");
    CHECK(install(s) == "");
    fs::remove(mode);
    CHECK(fs::exists(s.system() / ".ready") && !fs::exists(s.download()));
  }
  {  // cancelled while it downloads, then resumed: what was there is not fetched again
    Setup s(f, "resume");
    s.options.keep_download = true;
    spit(mode, "slow");
    std::stop_source stop;
    CHECK(install(s, stop.get_token(), 1ull << 50, [&](const Progress& p) {
            if (p.step == Progress::Step::kDownload && p.done > 1'000'000) stop.request_stop();
          }) == "cancelled");
    fs::remove(mode);
    const uint64_t had = fs::file_size(s.download() / "system.dmg.aea.part");
    CHECK(had > 900'000 && had < image.size() && !fs::exists(s.system() / ".ready"));
    // Half of what is there is changed, so that fetching it again would show.
    uint64_t first = ~0ull;
    CHECK(install(s, {}, 1ull << 50, [&](const Progress& p) {
            if (p.step == Progress::Step::kDownload && p.done > f.members[0].packed && first == ~0ull) first = p.done;
          }) == "");
    CHECK(first > had);
    CHECK(slurp(s.download() / "system.dmg.aea") == image);
  }
  {  // damage in what an earlier try left: found, removed, and right the next time
    Setup s(f, "damaged-part");
    fs::create_directories(s.download());
    spit(s.download() / ".russet", "");
    spit(s.download() / "system.dmg.aea.part", std::string(500'000, 'x'));
    CHECK(has(install(s), "system.dmg.aea is damaged"));
    CHECK(!fs::exists(s.download() / "system.dmg.aea.part") && !fs::exists(s.system() / "root"));
    CHECK(install(s) == "");
  }
  {  // low space: said before anything is written
    Setup s(f, "space");
    CHECK(has(install(s, {}, 100'000'000), "not enough free space"));
    CHECK(!fs::exists(s.options.system_folder) && !fs::exists(s.options.firmware_folder));
    Installer i(s.firmware, s.options);
    const auto need = i.space_needed();
    CHECK(need.size() == 1 && need[0].needed > 150'000'000 + f.download_size());
  }
  {  // a server that gives no ranges
    Setup s(f, "whole");
    spit(mode, "whole");
    std::stop_source stop;
    std::thread later([&] { std::this_thread::sleep_for(std::chrono::seconds(1)); stop.request_stop(); });
    CHECK(install(s, stop.get_token()) == "cancelled");  // it goes on trying until then
    later.join();
    fs::remove(mode);
  }
  {  // a local IPSW: read in place, nothing downloaded, the file left as it was
    Setup s(f, "local");
    s.options.firmware_folder.clear();
    s.options.ipsw = ipsw;
    CHECK(install(s) == "");
    CHECK(std::stoull(slurp(s.system() / "root/stdin")) == archive.size());
    CHECK(slurp(ipsw) == archive && !fs::exists(s.system() / "work"));
  }
  const auto local = [&](const char* name, const std::string& data) {
    Setup s(f, name);
    s.options.ipsw = g_dir / name / "a.ipsw";
    spit(*s.options.ipsw, data);
    const std::string error = install(s);
    CHECK(!fs::exists(s.system() / "root"));
    return error;
  };
  CHECK(has(local("cut", archive.substr(0, 2'000'000)), "not a whole IPSW"));
  CHECK(has(local("text", "hello"), "not a whole IPSW"));
  CHECK(has(local("empty", ""), "not a whole IPSW"));
  {
    std::string bad = archive;
    bad[bad.find(image.substr(0, 64)) + 1'234'567] ^= 1;
    CHECK(has(local("flipped", bad), "system.dmg.aea is damaged"));
    // Damage anywhere in the directory must end in an error or do no harm, never in a crash.
    const size_t directory = archive.rfind("PK\x01\x02", archive.size()) - 200;
    for (size_t at = directory; at < archive.size(); ++at) {
      std::string d = archive;
      d[at] = static_cast<char>(~d[at]);
      spit(g_dir / "fuzz", d);
      try {
        const auto source = open_file_source(g_dir / "fuzz");
        for (const auto& m : find_members(*source, f.members, {})) CHECK(m.data + m.packed <= d.size());
      } catch (const InstallError&) {
      }
    }
  }
  {  // another macOS version
    Setup s(f, "other");
    s.firmware.members[1].packed = s.firmware.members[1].unpacked = 5;
    s.options.ipsw = ipsw;
    CHECK(has(install(s), "another macOS version"));
  }
  {  // fwprep fails: its reason is told, and no half system stays
    Setup s(f, "fail");
    s.options.ipsw = ipsw;
    setenv("FAKE_FWPREP", "fail", 1);
    CHECK(has(install(s), "the volume is bad"));
    CHECK(!fs::exists(s.system() / "root") && !fs::exists(s.system() / ".ready"));
    unsetenv("FAKE_FWPREP");
    CHECK(install(s) == "");
  }
  {  // cancelled while it unpacks: at once, with everything it started
    Setup s(f, "hang");
    s.options.ipsw = ipsw;
    setenv("FAKE_FWPREP", "hang", 1);
    std::stop_source stop;
    std::thread later([&] {
      while (slurp(s.system() / "child").empty()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
      stop.request_stop();
    });
    const auto start = std::chrono::steady_clock::now();
    CHECK(install(s, stop.get_token()) == "cancelled");
    later.join();
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    CHECK(!fs::exists(s.system() / "root"));
    const pid_t child = std::stoi(slurp(s.system() / "child"));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(kill(child, 0) != 0);
    unsetenv("FAKE_FWPREP");
  }
  {  // a folder that holds the user's own files is neither used nor removed
    Setup s(f, "mine");
    fs::create_directories(s.system());
    spit(s.system() / "thesis.txt", "mine");
    CHECK(has(install(s), "not Russet's"));
    std::string error;
    try {
      uninstall(s.options.system_folder, f);
    } catch (const InstallError& e) {
      error = e.what();
    }
    CHECK(has(error, "not Russet's"));
    CHECK(slurp(s.system() / "thesis.txt") == "mine");
  }
  {  // removing follows no link out of the folder
    fs::create_directories(g_dir / "tree/sub");
    spit(g_dir / "outside", "stays");
    fs::create_symlink(g_dir / "outside", g_dir / "tree/link");
    fs::create_directory_symlink(g_dir / "local", g_dir / "tree/sub/link");
    remove_tree(g_dir / "tree");
    CHECK(!fs::exists(g_dir / "tree") && slurp(g_dir / "outside") == "stays" && fs::exists(g_dir / "local"));
  }
  {  // one at a time
    const FolderLock lock(g_dir);
    std::string error;
    try {
      const FolderLock again(g_dir);
    } catch (const InstallError& e) {
      error = e.what();
    }
    CHECK(has(error, "in use"));
  }

  kill(server, SIGKILL);
  remove_tree(g_dir);
  return check::result();
}
