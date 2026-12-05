/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2026 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#include "xenia/ui/system_update_installer_wx.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/msgdlg.h>
#include <wx/progdlg.h>
#include <wx/utils.h>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#include "third_party/fmt/include/fmt/format.h"
#include "third_party/mbedtls/include/mbedtls/sha256.h"
#include "xenia/base/cvar.h"
#include "xenia/base/filesystem.h"
#include "xenia/base/logging.h"
#include "xenia/base/string.h"
#include "xenia/config.h"
#include "xenia/ui/http_fetch.h"

DEFINE_bool(
    system_update_offer_install, true,
    "When a game needs a file from the Xbox 360 system update and it isn't "
    "installed, offer to download the update or take it from a file on this "
    "PC. Disabled when you decline; set system_update_path to manage it "
    "manually.",
    "General");

namespace xe {
namespace ui {

namespace {

// Xbox 360 system update 2.0.17559 as a USB update archive. Microsoft no
// longer hosts it; this is an unofficial Internet Archive mirror, so the
// archive is pinned by size and SHA-256 (SHA-1
// 3e3cf2908656adf666ddc771aceefc3496e39195).
constexpr char kSystemUpdateUrl[] =
    "https://archive.org/download/xbox-360-system-update-17559-usb/"
    "SystemUpdate_17559_USB.zip";
constexpr uint64_t kSystemUpdateSize = 115992188;
constexpr char kSystemUpdateSha256[] =
    "38885a3ab6b9854fb4fa31d5ddf21a4fddfd4cfb25e219060cfb0c2fb31f208f";

// The file that tells a system update apart (the first one titles asked for).
constexpr char kMarker[] = "dash.ExtraAVCodecs.xex";
constexpr char kFolderName[] = "$SystemUpdate";

wxString ToWx(const std::filesystem::path& path) {
  return wxString::FromUTF8(xe::path_to_utf8(path));
}

// A host path for an error that ends up in the log.
std::string LogPath(const std::filesystem::path& path) {
  return xe::strip_pii(xe::path_to_utf8(path));
}

std::string Lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return text;
}

// A zip entry name below |prefix|, as a relative path, or empty when it would
// leave the destination.
std::filesystem::path SafeRelativePath(std::string_view name) {
  if (name.empty() || name.front() == '/' || name.find('\\') != name.npos ||
      name.find(':') != name.npos) {
    return {};
  }
  std::filesystem::path relative;
  size_t start = 0;
  while (start < name.size()) {
    size_t end = name.find('/', start);
    if (end == name.npos) {
      end = name.size();
    }
    const std::string_view part = name.substr(start, end - start);
    if (part == "..") {
      return {};
    }
    if (!part.empty() && part != ".") {
      relative /= xe::to_path(part);
    }
    start = end + 1;
  }
  return relative;
}

std::unique_ptr<wxZipInputStream> OpenZip(
    const std::filesystem::path& zip,
    std::unique_ptr<wxFFileInputStream>& file) {
  file = std::make_unique<wxFFileInputStream>(ToWx(zip));
  if (!file->IsOk()) {
    return nullptr;
  }
  auto stream = std::make_unique<wxZipInputStream>(*file);
  return stream->IsOk() ? std::move(stream) : nullptr;
}

// Moves a finished staging folder into place, replacing an older install.
std::filesystem::path Commit(const std::filesystem::path& staging,
                             const std::filesystem::path& install_root,
                             std::string& error) {
  const std::filesystem::path final_folder = install_root / kFolderName;
  std::error_code ec;
  if (!IsSystemUpdateFolder(staging)) {
    error = std::string("the result lacks ") + kMarker;
    std::filesystem::remove_all(staging, ec);
    return {};
  }
  std::filesystem::remove_all(final_folder, ec);
  if (ec) {
    error = "can't replace the old install: " + ec.message();
    std::filesystem::remove_all(staging, ec);
    return {};
  }
  std::filesystem::rename(staging, final_folder, ec);
  if (ec) {
    error = "can't move the install into place: " + ec.message();
    std::filesystem::remove_all(staging, ec);
    return {};
  }
  return final_folder;
}

std::filesystem::path StagingFolder(const std::filesystem::path& install_root,
                                    std::string& error) {
  const std::filesystem::path staging =
      install_root / (std::string(kFolderName) + ".partial");
  std::error_code ec;
  std::filesystem::remove_all(staging, ec);
  std::filesystem::create_directories(staging, ec);
  if (ec) {
    error = "can't create " + LogPath(staging) + ": " + ec.message();
    return {};
  }
  return staging;
}

// The download, check and extract steps run on a worker thread while the UI
// thread shows their progress.
enum class Stage { kDownloading, kVerifying, kExtracting, kCopying };

struct Job {
  std::atomic<Stage> stage{Stage::kDownloading};
  std::atomic<uint64_t> done{0};
  std::atomic<uint64_t> total{0};
  std::atomic<bool> cancel{false};
  std::atomic<bool> finished{false};
  // Written by the worker before |finished|.
  std::filesystem::path result;
  std::string error;
  // Which message to show for a failure (the error is only logged).
  enum class Failure { kInstall, kDownload, kIntegrity };
  Failure failure = Failure::kInstall;

  SystemUpdateProgress Progress(Stage new_stage) {
    stage = new_stage;
    done = 0;
    total = 0;
    return [this](uint64_t d, uint64_t t) {
      done = d;
      total = t;
    };
  }
};

wxString StageMessage(const Job& job) {
  switch (job.stage.load()) {
    case Stage::kDownloading: {
      const double mb = 1024.0 * 1024.0;
      const uint64_t total = job.total ? job.total.load() : kSystemUpdateSize;
      return wxString::Format(
          _("Downloading the system update from the Internet Archive... "
            "%.1f of %.1f MB"),
          job.done / mb, total / mb);
    }
    case Stage::kVerifying:
      return _("Checking the download...");
    case Stage::kExtracting:
      return _("Extracting the system update...");
    case Stage::kCopying:
      return _("Copying the system update...");
  }
  return wxString();
}

// Runs |work| on a worker thread behind a progress dialog. Returns the
// installed folder, or empty (after showing the job's failure message unless
// the user cancelled).
std::filesystem::path RunWithProgress(wxWindow* parent,
                                      const std::function<void(Job&)>& work) {
  Job job;
  constexpr int kRange = 1000;
  wxProgressDialog dialog(_("Xbox 360 System Update"), StageMessage(job),
                          kRange, parent,
                          wxPD_APP_MODAL | wxPD_CAN_ABORT | wxPD_ELAPSED_TIME);
  std::thread worker([&job, &work]() {
    work(job);
    job.finished = true;
  });
  while (!job.finished) {
    const uint64_t total = job.total;
    const int value =
        total ? int(std::min<uint64_t>(job.done * kRange / total, kRange - 1))
              : 0;
    if (!dialog.Update(value, StageMessage(job))) {
      job.cancel = true;
    }
    wxMilliSleep(50);
  }
  worker.join();
  dialog.Hide();
  if (job.result.empty()) {
    if (job.cancel) {
      XELOGW("System update: install cancelled");
    } else {
      XELOGE("System update: install failed: {}", job.error);
      wxString message;
      switch (job.failure) {
        case Job::Failure::kDownload:
          message = _(
              "Download failed. Check your internet connection and try "
              "again.");
          break;
        case Job::Failure::kIntegrity:
          message =
              _("The downloaded file failed integrity verification and was "
                "discarded.");
          break;
        case Job::Failure::kInstall:
          message =
              _("Couldn't install the system update. Check xenia.log for "
                "details.");
          break;
      }
      wxMessageBox(message, _("Xbox 360 System Update"), wxOK | wxICON_ERROR,
                   parent);
    }
  }
  return job.result;
}

void InstallFromZip(Job& job, const std::filesystem::path& zip,
                    const std::filesystem::path& install_root) {
  job.failure = Job::Failure::kInstall;
  job.result = ExtractSystemUpdateZip(zip, install_root,
                                      job.Progress(Stage::kExtracting),
                                      &job.cancel, job.error);
}

void DownloadAndInstall(Job& job, const std::filesystem::path& install_root) {
  std::error_code ec;
  std::filesystem::create_directories(install_root, ec);
  const std::filesystem::path zip =
      install_root / "SystemUpdate_17559_USB.zip.part";
  XELOGI("System update: downloading {}", kSystemUpdateUrl);
  if (!HttpDownloadToFile(kSystemUpdateUrl, zip, job.error,
                          job.Progress(Stage::kDownloading), &job.cancel)) {
    job.failure = Job::Failure::kDownload;
    return;
  }
  if (!VerifySystemUpdateZip(zip, job.Progress(Stage::kVerifying), &job.cancel,
                             job.error)) {
    std::filesystem::remove(zip, ec);
    job.failure = Job::Failure::kIntegrity;
    return;
  }
  InstallFromZip(job, zip, install_root);
  std::filesystem::remove(zip, ec);
}

// Persists the user's "no" so the prompt doesn't reappear after a restart.
void RememberDecline() {
  OVERRIDE_PERSIST_bool(system_update_offer_install, false);
  config::SaveConfig();
}

}  // namespace

bool SystemUpdateInstallOffered() {
  return cvars::system_update_offer_install;
}

bool IsSystemUpdateFolder(const std::filesystem::path& folder) {
  std::error_code ec;
  return !folder.empty() &&
         std::filesystem::is_regular_file(folder / kMarker, ec);
}

std::filesystem::path FindSystemUpdateFolder(
    const std::filesystem::path& folder) {
  if (IsSystemUpdateFolder(folder / kFolderName)) {
    return folder / kFolderName;
  }
  if (IsSystemUpdateFolder(folder)) {
    return folder;
  }
  return {};
}

bool ZipHasSystemUpdate(const std::filesystem::path& zip, std::string* prefix,
                        std::string& error) {
  std::unique_ptr<wxFFileInputStream> file;
  auto stream = OpenZip(zip, file);
  if (!stream) {
    error = "not a readable ZIP archive";
    return false;
  }
  const std::string marker = Lower(kMarker);
  for (std::unique_ptr<wxZipEntry> entry(stream->GetNextEntry()); entry;
       entry.reset(stream->GetNextEntry())) {
    if (entry->IsDir()) {
      continue;
    }
    const std::string name(entry->GetInternalName().utf8_str().data());
    const size_t slash = name.rfind('/');
    const std::string base =
        slash == name.npos ? name : name.substr(slash + 1);
    if (base == kMarker || Lower(base) == marker) {
      if (prefix) {
        *prefix = slash == name.npos ? std::string() : name.substr(0, slash + 1);
      }
      return true;
    }
  }
  error = std::string("the archive doesn't contain ") + kMarker;
  return false;
}

bool VerifySystemUpdateZip(const std::filesystem::path& zip,
                           const SystemUpdateProgress& progress,
                           const std::atomic<bool>* cancel,
                           std::string& error) {
  std::error_code ec;
  const uint64_t size = std::filesystem::file_size(zip, ec);
  if (ec || size != kSystemUpdateSize) {
    error = fmt::format("size {} instead of {}", ec ? 0 : size,
                        kSystemUpdateSize);
    return false;
  }
  std::ifstream file(zip, std::ios::binary);
  if (!file) {
    error = "can't open the archive";
    return false;
  }
  mbedtls_sha256_context context;
  mbedtls_sha256_init(&context);
  mbedtls_sha256_starts(&context, 0);
  std::vector<char> buffer(1024 * 1024);
  uint64_t done = 0;
  while (file) {
    if (cancel && cancel->load()) {
      mbedtls_sha256_free(&context);
      error = "cancelled";
      return false;
    }
    file.read(buffer.data(), std::streamsize(buffer.size()));
    const size_t read = size_t(file.gcount());
    mbedtls_sha256_update(
        &context, reinterpret_cast<const unsigned char*>(buffer.data()), read);
    done += read;
    if (progress) {
      progress(done, size);
    }
  }
  uint8_t digest[32];
  mbedtls_sha256_finish(&context, digest);
  mbedtls_sha256_free(&context);
  std::string hex;
  for (uint8_t byte : digest) {
    hex += fmt::format("{:02x}", byte);
  }
  if (hex != kSystemUpdateSha256) {
    error = "SHA-256 " + hex + " doesn't match";
    return false;
  }
  return true;
}

std::filesystem::path ExtractSystemUpdateZip(
    const std::filesystem::path& zip, const std::filesystem::path& install_root,
    const SystemUpdateProgress& progress, const std::atomic<bool>* cancel,
    std::string& error) {
  std::string prefix;
  if (!ZipHasSystemUpdate(zip, &prefix, error)) {
    return {};
  }

  // First pass: the size to extract, for the progress.
  uint64_t total = 0;
  {
    std::unique_ptr<wxFFileInputStream> file;
    auto stream = OpenZip(zip, file);
    if (!stream) {
      error = "not a readable ZIP archive";
      return {};
    }
    for (std::unique_ptr<wxZipEntry> entry(stream->GetNextEntry()); entry;
         entry.reset(stream->GetNextEntry())) {
      const std::string name(entry->GetInternalName().utf8_str().data());
      if (!entry->IsDir() && name.compare(0, prefix.size(), prefix) == 0) {
        total += uint64_t(std::max<wxFileOffset>(entry->GetSize(), 0));
      }
    }
  }

  const std::filesystem::path staging = StagingFolder(install_root, error);
  if (staging.empty()) {
    return {};
  }
  std::error_code ec;
  auto fail = [&](std::string why) {
    error = std::move(why);
    std::filesystem::remove_all(staging, ec);
    return std::filesystem::path();
  };

  std::unique_ptr<wxFFileInputStream> file;
  auto stream = OpenZip(zip, file);
  if (!stream) {
    return fail("not a readable ZIP archive");
  }
  std::vector<char> buffer(1024 * 1024);
  uint64_t done = 0;
  size_t files = 0;
  for (std::unique_ptr<wxZipEntry> entry(stream->GetNextEntry()); entry;
       entry.reset(stream->GetNextEntry())) {
    const std::string name(entry->GetInternalName().utf8_str().data());
    if (name.compare(0, prefix.size(), prefix) != 0) {
      continue;
    }
    const std::filesystem::path relative =
        SafeRelativePath(std::string_view(name).substr(prefix.size()));
    if (relative.empty()) {
      if (name.size() == prefix.size()) {
        continue;  // the folder itself
      }
      return fail("unsafe entry name " + name);
    }
    const std::filesystem::path out = staging / relative;
    if (entry->IsDir()) {
      std::filesystem::create_directories(out, ec);
      continue;
    }
    std::filesystem::create_directories(out.parent_path(), ec);
    std::ofstream output(out, std::ios::binary | std::ios::trunc);
    if (!output) {
      return fail("can't create " + LogPath(out));
    }
    while (!stream->Eof()) {
      if (cancel && cancel->load()) {
        return fail("cancelled");
      }
      stream->Read(buffer.data(), buffer.size());
      const size_t read = stream->LastRead();
      if (!read) {
        break;
      }
      output.write(buffer.data(), std::streamsize(read));
      done += read;
      if (progress) {
        progress(done, total);
      }
    }
    if (stream->GetLastError() != wxSTREAM_NO_ERROR &&
        stream->GetLastError() != wxSTREAM_EOF) {
      return fail("can't read " + name + " (corrupt archive?)");
    }
    output.close();
    if (!output) {
      return fail("can't write " + LogPath(out));
    }
    ++files;
  }
  XELOGI("System update: extracted {} files ({} bytes)", files, done);
  return Commit(staging, install_root, error);
}

std::filesystem::path CopySystemUpdateFolder(
    const std::filesystem::path& folder,
    const std::filesystem::path& install_root,
    const SystemUpdateProgress& progress, const std::atomic<bool>* cancel,
    std::string& error) {
  const std::filesystem::path source = FindSystemUpdateFolder(folder);
  if (source.empty()) {
    error = std::string("the folder doesn't contain ") + kMarker;
    return {};
  }
  std::error_code ec;
  // Already the installed copy.
  if (std::filesystem::equivalent(source, install_root / kFolderName, ec)) {
    return install_root / kFolderName;
  }

  std::vector<std::filesystem::path> files;
  uint64_t total = 0;
  for (auto it = std::filesystem::recursive_directory_iterator(source, ec);
       !ec && it != std::filesystem::recursive_directory_iterator();
       it.increment(ec)) {
    if (it->is_regular_file(ec)) {
      files.push_back(it->path());
      total += it->file_size(ec);
    }
  }
  if (ec) {
    error = "can't read the folder: " + ec.message();
    return {};
  }

  const std::filesystem::path staging = StagingFolder(install_root, error);
  if (staging.empty()) {
    return {};
  }
  uint64_t done = 0;
  for (const auto& path : files) {
    if (cancel && cancel->load()) {
      error = "cancelled";
      std::filesystem::remove_all(staging, ec);
      return {};
    }
    const std::filesystem::path out =
        staging / std::filesystem::relative(path, source, ec);
    std::filesystem::create_directories(out.parent_path(), ec);
    std::filesystem::copy_file(path, out, ec);
    if (ec) {
      error = "can't copy " + LogPath(path) + ": " + ec.message();
      std::filesystem::remove_all(staging, ec);
      return {};
    }
    done += std::filesystem::file_size(path, ec);
    if (progress) {
      progress(done, total);
    }
  }
  XELOGI("System update: copied {} files ({} bytes)", files.size(), done);
  return Commit(staging, install_root, error);
}

std::filesystem::path PromptAndInstallSystemUpdate(
    wxWindow* parent, const std::filesystem::path& install_root,
    std::string_view missing_name) {
  if (!cvars::system_update_offer_install) {
    return {};
  }
  const wxString caption = _("Xbox 360 System Update");
  for (;;) {
    wxMessageDialog prompt(
        parent,
        wxString::Format(
            _("This game needs %s, a file from the Xbox 360 system update, "
              "which isn't installed. Without it the game may crash.\n\n"
              "Kixenia can download the system update 2.0.17559 (~116 MB) "
              "from the Internet Archive. It's an unofficial mirror, since "
              "Microsoft no longer hosts the update; the download is checked "
              "against its known SHA-256 before use.\n\nYou can also choose "
              "SystemUpdate_17559_USB.zip or an extracted $SystemUpdate "
              "folder already on this PC.\n\nIf you choose Not now, Kixenia "
              "won't ask again (system_update_path can still be set in the "
              "settings)."),
            wxString::FromUTF8(missing_name.data(), missing_name.size())),
        caption, wxYES_NO | wxCANCEL | wxHELP | wxICON_QUESTION);
    // wxWidgets treats `&` as a mnemonic.
    prompt.SetYesNoCancelLabels(_("Download"), _("Choose ZIP file..."),
                                _("Not now"));
    prompt.SetHelpLabel(_("Choose folder..."));
    const int answer = prompt.ShowModal();

    std::filesystem::path installed;
    if (answer == wxID_YES) {
      XELOGI("System update: user chose to download it");
      installed = RunWithProgress(
          parent, [&install_root](Job& job) {
            DownloadAndInstall(job, install_root);
          });
    } else if (answer == wxID_NO) {
      wxFileDialog picker(parent, _("Choose the system update ZIP file"),
                          wxEmptyString, "SystemUpdate_17559_USB.zip",
                          _("ZIP archives (*.zip)|*.zip;*.ZIP"),
                          wxFD_OPEN | wxFD_FILE_MUST_EXIST);
      if (picker.ShowModal() != wxID_OK) {
        continue;
      }
      const std::filesystem::path zip =
          xe::to_path(picker.GetPath().utf8_string());
      std::string error;
      if (!ZipHasSystemUpdate(zip, nullptr, error)) {
        XELOGW("System update: {} rejected: {}",
               xe::strip_pii(xe::path_to_utf8(zip)), error);
        wxMessageBox(
            wxString::Format(_("The selected file isn't the Xbox 360 system "
                               "update: it doesn't contain %s."),
                             kMarker),
            caption, wxOK | wxICON_ERROR, parent);
        continue;
      }
      XELOGI("System update: installing from {}",
             xe::strip_pii(xe::path_to_utf8(zip)));
      installed = RunWithProgress(parent, [&zip, &install_root](Job& job) {
        InstallFromZip(job, zip, install_root);
      });
    } else if (answer == wxID_HELP) {
      wxDirDialog picker(parent, _("Choose the extracted $SystemUpdate folder"),
                         wxEmptyString, wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
      if (picker.ShowModal() != wxID_OK) {
        continue;
      }
      const std::filesystem::path folder =
          xe::to_path(picker.GetPath().utf8_string());
      if (FindSystemUpdateFolder(folder).empty()) {
        XELOGW("System update: {} has no {}",
               xe::strip_pii(xe::path_to_utf8(folder)), kMarker);
        wxMessageBox(
            wxString::Format(_("The selected folder isn't an extracted Xbox "
                               "360 system update: it doesn't contain %s."),
                             kMarker),
            caption, wxOK | wxICON_ERROR, parent);
        continue;
      }
      XELOGI("System update: copying {}",
             xe::strip_pii(xe::path_to_utf8(folder)));
      installed = RunWithProgress(parent, [&folder, &install_root](Job& job) {
        job.failure = Job::Failure::kInstall;
        job.result = CopySystemUpdateFolder(folder, install_root,
                                            job.Progress(Stage::kCopying),
                                            &job.cancel, job.error);
      });
    } else {
      XELOGW("User declined the system update install");
      RememberDecline();
      return {};
    }

    if (!installed.empty()) {
      XELOGI("System update installed to {}",
             xe::strip_pii(xe::path_to_utf8(installed)));
      return installed;
    }
    // Failed or cancelled: back to the choices.
  }
}

}  // namespace ui
}  // namespace xe
