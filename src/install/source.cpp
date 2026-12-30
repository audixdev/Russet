// SPDX-License-Identifier: GPL-3.0-or-later
#include "install/source.hpp"

#include <curl/curl.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <exception>
#include <mutex>
#include <utility>

#include "install/error.hpp"

namespace russet {
namespace {

class FileSource final : public Source {
 public:
  explicit FileSource(const std::filesystem::path& path) : path_(path) {
    fd_ = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    struct stat s;
    if (fd_ < 0 || fstat(fd_, &s) != 0) {
      const std::string why = std::strerror(errno);
      if (fd_ >= 0) close(fd_);
      throw InstallError(path.string() + ": " + why);
    }
    if (!S_ISREG(s.st_mode)) {
      close(fd_);
      throw InstallError(path.string() + " is not a file");
    }
    size_ = static_cast<uint64_t>(s.st_size);
  }
  ~FileSource() override { close(fd_); }

  uint64_t size() override { return size_; }

  void read(uint64_t offset, uint64_t length, const Sink& sink, std::stop_token stop) override {
    std::vector<char> buffer(1 << 20);
    while (length > 0) {
      if (stop.stop_requested()) throw Cancelled();
      const ssize_t n = pread(fd_, buffer.data(), std::min<uint64_t>(buffer.size(), length), static_cast<off_t>(offset));
      if (n < 0 && errno == EINTR) continue;
      if (n < 0) throw InstallError(path_.string() + ": " + std::strerror(errno));
      if (n == 0) throw InstallError(path_.string() + " ends too early: it is cut short");
      sink(buffer.data(), static_cast<size_t>(n));
      offset += static_cast<uint64_t>(n);
      length -= static_cast<uint64_t>(n);
    }
  }

 private:
  std::filesystem::path path_;
  int fd_;
  uint64_t size_;
};

class HttpSource final : public Source {
 public:
  explicit HttpSource(std::string url) : url_(std::move(url)) {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    curl_ = curl_easy_init();
    if (!curl_) throw InstallError("cannot start a download");
  }
  ~HttpSource() override { curl_easy_cleanup(curl_); }

  uint64_t size() override {
    if (size_) return size_;
    prepare({});
    curl_easy_setopt(curl_, CURLOPT_NOBODY, 1L);
    perform();
    curl_off_t n = -1;
    curl_easy_getinfo(curl_, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &n);
    if (n <= 0) throw InstallError(url_ + ": the server does not say how large it is");
    return size_ = static_cast<uint64_t>(n);
  }

  void read(uint64_t offset, uint64_t length, const Sink& sink, std::stop_token stop) override {
    if (length == 0) return;
    prepare(stop);
    left_ = length;
    sink_ = &sink;
    const std::string range = std::to_string(offset) + "-" + std::to_string(offset + length - 1);
    curl_easy_setopt(curl_, CURLOPT_RANGE, range.c_str());
    curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, &HttpSource::on_data);
    curl_easy_setopt(curl_, CURLOPT_WRITEDATA, this);
    perform();
    if (left_ != 0) throw InstallError("the download ended too early");
  }

 private:
  void prepare(std::stop_token stop) {
    curl_easy_reset(curl_);
    stop_ = std::move(stop);
    sink_ = nullptr;
    thrown_ = nullptr;
    error_[0] = 0;
    curl_easy_setopt(curl_, CURLOPT_URL, url_.c_str());
    curl_easy_setopt(curl_, CURLOPT_ERRORBUFFER, error_);
    curl_easy_setopt(curl_, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl_, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl_, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, 30L);
    // A connection that gives nothing for a minute is dead; the caller tries again from where it stopped.
    curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(curl_, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl_, CURLOPT_XFERINFOFUNCTION, &HttpSource::on_progress);
    curl_easy_setopt(curl_, CURLOPT_XFERINFODATA, this);
  }

  void perform() {
    const CURLcode code = curl_easy_perform(curl_);
    if (thrown_) std::rethrow_exception(std::exchange(thrown_, nullptr));
    if (stop_.stop_requested()) throw Cancelled();
    if (code != CURLE_OK) throw InstallError(error_[0] ? error_ : curl_easy_strerror(code));
  }

  static int on_progress(void* self, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<HttpSource*>(self)->stop_.stop_requested();
  }

  static size_t on_data(char* data, size_t, size_t n, void* p) {
    auto* self = static_cast<HttpSource*>(p);
    try {
      long status = 0;
      curl_easy_getinfo(self->curl_, CURLINFO_RESPONSE_CODE, &status);
      if (status != 206 || n > self->left_) throw InstallError("the server does not send parts of a file");
      (*self->sink_)(data, n);
      self->left_ -= n;
      return n;
    } catch (...) {  // not through curl, which is C
      self->thrown_ = std::current_exception();
      return CURL_WRITEFUNC_ERROR;
    }
  }

  std::string url_;
  CURL* curl_;
  uint64_t size_ = 0, left_ = 0;
  const Sink* sink_ = nullptr;
  std::stop_token stop_;
  std::exception_ptr thrown_;
  char error_[CURL_ERROR_SIZE] = "";
};

}  // namespace

std::string Source::read_all(uint64_t offset, uint64_t length, std::stop_token stop) {
  std::string out;
  out.reserve(length);
  read(offset, length, [&](const char* data, size_t n) { out.append(data, n); }, std::move(stop));
  return out;
}

std::unique_ptr<Source> open_file_source(const std::filesystem::path& path) {
  return std::make_unique<FileSource>(path);
}
std::unique_ptr<Source> open_http_source(const std::string& url) { return std::make_unique<HttpSource>(url); }

}  // namespace russet
