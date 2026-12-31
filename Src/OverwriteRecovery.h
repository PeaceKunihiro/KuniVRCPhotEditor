#pragma once
#include <windows.h>
#include <winrt/base.h>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <stdexcept>
#include <vector>

namespace overwrite {
namespace fs = std::filesystem;
struct Interrupted : std::runtime_error { using std::runtime_error::runtime_error; };

inline constexpr UINT NotifyMessage = WM_APP + 44;

struct Record {
    fs::path journal, source, stage, recovery, backup;
    std::wstring id, origin, before, after, backupFingerprint, originalIdentity, stagedIdentity;
    bool installed = false, reviewed = false;
    bool invalid = false;
};

std::vector<Record> ReadRecords(const fs::path& ledger);
void SaveRecord(const fs::path& ledger, const Record& record, bool create);
void RemoveCompletedRecord(const fs::path& journal);
void MarkReviewed(const fs::path& ledger, const Record& record);
bool ProtectsBackup(const std::vector<Record>& records, const fs::path& path);
void RequireNoPending(const std::vector<Record>& records, const fs::path& source,
    const std::wstring& identity = {});
fs::path JournalPath(const fs::path& ledger, const std::wstring& id);
std::wstring FileIdentity(HANDLE file, bool singleLink = false);
winrt::file_handle LockImage(const fs::path& source);
bool IsWorkFile(const fs::path& path);
std::wstring Describe(const Record& record);

void ShowDialog(HWND owner);
void NotifyAtStartup(HWND owner);
#ifdef KUNI_ENABLE_TESTS
void InterruptForTest(int point);
void RunTests(const fs::path& directory, std::ostream& report);
int RunInterruptWorker(const fs::path& path, int point);
#endif
}
