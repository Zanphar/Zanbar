#pragma once

#include "common.h"

#include <atomic>
#include <mutex>
#include <thread>

namespace wb {

struct AppEntry {
  std::wstring name;
  std::wstring aumid;
  std::shared_ptr<Gdiplus::Bitmap> icon;
};

class AppIndex {
 public:
  AppIndex() = default;
  AppIndex(const AppIndex&) = delete;
  AppIndex& operator=(const AppIndex&) = delete;
  ~AppIndex();

  void Start(HWND notifyWindow);
  void Stop();
  // Retarget the ready notification when the bar window is recreated.
  void SetNotifyWindow(HWND notifyWindow) { notifyWindow_ = notifyWindow; }
  bool Ready() const { return ready_.load(); }
  size_t Size();
  // UI-thread access after the ready notification.
  std::vector<AppEntry>& Entries() { return entries_; }
  void EnsureIcon(size_t index);

 private:
  void Worker();
  std::atomic<HWND> notifyWindow_{nullptr};
  std::thread worker_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> ready_{false};
  std::mutex mutex_;
  std::vector<AppEntry> entries_;
};

int MatchScore(const std::wstring& text, const std::wstring& query);
std::vector<size_t> RankNames(const std::vector<std::wstring>& names,
                              const std::wstring& query, size_t limit);

}  // namespace wb
