#define NOMINMAX
#include "OverwriteRecovery.h"
#include "BackupManager.h"
#include "ExtendedXmp.h"
#include "FileIo.h"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <objbase.h>
#ifdef KUNI_ENABLE_TESTS
#include "TestSupport.h"
#endif

namespace overwrite {
namespace {
using namespace winrt::Windows::Data::Json;
constexpr DWORD MaxRecordBytes = 512 * 1024;
constexpr size_t MaxRecords = 16384;

bool StartsWith(const std::wstring& value, const wchar_t* prefix) {
    return _wcsnicmp(value.c_str(), prefix, wcslen(prefix)) == 0;
}

std::wstring PathKey(const fs::path& path) {
    auto value = fs::absolute(path).lexically_normal().wstring();
    if (StartsWith(value, L"\\\\?\\UNC\\")) value = L"\\\\" + value.substr(8);
    else if (StartsWith(value, L"\\\\?\\")) value = value.substr(4);
    return value;
}

bool SamePath(const fs::path& a, const fs::path& b) {
    if (a.empty() || b.empty()) return false;
    return CompareStringOrdinal(PathKey(a).c_str(), -1, PathKey(b).c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool ValidId(const std::wstring& id) {
    GUID parsed{};
    if (id.size() != 38 || FAILED(CLSIDFromString(id.c_str(), &parsed))) return false;
    wchar_t canonical[40]{};
    return StringFromGUID2(parsed, canonical, ARRAYSIZE(canonical)) && _wcsicmp(id.c_str(), canonical) == 0;
}

bool Fingerprint(const std::wstring& value) {
    return value.size() == 32 && value.find_first_not_of(L"0123456789abcdefABCDEF") == value.npos;
}

fs::path JournalDirectory(const fs::path& ledger) {
    return fs::absolute(BackupStorageFolder(ledger).parent_path()) / L"Data" / L"journal";
}

bool PlainDirectory(const fs::path& path, bool create) {
    auto flags = GetFileAttributesW(path.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES) {
        const auto error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) winrt::throw_last_error();
        if (!create) return false;
        if (!CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            winrt::throw_last_error();
        flags = GetFileAttributesW(path.c_str());
    }
    if (flags == INVALID_FILE_ATTRIBUTES || !(flags & FILE_ATTRIBUTE_DIRECTORY) ||
        (flags & FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("上書き中断記録の保存先を確認できません。");
    return true;
}

bool JournalDirectoryReady(const fs::path& ledger, bool create) {
    const auto dir = JournalDirectory(ledger);
    return PlainDirectory(dir.parent_path(), create) && PlainDirectory(dir, create);
}

bool Ordinary(const fs::path& path) {
    return path.is_absolute() && !path.filename().empty() &&
        path.filename().wstring().find_first_of(L":*?<>|") == std::wstring::npos;
}

bool ValidRecord(const fs::path& ledger, const Record& record) {
    if (!ValidId(record.id) || !SamePath(record.journal, JournalPath(ledger, record.id)) ||
        !Ordinary(record.source) || !Ordinary(record.stage) || !Ordinary(record.recovery) ||
        !SamePath(record.source.parent_path(), record.stage.parent_path()) ||
        !SamePath(record.source.parent_path(), record.recovery.parent_path()) ||
        SamePath(record.source, record.stage) || SamePath(record.source, record.recovery) ||
        SamePath(record.stage, record.recovery) || IsWorkFile(record.source) ||
        !StartsWith(record.recovery.filename().wstring(), (L".Kuni-recovery-" + record.id).c_str()) ||
        !(StartsWith(record.stage.filename().wstring(), L".Kuni-stage-") ||
            StartsWith(record.stage.filename().wstring(), L".Kuni-batch-")) ||
        !Fingerprint(record.before) || !Fingerprint(record.after) ||
        (record.origin != L"single" && record.origin != L"batch" && record.origin != L"recording") ||
        record.originalIdentity.empty() || record.stagedIdentity.empty())
        return false;
    return record.backup.empty() ? record.backupFingerprint.empty() :
        Ordinary(record.backup) && StartsWith(record.backup.filename().wstring(), L"AB_") &&
        SamePath(record.backup.parent_path(), BackupStorageFolder(ledger)) &&
        (record.backupFingerprint.empty() || Fingerprint(record.backupFingerprint));
}

Record ReadRecord(const fs::path& ledger, const fs::path& path) {
    winrt::file_handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) winrt::throw_last_error();
    FileIdentity(file.get(), true);
    LARGE_INTEGER size{};
    winrt::check_bool(GetFileSizeEx(file.get(), &size));
    if (size.QuadPart <= 0 || size.QuadPart > MaxRecordBytes)
        throw std::runtime_error("上書き中断記録の容量が不正です。");
    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    if (file_io::ReadExact(file.get(), bytes.data(), DWORD(bytes.size())) != file_io::TransferStatus::Complete)
        throw std::runtime_error("上書き中断記録を読み取れません。");
    auto json = JsonObject::Parse(winrt::to_hstring(bytes));
    if (json.GetNamedNumber(L"version") != 1) throw std::runtime_error("上書き中断記録の形式が不明です。");
    auto get = [&](const wchar_t* key) { return std::wstring(json.GetNamedString(key)); };
    Record record;
    record.journal = path;
    record.id = get(L"id");
    record.origin = get(L"origin");
    record.source = get(L"source");
    record.stage = get(L"stage");
    record.recovery = get(L"recovery");
    record.backup = get(L"backup");
    record.before = get(L"before");
    record.after = get(L"after");
    record.backupFingerprint = get(L"backupFingerprint");
    record.originalIdentity = get(L"originalIdentity");
    record.stagedIdentity = get(L"stagedIdentity");
    record.installed = json.GetNamedBoolean(L"installed");
    record.reviewed = json.GetNamedBoolean(L"reviewed");
    if (!ValidRecord(ledger, record)) throw std::runtime_error("上書き中断記録の関連パスが不正です。");
    return record;
}

std::wstring Guid() {
    GUID id{};
    winrt::check_hresult(CoCreateGuid(&id));
    wchar_t text[40]{};
    StringFromGUID2(id, text, ARRAYSIZE(text));
    return text;
}

std::wstring Probe(const fs::path& path, const std::wstring& before, const std::wstring& after,
    const std::wstring& original, const std::wstring& staged) {
    if (path.empty()) return L"記録なし";
    try {
        if (!PlainDirectory(path.parent_path(), false)) return L"保存先を確認できません";
        winrt::file_handle held(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (!held) return GetLastError() == ERROR_FILE_NOT_FOUND ? L"ファイルなし" : L"読み取りできません";
        const auto identity = FileIdentity(held.get());
        if (before.empty() && after.empty()) return L"照合用の指紋なし";
        const auto fingerprint = MetadataFingerprint(path.wstring());
        if (!before.empty() && fingerprint == before && (original.empty() || identity == original))
            return L"原本側の記録と一致";
        if (!after.empty() && fingerprint == after && (staged.empty() || identity == staged))
            return L"編集後の記録と一致";
        if (fingerprint == before || fingerprint == after)
            return L"内容は一致しますが、記録と同じファイルか確認できません";
        return L"内容が記録と異なります";
    } catch (...) { return L"照合できません"; }
}
}

bool IsWorkFile(const fs::path& path) {
    const auto name = path.filename().wstring();
    return StartsWith(name, L".Kuni-stage-") || StartsWith(name, L".Kuni-batch-") ||
        StartsWith(name, L".Kuni-recovery-") || StartsWith(name, L".Kuni-save-lock-");
}

std::wstring FileIdentity(HANDLE file, bool singleLink) {
    BY_HANDLE_FILE_INFORMATION info{};
    winrt::check_bool(GetFileInformationByHandle(file, &info));
    if ((info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        (singleLink && info.nNumberOfLinks != 1) || !(info.nFileIndexHigh || info.nFileIndexLow))
        throw std::runtime_error("通常のファイルとして識別できません。");
    return std::to_wstring(info.dwVolumeSerialNumber) + L":" +
        std::to_wstring(info.nFileIndexHigh) + L":" + std::to_wstring(info.nFileIndexLow);
}

winrt::file_handle LockImage(const fs::path& source) {
    if (!PlainDirectory(source.parent_path(), false))
        throw std::runtime_error("原画像のフォルダーを確認できません。");
    auto name = source.filename().wstring();
    // An existing short-name alias must share the same lock as the long name.
    std::vector<wchar_t> longPath(32768);
    const auto length = GetLongPathNameW(source.c_str(), longPath.data(), DWORD(longPath.size()));
    if (length && length < longPath.size()) name = fs::path(longPath.data()).filename().wstring();
    if (!name.empty()) CharLowerBuffW(name.data(), static_cast<DWORD>(name.size()));
    auto key = winrt::to_hstring(XmpMd5(winrt::to_string(name)));
    auto path = source.parent_path() / (L".Kuni-save-lock-" + std::wstring(key) + L".lock");
    winrt::file_handle lock(CreateFileW(path.c_str(), GENERIC_READ | DELETE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!lock) throw std::runtime_error("原画像の保存用ロックを取得できません。使用中か保存先を確認してください。");
    return lock;
}

fs::path JournalPath(const fs::path& ledger, const std::wstring& id) {
    return JournalDirectory(ledger) / (id + L".json");
}

std::vector<Record> ReadRecords(const fs::path& ledger) {
    std::vector<Record> records;
    if (!JournalDirectoryReady(ledger, false)) return records;
    for (const auto& entry : fs::directory_iterator(JournalDirectory(ledger))) {
        if (entry.path().extension() != L".json") continue;
        if (records.size() >= MaxRecords) throw std::runtime_error("上書き中断記録が確認可能な件数を超えています。");
        try { records.push_back(ReadRecord(ledger, entry.path())); }
        catch (...) {
            Record invalid;
            invalid.journal = entry.path();
            invalid.invalid = true;
            records.push_back(std::move(invalid));
        }
    }
    return records;
}

void SaveRecord(const fs::path& ledger, const Record& record, bool create) {
    if (!ValidRecord(ledger, record)) throw std::runtime_error("上書き中断記録の関連パスが不正です。");
    JournalDirectoryReady(ledger, true);
    JsonObject json;
    auto put = [&](const wchar_t* key, const std::wstring& value) { json.Insert(key, JsonValue::CreateStringValue(value)); };
    json.Insert(L"version", JsonValue::CreateNumberValue(1));
    put(L"id", record.id);
    put(L"origin", record.origin);
    put(L"source", record.source.wstring());
    put(L"stage", record.stage.wstring());
    put(L"recovery", record.recovery.wstring());
    put(L"backup", record.backup.wstring());
    put(L"before", record.before);
    put(L"after", record.after);
    put(L"backupFingerprint", record.backupFingerprint);
    put(L"originalIdentity", record.originalIdentity);
    put(L"stagedIdentity", record.stagedIdentity);
    json.Insert(L"installed", JsonValue::CreateBooleanValue(record.installed));
    json.Insert(L"reviewed", JsonValue::CreateBooleanValue(record.reviewed));
    const auto bytes = winrt::to_string(json.Stringify());
    if (bytes.size() > MaxRecordBytes) throw std::runtime_error("上書き中断記録の容量が上限を超えています。");
    const auto temporary = fs::path(record.journal.wstring() + Guid() + L".tmp");
    winrt::file_handle file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) winrt::throw_last_error();
    try {
        if (file_io::WriteExact(file.get(), bytes.data(), DWORD(bytes.size())) != file_io::TransferStatus::Complete)
            throw std::runtime_error("上書き中断記録を書き込めません。");
        winrt::check_bool(FlushFileBuffers(file.get()));
        file.close();
        if (!create) ReadRecord(ledger, record.journal);
        winrt::check_bool(create ? file_io::PublishNew(temporary, record.journal) :
            file_io::ReplaceOwned(temporary, record.journal));
    } catch (...) {
        file.close();
        DeleteFileW(temporary.c_str());
        throw;
    }
}

void RemoveCompletedRecord(const fs::path& journal) { winrt::check_bool(DeleteFileW(journal.c_str())); }

void MarkReviewed(const fs::path& ledger, const Record& record) {
    auto lock = LockImage(record.source);
    auto current = ReadRecord(ledger, record.journal);
    if (current.id != record.id || !SamePath(current.source, record.source))
        throw std::runtime_error("中断記録が変わりました。再確認してください。");
    current.reviewed = true;
    SaveRecord(ledger, current, false);
}

bool ProtectsBackup(const std::vector<Record>& records, const fs::path& path) {
    for (const auto& record : records)
        if (record.invalid || (!record.reviewed && SamePath(record.backup, path))) return true;
    return false;
}

void RequireNoPending(const std::vector<Record>& records, const fs::path& source, const std::wstring& identity) {
    for (const auto& record : records) {
        if (record.invalid)
            throw Interrupted("読み取れない上書き中断記録があります。［上書き中断の確認］を開いてください。");
        if (!record.reviewed && (SamePath(record.source, source) ||
            (!identity.empty() && (identity == record.originalIdentity || identity == record.stagedIdentity))))
            throw Interrupted("未確認の上書き中断記録があります。［上書き中断の確認］を開いてください。");
    }
}

std::wstring Describe(const Record& record) {
    if (record.invalid) return L"記録を読み取れません。画像と記録は保持されています。\r\n" + record.journal.wstring();
    std::wstring text = record.reviewed ? L"確認済み\r\n" : L"未確認\r\n";
    text += record.origin == L"recording" ? L"人物記録\r\n" :
        record.origin == L"batch" ? L"一括編集\r\n" : L"単体編集\r\n";
    auto item = [&](const wchar_t* label, const fs::path& path, const std::wstring& status) {
        text += std::wstring(label) + L"  " + status + L"\r\n" + path.wstring() + L"\r\n\r\n";
    };
    item(L"元の名前", record.source, Probe(record.source, record.before, record.after, record.originalIdentity, record.stagedIdentity));
    item(L"退避原本", record.recovery, Probe(record.recovery, record.before, {}, record.originalIdentity, {}));
    item(L"作業ファイル", record.stage, Probe(record.stage, {}, record.after, {}, record.stagedIdentity));
    item(L"AB（タグ付き）", record.backup, Probe(record.backup, record.backupFingerprint, {}, {}, {}));
    item(L"中断記録", record.journal, {});
    return text;
}

#ifdef KUNI_ENABLE_TESTS
#include "Tests/OverwriteRecoveryTests.inl"
#endif
}
