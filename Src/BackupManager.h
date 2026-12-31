#pragma once
#include "MetadataWriter.h"
#include <filesystem>
#include <stdexcept>
#include <vector>
struct BackupEntry { std::wstring path, source, fingerprint; unsigned long long created=0; std::wstring sourceFingerprint; };
struct BackupCandidate { std::wstring path, sourceKey,source; unsigned long long bytes=0; FILETIME modified{}; bool managed=false; };
std::vector<BackupEntry> ReadBackupLedger(const std::filesystem::path& ledger);
void WriteBackupLedger(const std::filesystem::path& ledger,const std::vector<BackupEntry>& entries);
std::vector<BackupCandidate> FindBackups(const std::wstring& folder,const std::filesystem::path& ledger);
bool RecycleBackup(const std::wstring& path, std::wstring* error = nullptr,
    const std::filesystem::path& ledger = {});
enum class OverwriteOrigin { Single, Batch, Recording };
std::wstring SaveMetadataOverwrite(const std::wstring& source,const std::wstring& fingerprint,
    const MetadataEdit& edit,bool backup,int limit,const std::filesystem::path& ledger,
    const std::wstring& prepared = L"", const std::wstring& preparedFingerprint = L"", bool deferPrune = false,
    bool* preservePrepared = nullptr, OverwriteOrigin origin = OverwriteOrigin::Single);
std::wstring PruneBackups(const std::wstring& folder,int limit,const std::filesystem::path& ledger,const std::vector<std::wstring>& protectedPaths = {});

#include <mutex>
class DiskThumbnailCache;
struct BackupCachePending : std::runtime_error {
    BackupCachePending():std::runtime_error("ディスクキャッシュの共有容量を集計中です。集計後に再試行してください。"){}
};
std::recursive_mutex& BackupStorageMutex();
void CheckBackupInventory(const std::filesystem::path& ledger);
std::filesystem::path BackupStorageFolder(const std::filesystem::path& ledger);
uint64_t BackupStorageUsage(const std::filesystem::path& ledger);
void ConfigureBackupStorage(const std::filesystem::path& ledger,DiskThumbnailCache* disk);
bool TrimBackupStorage(const std::filesystem::path& ledger,uint64_t limit,const std::wstring& protect=L"");

std::wstring MigrateBackups(const std::filesystem::path& ledger);
