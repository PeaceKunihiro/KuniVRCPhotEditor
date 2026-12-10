#pragma once
#include "MyList.h"
#include <commctrl.h>
#include <thread>
#include <condition_variable>
#include <deque>
namespace mylist {
// Standard viewer ListView, bitmap conversion and shared image RAM/decoder admission.
class Grid {
 struct Job {Item item;size_t row;unsigned epoch;};
 struct Ready {size_t row;unsigned epoch;Pixels pixels;std::wstring status;bool cancelled=false;};
 HWND list{};std::shared_ptr<Store> store;HIMAGELIST images{};
 std::shared_ptr<Reservation> imageRam;
 std::vector<Item> rows;std::vector<std::wstring> states;
 std::vector<int> slots,owners;std::vector<bool> wanted,requested;
 std::mutex mutex;std::condition_variable wake;std::deque<Job> jobs;std::deque<Ready> results;
 std::shared_ptr<Progress> active;int activeRow=-1;bool stopping=false;
 std::atomic<unsigned> epoch{0};std::thread worker;
 uint64_t nextSchedule=0;int width=128;bool dark=false,tile=false;HFONT font=nullptr;
 void Run();void Schedule();void Images();void Labels();
public:
 Grid(HWND parent,int id,std::shared_ptr<Store>);~Grid();
 HWND Window()const{return list;}
 void Reset(const std::vector<Item>&);void Poll();void Appearance();
 std::wstring State(size_t row)const;
 LRESULT Draw(NMLVCUSTOMDRAW*);
 bool ReadyAt(size_t row)const{return row<slots.size()&&slots[row]>=0;}
};
}
