#pragma once
#include <windows.h>
#include <filesystem>

namespace file_io {
enum class TransferStatus { Complete, Short, Failed };

// These operations use the current file position and preserve the Win32 error on failure.
inline TransferStatus ReadExact(HANDLE file, void* buffer, DWORD bytes) noexcept {
    DWORD transferred = 0;
    if (!ReadFile(file, buffer, bytes, &transferred, nullptr)) return TransferStatus::Failed;
    return transferred == bytes ? TransferStatus::Complete : TransferStatus::Short;
}

inline TransferStatus WriteExact(HANDLE file, const void* buffer, DWORD bytes) noexcept {
    DWORD transferred = 0;
    if (!WriteFile(file, buffer, bytes, &transferred, nullptr)) return TransferStatus::Failed;
    return transferred == bytes ? TransferStatus::Complete : TransferStatus::Short;
}

// Callers validate and close their staging files before committing.
// The final move refuses collisions even if the destination appears after validation.
inline BOOL PublishNew(const std::filesystem::path& staged, const std::filesystem::path& destination) noexcept {
    return MoveFileExW(staged.c_str(), destination.c_str(), MOVEFILE_WRITE_THROUGH);
}

inline BOOL ReplaceOwned(const std::filesystem::path& staged, const std::filesystem::path& destination) noexcept {
    return MoveFileExW(staged.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
}
