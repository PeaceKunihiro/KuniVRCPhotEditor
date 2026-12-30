#pragma once
#include "MyListInternal.h"
#include "ImageDecode.h"
#include <d2d1.h>

namespace mylist {
struct Frame {image::Failure failure=image::Failure::Codec;uint64_t required=0;Item item;Resolved source;Pixels pixels;std::shared_ptr<Reservation> ram;std::wstring error;};
struct DecodeJob {Item item;uint64_t epoch=0;UINT width=1,height=1;bool next=false;};
struct Player {
    HWND h = nullptr, canvas = nullptr, separate = nullptr;
    std::shared_ptr<Store> store;
    std::vector<Item> playlist;
    Playback playback;
    std::function<void()> requestSelection;
    std::function<void(const std::wstring&)> reportError;
    int folderVramMiB = 150, at = 0;
    bool folderPlayback = false, embedded = false, suppressMemoryWarning = false;
    bool playing = false, paused = false, fullscreen = false, warned = false;
    uint64_t epoch = 0, changed = 0, displayed = 0, lastPaint = 0, resizeDue = 0;
    RECT restoreRect{};
    std::shared_ptr<Frame> current, previous, next;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<ID2D1Bitmap> bitmap, oldBitmap, nextBitmap;
    // The worker exchanges requests and results under this lock.
    std::mutex decodeMutex;
    std::condition_variable wake;
    std::deque<DecodeJob> jobs;
    std::deque<std::pair<DecodeJob, std::shared_ptr<Frame>>> results;
    bool stopping = false;
    std::thread decoder;
    std::shared_ptr<Progress> decoding;

    ~Player();
    void CancelDecoding();
    void StopDecoder();
};

void RegisterCanvasClass();
void CreateInlineCanvas(Player& player, int id);
void Decoder(Player& player);
void Request(Player& player, const Item& item, bool next = false);
void UpdatePlayback(Player& player);
void BeginPlayback(Player& player, std::vector<Item> items);
void Advance(Player& player, int delta);
HWND VisibleCanvas(Player& player);
void ResetTarget(Player& player);
void ToggleSeparate(Player& player);
void TogglePlayerFullscreen(Player& player);
Playback LoadFolderPlayback();
}
