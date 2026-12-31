#include "ViewerRuntime.h"
#include "OverwriteRecovery.h"

namespace overwrite {
namespace {
enum { Records = 1700, DetailsBox, OpenFolderButton, OpenBackup, CopyPaths, Refresh, Confirm };

struct DialogState {
    fs::path ledger;
    std::vector<Record> records;
};

fs::path CurrentLedger() { return AppDirectory() / L"Data" / L"backups.json"; }

const Record* Selected(HWND dialog, const DialogState& state) {
    const auto selected = SendDlgItemMessageW(dialog, Records, LB_GETCURSEL, 0, 0);
    return selected >= 0 && size_t(selected) < state.records.size() ? &state.records[size_t(selected)] : nullptr;
}

void UpdateDetails(HWND dialog, const DialogState& state) {
    const auto* selected = Selected(dialog, state);
    SetDlgItemTextW(dialog, DetailsBox, selected ? Describe(*selected).c_str() : L"上書き中断の記録はありません。");
    EnableWindow(GetDlgItem(dialog, Confirm), selected && !selected->invalid && !selected->reviewed);
    EnableWindow(GetDlgItem(dialog, OpenFolderButton), selected != nullptr);
    EnableWindow(GetDlgItem(dialog, OpenBackup), selected && !selected->backup.empty());
    EnableWindow(GetDlgItem(dialog, CopyPaths), selected != nullptr);
}

void Reload(HWND dialog, DialogState& state, fs::path focus = {}) {
    state.records = ReadRecords(state.ledger);
    SendDlgItemMessageW(dialog, Records, LB_RESETCONTENT, 0, 0);
    int selected = 0;
    for (size_t i = 0; i < state.records.size(); ++i) {
        const auto& item = state.records[i];
        const auto label = item.invalid ? L"読取り不可  " + item.journal.filename().wstring() :
            (item.reviewed ? L"確認済み  " : L"未確認  ") + item.source.wstring();
        SendDlgItemMessageW(dialog, Records, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (focus == item.journal) selected = static_cast<int>(i);
    }
    SendDlgItemMessageW(dialog, Records, LB_SETCURSEL, selected, 0);
    UpdateDetails(dialog, state);
}

void CopyText(HWND owner, const std::wstring& text) {
    const auto bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) winrt::throw_last_error();
    auto buffer = GlobalLock(memory);
    if (!buffer) { GlobalFree(memory); throw std::runtime_error("クリップボードに書き込めません。"); }
    memcpy(buffer, text.c_str(), bytes);
    GlobalUnlock(memory);
    if (!OpenClipboard(owner)) { GlobalFree(memory); throw std::runtime_error("クリップボードを開けません。"); }
    const bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
    CloseClipboard();
    if (!copied) { GlobalFree(memory); throw std::runtime_error("クリップボードに書き込めません。"); }
}

void OpenParent(HWND owner, const fs::path& path) {
    const auto parent = path.parent_path();
    if (!fs::is_directory(parent) ||
        reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", parent.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        throw std::runtime_error("保存場所を開けません。接続先やアクセス権を確認してください。");
}

INT_PTR CALLBACK Dialog(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(window, DWLP_USER));
    try {
        if (message == WM_INITDIALOG) {
            state = reinterpret_cast<DialogState*>(lparam);
            SetWindowLongPtrW(window, DWLP_USER, lparam);
            ApplyUiFont(window);
            SetWindowTextW(window, L"上書き中断の確認");
            auto add = [&](const wchar_t* type, const wchar_t* label, DWORD style,
                int x, int y, int width, int height, int id) {
                auto item = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | style,
                    x, y, width, height, window, reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
                SendMessageW(item, WM_SETFONT, reinterpret_cast<WPARAM>(UiFont()), TRUE);
            };
            add(L"STATIC", L"退避原本は残したまま、必要な画像を手動でコピーしてください。", 0, 12, 12, 752, 24, 0);
            add(L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP | WS_BORDER | WS_VSCROLL,
                12, 42, 752, 113, Records);
            add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_TABSTOP | WS_BORDER | WS_VSCROLL,
                12, 166, 752, 253, DetailsBox);
            add(L"BUTTON", L"保存場所を開く", WS_TABSTOP, 12, 434, 125, 30, OpenFolderButton);
            add(L"BUTTON", L"ABの場所を開く", WS_TABSTOP, 145, 434, 125, 30, OpenBackup);
            add(L"BUTTON", L"パスをコピー", WS_TABSTOP, 278, 434, 110, 30, CopyPaths);
            add(L"BUTTON", L"再確認", WS_TABSTOP, 396, 434, 76, 30, Refresh);
            add(L"BUTTON", L"確認済みにする", WS_TABSTOP, 480, 434, 128, 30, Confirm);
            add(L"BUTTON", L"閉じる", WS_TABSTOP, 660, 434, 104, 30, IDCANCEL);
            ScaleUiDialog(window);
            Reload(window, *state);
            return TRUE;
        }
        if (message == WM_CLOSE) { EndDialog(window, IDCANCEL); return TRUE; }
        if (!state || message != WM_COMMAND) return FALSE;
        const int id = LOWORD(wparam);
        if (id == IDCANCEL) { EndDialog(window, IDCANCEL); return TRUE; }
        if (id == Records && HIWORD(wparam) == LBN_SELCHANGE) { UpdateDetails(window, *state); return TRUE; }
        const auto* selected = Selected(window, *state);
        if (id == Refresh) { Reload(window, *state, selected ? selected->journal : fs::path{}); return TRUE; }
        if (!selected) return FALSE;
        if (id == OpenFolderButton) OpenParent(window, selected->invalid ? selected->journal : selected->source);
        else if (id == OpenBackup) OpenParent(window, selected->backup);
        else if (id == CopyPaths) {
            std::wstring paths;
            for (const auto* path : {&selected->source, &selected->recovery, &selected->stage, &selected->backup, &selected->journal})
                if (!path->empty()) paths += path->wstring() + L"\r\n";
            CopyText(window, paths);
        }
        else if (id == Confirm && !selected->invalid && !selected->reviewed) {
            if (MessageBoxW(window, L"画像を確認済みとして、再上書きの保留を解除しますか？",
                L"上書き中断の確認", MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
                const auto journal = selected->journal;
                MarkReviewed(state->ledger, *selected);
                Reload(window, *state, journal);
            }
        }
        return TRUE;
    } catch (const winrt::hresult_error& error) {
        MessageBoxW(window, error.message().c_str(), L"上書き中断の確認", MB_OK | MB_ICONWARNING);
    } catch (const std::exception& error) {
        MessageBoxW(window, winrt::to_hstring(error.what()).c_str(), L"上書き中断の確認", MB_OK | MB_ICONWARNING);
    }
    return TRUE;
}
}

void ShowDialog(HWND owner) {
    DialogState state{CurrentLedger()};
    struct Template {
        DLGTEMPLATE dialog;
        WORD menu, windowClass, title;
    } resource{{WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER,
        0, 0, 0, 0, 390, 270}, 0, 0, 0};
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &resource.dialog, owner, Dialog,
        reinterpret_cast<LPARAM>(&state));
}

void NotifyAtStartup(HWND owner) {
    std::wstring message;
    try {
        const auto records = ReadRecords(CurrentLedger());
        const auto count = std::count_if(records.begin(), records.end(), [](const Record& r) { return !r.reviewed; });
        if (count == 0) return;
        message = L"未確認の上書き中断記録が " + std::to_wstring(count) + L" 件あります。保存場所を確認しますか？";
    } catch (...) {
        message = L"上書き中断記録を読み取れません。［上書き中断の確認］を開きますか？";
    }
    if (MessageBoxW(owner, message.c_str(), L"上書き中断の確認",
        MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING) == IDYES) ShowDialog(owner);
}
}
