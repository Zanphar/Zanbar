#include "apps.h"

#include "system.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>

#include <algorithm>
#include <cwctype>
#include <cstring>
#include <unordered_set>

namespace wb {
namespace {

std::wstring Lower(std::wstring s) {
  for (wchar_t& c : s) c = (wchar_t)towlower(c);
  return s;
}

std::shared_ptr<Gdiplus::Bitmap> BitmapFromHBitmap(HBITMAP source) {
  if (!source) return nullptr;
  BITMAP bitmap{};
  if (!GetObjectW(source, sizeof(bitmap), &bitmap) || bitmap.bmWidth <= 0 ||
      bitmap.bmHeight <= 0)
    return nullptr;
  const int width = bitmap.bmWidth;
  const int height = bitmap.bmHeight;
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  std::vector<uint8_t> pixels((size_t)width * height * 4);
  HDC dc = GetDC(nullptr);
  const int lines =
      GetDIBits(dc, source, 0, height, pixels.data(), &info, DIB_RGB_COLORS);
  ReleaseDC(nullptr, dc);
  if (lines == 0) return nullptr;

  bool anyAlpha = false;
  for (size_t i = 3; i < pixels.size(); i += 4) {
    if (pixels[i] != 0) {
      anyAlpha = true;
      break;
    }
  }
  if (!anyAlpha) {
    for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
  }

  auto result = std::make_shared<Gdiplus::Bitmap>(width, height, PixelFormat32bppPARGB);
  Gdiplus::Rect rect(0, 0, width, height);
  Gdiplus::BitmapData data{};
  if (result->LockBits(&rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB,
                       &data) != Gdiplus::Ok)
    return nullptr;
  for (int y = 0; y < height; ++y) {
    std::memcpy((uint8_t*)data.Scan0 + (size_t)y * data.Stride,
                pixels.data() + (size_t)y * width * 4, (size_t)width * 4);
  }
  result->UnlockBits(&data);
  return result;
}

}  // namespace

AppIndex::~AppIndex() { Stop(); }

void AppIndex::Start(HWND notifyWindow) {
  if (worker_.joinable()) return;
  notifyWindow_ = notifyWindow;
  stop_ = false;
  ready_ = false;
  worker_ = std::thread(&AppIndex::Worker, this);
}

void AppIndex::Stop() {
  stop_ = true;
  if (worker_.joinable()) worker_.join();
}

void AppIndex::Worker() {
  std::vector<AppEntry> found;
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  IShellItem* folderItem = nullptr;
  if (SUCCEEDED(SHCreateItemFromParsingName(L"shell:AppsFolder", nullptr,
                                            IID_PPV_ARGS(&folderItem))) &&
      folderItem) {
    IShellFolder* folder = nullptr;
    if (SUCCEEDED(folderItem->BindToHandler(nullptr, BHID_SFObject,
                                            IID_PPV_ARGS(&folder))) &&
        folder) {
      IEnumIDList* enumerator = nullptr;
      if (SUCCEEDED(folder->EnumObjects(
              nullptr, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &enumerator)) &&
          enumerator) {
        LPITEMIDLIST id = nullptr;
        std::unordered_set<std::wstring> seen;
        while (!stop_ && enumerator->Next(1, &id, nullptr) == S_OK) {
          IShellItem* item = nullptr;
          if (SUCCEEDED(
                  SHCreateItemWithParent(nullptr, folder, id, IID_PPV_ARGS(&item))) &&
              item) {
            PWSTR display = nullptr;
            PWSTR parsing = nullptr;
            item->GetDisplayName(SIGDN_NORMALDISPLAY, &display);
            item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &parsing);
            if (display && parsing) {
              std::wstring name = Trim(display);
              std::wstring aumid = parsing;
              const std::wstring key = Lower(name) + L"\x1f" + Lower(aumid);
              if (!name.empty() && !aumid.empty() && seen.insert(key).second) {
                found.push_back(AppEntry{name, aumid, nullptr});
              }
            }
            if (display) CoTaskMemFree(display);
            if (parsing) CoTaskMemFree(parsing);
            item->Release();
          }
          if (id) CoTaskMemFree(id);
        }
        enumerator->Release();
      }
      folder->Release();
    }
    folderItem->Release();
  }
  if (SUCCEEDED(com)) CoUninitialize();

  std::sort(found.begin(), found.end(), [](const AppEntry& a, const AppEntry& b) {
    return Lower(a.name) < Lower(b.name);
  });
  {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_ = std::move(found);
  }
  ready_ = true;
  HWND notify = notifyWindow_.load();
  if (!stop_ && notify) PostMessageW(notify, WM_WB_APPS_READY, 0, 0);
}

size_t AppIndex::Size() {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.size();
}

void AppIndex::EnsureIcon(size_t index) {
  if (index >= entries_.size()) return;
  AppEntry& entry = entries_[index];
  if (entry.icon || entry.aumid.empty()) return;
  const std::wstring parsing = L"shell:AppsFolder\\" + entry.aumid;
  IShellItem* item = nullptr;
  if (FAILED(SHCreateItemFromParsingName(parsing.c_str(), nullptr,
                                         IID_PPV_ARGS(&item))) ||
      !item)
    return;
  IShellItemImageFactory* factory = nullptr;
  if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&factory))) && factory) {
    HBITMAP bitmap = nullptr;
    SIZE size{48, 48};
    if (SUCCEEDED(factory->GetImage(size, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK,
                                    &bitmap)) &&
        bitmap) {
      entry.icon = BitmapFromHBitmap(bitmap);
      DeleteObject(bitmap);
    }
    factory->Release();
  }
  item->Release();
}

int MatchScore(const std::wstring& text, const std::wstring& query) {
  const std::wstring haystack = Lower(text);
  const std::wstring needle = Lower(Trim(query));
  if (needle.empty()) return 0;
  if (haystack == needle) return 0;
  if (haystack.rfind(needle, 0) == 0) return 100 + (int)haystack.size();
  for (size_t pos = haystack.find(needle); pos != std::wstring::npos;
       pos = haystack.find(needle, pos + 1)) {
    if (pos > 0) {
      const wchar_t previous = haystack[pos - 1];
      if (previous == L' ' || previous == L'-' || previous == L'_' ||
          previous == L'.' || previous == L'(' || previous == L'/')
        return 200 + (int)pos + (int)haystack.size();
    }
  }
  const size_t contains = haystack.find(needle);
  if (contains != std::wstring::npos) return 300 + (int)contains;

  // Acronym / subsequence match, e.g. "vsc" -> "Visual Studio Code".
  size_t cursor = 0;
  size_t first = std::wstring::npos;
  size_t last = 0;
  for (wchar_t c : needle) {
    const size_t next = haystack.find(c, cursor);
    if (next == std::wstring::npos) return -1;
    if (first == std::wstring::npos) first = next;
    last = next;
    cursor = next + 1;
  }
  if (first == std::wstring::npos) return -1;
  return 400 + (int)(last - first) + (int)haystack.size();
}

std::vector<size_t> RankNames(const std::vector<std::wstring>& names,
                              const std::wstring& query, size_t limit) {
  struct Match {
    int score;
    size_t index;
  };
  std::vector<Match> matches;
  matches.reserve(names.size());
  for (size_t i = 0; i < names.size(); ++i) {
    const int score = MatchScore(names[i], query);
    if (score >= 0) matches.push_back({score, i});
  }
  std::sort(matches.begin(), matches.end(), [&](const Match& a, const Match& b) {
    if (a.score != b.score) return a.score < b.score;
    return Lower(names[a.index]) < Lower(names[b.index]);
  });
  std::vector<size_t> result;
  for (const Match& match : matches) {
    result.push_back(match.index);
    if (result.size() >= limit) break;
  }
  return result;
}

}  // namespace wb
