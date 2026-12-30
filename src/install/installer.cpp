// SPDX-License-Identifier: GPL-3.0-or-later
#include "install/installer.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/prctl.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zlib.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <memory>
#include <thread>

#include "install/error.hpp"
#include "install/files.hpp"
#include "install/source.hpp"
#include "install/zip.hpp"

namespace fs = std::filesystem;
using Step = russet::Progress::Step;

namespace russet {
namespace {

// Marks a folder as Russet's: nothing is ever removed or replaced in one without it.
constexpr const char* kMarker = ".russet";

std::string gigabytes(uint64_t n) { return std::to_string((n + 999'999'999) / 1'000'000'000) + " GB"; }

std::string base_name(const std::string& member) { return member.substr(member.rfind('/') + 1); }

uint64_t size_of(const fs::path& p) {
  std::error_code e;
  const auto n = fs::file_size(p, e);
  return e ? 0 : n;
}

// Makes <chosen>/<id>, or takes it when it is Russet's already.
class OutFile {
 public:
  OutFile(const fs::path& path, int flags) : path_(path) {
    fd_ = open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | flags, 0644);
    if (fd_ < 0) fail();
  }
  ~OutFile() { close(fd_); }
  OutFile(const OutFile&) = delete;
  OutFile& operator=(const OutFile&) = delete;
  void write(const char* data, size_t n) {
    while (n > 0) {
      const ssize_t w = ::write(fd_, data, n);
      if (w < 0 && errno == EINTR) continue;
      if (w <= 0) fail();
      data += w;
      n -= static_cast<size_t>(w);
    }
  }
  void sync() {
    if (fsync(fd_) != 0) fail();
  }

 private:
  [[noreturn]] void fail() { throw InstallError(path_.string() + ": " + std::strerror(errno)); }
  fs::path path_;
  int fd_;
};

// Reads a member, unpacks it when it is deflated, and checks it against the archive's checksum.
void check_member(Source& source, const ZipMember& m, const Source::Sink& sink, const std::function<void(size_t)>& read,
                  std::stop_token stop) {
  uLong crc = crc32(0, nullptr, 0);
  uint64_t size = 0;
  const auto take = [&](const char* data, size_t n) {
    crc = crc32_z(crc, reinterpret_cast<const Bytef*>(data), n);
    size += n;
    if (sink) sink(data, n);
  };
  bool ok = true;
  if (!m.deflated) {
    source.read(m.data, m.packed, [&](const char* data, size_t n) { take(data, n); read(n); }, stop);
  } else {
    z_stream z{};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) throw InstallError("out of memory");
    const std::unique_ptr<z_stream, int (*)(z_stream*)> end(&z, inflateEnd);
    std::vector<char> out(1 << 18);
    int state = Z_OK;
    source.read(m.data, m.packed, [&](const char* data, size_t n) {
      z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data));
      z.avail_in = static_cast<uInt>(n);
      while (state == Z_OK && (z.avail_in > 0 || z.avail_out == 0)) {
        z.next_out = reinterpret_cast<Bytef*>(out.data());
        z.avail_out = static_cast<uInt>(out.size());
        state = inflate(&z, Z_NO_FLUSH);
        take(out.data(), out.size() - z.avail_out);
      }
      read(n);
    }, stop);
    ok = state == Z_STREAM_END;
  }
  if (!ok || size != m.unpacked || crc != m.crc) throw InstallError(base_name(m.name) + " is damaged: its checksum is wrong");
}

const char* step_text(const std::string& step) {
  if (step == "system") return "unpacking the system";
  if (step == "cryptex") return "unpacking the system's libraries";
  if (step == "cache") return "preparing the shared libraries";
  return "preparing the system";
}

}  // namespace

bool claimed(const fs::path& folder) {
  std::error_code e;
  return fs::exists(folder / kMarker, e);
}

void claim(const fs::path& folder) {
  std::error_code e;
  if (fs::exists(folder / kMarker, e)) return;
  if (fs::exists(folder, e) && !fs::is_empty(folder, e))
    throw InstallError(folder.string() + " has files in it that are not Russet's: choose another folder");
  fs::create_directories(folder, e);
  if (e) throw InstallError(folder.string() + ": " + e.message());
  write_file(folder / kMarker, "This folder is Russet's. Uninstalling macOS in Russet removes it.\n");
}

Installer::Installer(const Firmware& firmware, InstallOptions options)
    : free_space(russet::free_space), firmware_(firmware), options_(std::move(options)) {
  options_.fwprep = fs::absolute(options_.fwprep);  // it is run from another folder
  if (!options_.ipsw) download_ = fs::absolute(options_.firmware_folder) / firmware_.id();
  system_ = fs::absolute(options_.system_folder) / firmware_.id();
  // One folder for both would mix Apple's downloads into the system's own.
  if (download_ == system_) download_ = fs::absolute(options_.firmware_folder) / (firmware_.id() + "-download");
}

bool Installer::installed() const {
  std::error_code e;
  return fs::exists(system_ / ".ready", e);
}

std::vector<SpaceNeed> Installer::space_needed() const {
  uint64_t download = 0;
  if (!options_.ipsw)
    for (const auto& m : firmware_.members) {
      const fs::path whole = download_ / base_name(m.name);
      if (size_of(whole) == m.unpacked) continue;
      download += m.packed - std::min(m.packed, size_of(whole.string() + ".part"));
      if (m.packed != m.unpacked) download += m.unpacked;
    }
  const uint64_t system = firmware_.prepared_size + firmware_.room_for_use;
  std::vector<SpaceNeed> out;
  if (download == 0 || same_file_system(download_, system_)) {
    out.push_back({system_, system + download, free_space(system_)});
  } else {
    out.push_back({system_, system, free_space(system_)});
    out.push_back({download_, download, free_space(download_)});
  }
  return out;
}

void Installer::check(std::stop_token stop) {
  if (stop.stop_requested()) throw Cancelled();
  std::error_code e;
  if (!fs::is_regular_file(options_.fwprep, e)) throw InstallError("Russet's fwprep is missing: " + options_.fwprep.string());
  for (const auto& folder : {system_, download_})
    if (!folder.empty())
      if (const std::string why = folder_problem(folder); !why.empty()) throw InstallError(why);
  // A system that an earlier try left half made is made anew, so its space counts as free.
  if (fs::exists(system_ / kMarker, e)) remove_tree(system_ / "root");
  for (const auto& need : space_needed())
    if (!need.enough())
      throw InstallError("not enough free space in " + need.folder.parent_path().string() + ": " + gigabytes(need.needed) +
                         " needed, " + std::to_string(need.free / 1'000'000'000) + " GB free");
}

void Installer::download(const OnProgress& on_progress, std::stop_token stop) {
  const uint64_t total = firmware_.download_size();
  uint64_t done = 0;
  std::vector<FirmwareMember> wanted;
  for (const auto& m : firmware_.members) {
    // Only a file that passed its checksum has its final name.
    if (size_of(download_ / base_name(m.name)) == m.unpacked) done += m.packed;
    else wanted.push_back(m);
  }
  on_progress({Step::kDownload, done, total});
  if (wanted.empty()) return;

  const auto source = open_http_source(firmware_.url);
  // Retries what a connection breaks, but not what the user or the disk does.
  const auto patiently = [&](const auto& attempt) {
    for (int tries = 0;;) {
      const uint64_t before = done;
      try {
        return attempt();
      } catch (const Cancelled&) {
        throw;
      } catch (const InstallError& e) {
        tries = done > before ? 1 : tries + 1;
        if (tries > 6) throw InstallError(std::string("the download from Apple keeps failing: ") + e.what());
      }
      for (int i = 0; i < tries * 10; ++i) {
        if (stop.stop_requested()) throw Cancelled();
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
      }
    }
  };
  const auto members = patiently([&] { return find_members(*source, wanted, stop); });

  for (const auto& m : members) {
    const fs::path whole = download_ / base_name(m.name);
    const fs::path part = whole.string() + ".part";
    uint64_t have = size_of(part);
    if (have > m.packed) {
      fs::remove(part);
      have = 0;
    }
    done += have;
    {
      OutFile out(part, O_APPEND);
      std::exception_ptr disk;  // a full disk is no reason to try again
      patiently([&] {
        if (disk) std::rethrow_exception(disk);
        source->read(m.data + have, m.packed - have, [&](const char* data, size_t n) {
          out.write(data, n);
          have += n;
          done += n;
          on_progress({Step::kDownload, done, total});
        }, stop);
      });
      out.sync();
    }
    // The packed file as an archive of its own, whose only member starts at its first byte
    const auto file = open_file_source(part);
    ZipMember here = m;
    here.data = 0;
    const fs::path unpacked = whole.string() + ".new";
    try {
      std::unique_ptr<OutFile> out;
      if (m.deflated) out = std::make_unique<OutFile>(unpacked, O_TRUNC);
      uint64_t checked = 0;
      check_member(*file, here, out ? Source::Sink([&](const char* d, size_t n) { out->write(d, n); }) : Source::Sink(),
                   [&](size_t n) { on_progress({Step::kVerify, checked += n, m.packed}); }, stop);
      if (out) out->sync();
    } catch (const Cancelled&) {
      throw;
    } catch (const InstallError& e) {
      fs::remove(part);
      fs::remove(unpacked);
      throw InstallError(std::string(e.what()) + ". It was removed; try again to download it anew.");
    }
    if (m.deflated) fs::remove(part);
    fs::rename(m.deflated ? unpacked : part, whole);
  }
}

void Installer::verify_local(const OnProgress& on_progress, std::stop_token stop) {
  const auto source = open_file_source(*options_.ipsw);
  const auto members = find_members(*source, firmware_.members, stop);
  if (source->size() != firmware_.ipsw_size)
    throw InstallError("the IPSW is not Apple's macOS " + firmware_.version + " (" + firmware_.build + "): its size is wrong");
  uint64_t done = 0;
  for (const auto& m : members)
    check_member(*source, m, {}, [&](size_t n) { on_progress({Step::kVerify, done += n, firmware_.download_size()}); }, stop);
}

void Installer::unpack(const OnProgress& on_progress, std::stop_token stop) {
  const fs::path root = system_ / "root", work = system_ / "work", log = system_ / "install.log";
  fs::path files = download_;
  int input = -1;
  if (options_.ipsw) {
    // fwprep reads the IPSW from its standard input, and writes the small files it takes out of it, and Apple's keys,
    // beside. It tells the macOS version by the system image's name being there, which it only looks for.
    fs::create_directories(work);
    write_file(work / firmware_.system_image, "");
    files = work;
    input = open(options_.ipsw->c_str(), O_RDONLY | O_CLOEXEC);
  } else {
    input = open("/dev/null", O_RDONLY | O_CLOEXEC);
  }
  int out[2];
  const int errors = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (input < 0 || errors < 0 || pipe2(out, O_CLOEXEC) != 0)
    throw InstallError(std::string("cannot start fwprep: ") + std::strerror(errno));

  std::vector<std::string> args{options_.fwprep.string(), "install", "-firmware", files.string(), "-root", root.string(),
                                // only an iPhone's or iPad's preparation runs it; fwprep wants the name all the same
                                "-ikernel", "/nonexistent", "-device", firmware_.device, "-keep"};
  if (options_.ipsw) args.push_back("-local-ipsw");
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(a.data());
  argv.push_back(nullptr);

  const pid_t parent = getpid();
  const pid_t child = fork();
  if (child == 0) {
    // Ends with Russet, however that ends
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() != parent) _exit(1);
    setpgid(0, 0);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
    dup2(input, 0);
    dup2(out[1], 1);
    dup2(errors, 2);
    if (chdir(system_.c_str()) == 0) execv(argv[0], argv.data());
    dprintf(2, "%s: %s\n", argv[0], std::strerror(errno));
    _exit(127);
  }
  const int fork_error = errno;
  if (child > 0) setpgid(child, child);  // here too: whichever comes first
  close(input);
  close(errors);
  close(out[1]);
  if (child < 0) {
    close(out[0]);
    throw InstallError(std::string("cannot start fwprep: ") + std::strerror(fork_error));
  }

  std::string line, step, error;
  uint64_t before = 0, in_step = 0;
  const auto on_line = [&] {
    if (line.starts_with("step ")) {
      step = line.substr(5);
      before += in_step;
      in_step = 0;
      on_progress({Step::kUnpack, before, firmware_.prepared_size});
    } else if (line.starts_with("progress ")) {
      in_step = std::strtoull(line.c_str() + 9, nullptr, 10);
      on_progress({Step::kUnpack, before + in_step, firmware_.prepared_size});
    } else if (line.starts_with("error ")) {
      error = line.substr(6);
    }
  };
  bool cancelled = false;
  for (;;) {
    if (!cancelled && stop.stop_requested()) {
      cancelled = true;
      kill(-child, SIGKILL);  // with what it started. Nothing is lost: its half-made system is removed
    }
    pollfd p{out[0], POLLIN, 0};
    if (poll(&p, 1, 200) <= 0) continue;
    char buffer[4096];
    const ssize_t n = read(out[0], buffer, sizeof buffer);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    for (ssize_t i = 0; i < n; ++i) {
      if (buffer[i] != '\n') {
        line += buffer[i];
        continue;
      }
      on_line();
      line.clear();
    }
  }
  close(out[0]);
  int status = 0;
  while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
  if (cancelled || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    remove_tree(root);
    if (cancelled) throw Cancelled();
    throw InstallError(std::string(step_text(step)) + " failed: " + (error.empty() ? "fwprep ended early" : error) +
                       " (details in " + log.string() + ")");
  }
  remove_tree(work);
}

void Installer::run(const OnProgress& on_progress, std::stop_token stop) {
  if (installed()) return;
  on_progress({Step::kCheck});
  if (options_.ipsw) (void)open_file_source(*options_.ipsw);  // is it there at all?
  check(stop);
  claim(system_);
  const FolderLock system_lock(system_);
  std::optional<FolderLock> download_lock;
  if (options_.ipsw) {
    verify_local(on_progress, stop);
  } else {
    claim(download_);
    download_lock.emplace(download_);
    download(on_progress, stop);
  }
  unpack(on_progress, stop);
  on_progress({Step::kFinish});
  write_file(system_ / ".ready", firmware_.id() + "\n");
  if (!options_.ipsw && !options_.keep_download) {
    download_lock.reset();
    remove_tree(download_);
  }
}

void uninstall(const fs::path& system_folder, const Firmware& firmware) {
  const fs::path system = fs::absolute(system_folder) / firmware.id();
  std::error_code e;
  if (!fs::exists(system, e)) throw InstallError("macOS is not installed in " + system_folder.string());
  if (!fs::exists(system / kMarker, e)) throw InstallError(system.string() + " is not Russet's: not removed");
  {
    const FolderLock lock(system);
    // russet-session holds this one while a macOS runs from here.
    const int used = open((system / ".in-use").c_str(), O_RDWR | O_CLOEXEC);
    const bool runs = used >= 0 && flock(used, LOCK_EX | LOCK_NB) != 0;
    if (used >= 0) close(used);
    if (runs) throw InstallError("macOS is running. Shut it down first.");
    fs::remove(system / ".ready");
  }
  remove_tree(system);
}

}  // namespace russet
