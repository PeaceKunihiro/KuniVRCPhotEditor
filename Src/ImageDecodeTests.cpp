#include "MyListInternal.h"
#include "ImageDecode.h"
#include "WebPTests.h"
#include <chrono>

namespace {
using namespace mylist;
// Generate fixtures a row at a time, without allocating a source-sized pixel array.
void Png(const fs::path& path,bool sixteen,bool interlace,UINT width=7680,UINT height=4320){
 ComPtr<IWICImagingFactory> f;winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)));
 ComPtr<IWICStream> stream;winrt::check_hresult(f->CreateStream(&stream));winrt::check_hresult(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE));
 ComPtr<IWICBitmapEncoder> encoder;winrt::check_hresult(f->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));winrt::check_hresult(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
 ComPtr<IWICBitmapFrameEncode> frame;ComPtr<IPropertyBag2> options;winrt::check_hresult(encoder->CreateNewFrame(&frame,&options));
 PROPBAG2 property{};property.pstrName=const_cast<LPOLESTR>(L"InterlaceOption");VARIANT v{};v.vt=VT_BOOL;v.boolVal=interlace?VARIANT_TRUE:VARIANT_FALSE;winrt::check_hresult(options->Write(1,&property,&v));
 winrt::check_hresult(frame->Initialize(options.Get()));winrt::check_hresult(frame->SetSize(width,height));auto format=sixteen?GUID_WICPixelFormat64bppRGBA:GUID_WICPixelFormat24bppBGR;auto wanted=format;winrt::check_hresult(frame->SetPixelFormat(&format));Need(format==wanted,"PNG fixture format changed");
 std::vector<BYTE> row(size_t(width)*(sixteen?8:3));
 for(UINT y=0;y<height;++y){for(UINT x=0;x<width;++x){if(sixteen){uint16_t values[]{uint16_t(x*65535ull/width),uint16_t(y*65535ull/height),uint16_t((x^y)*13),uint16_t((x+y)%5?65535:16000)};memcpy(row.data()+size_t(x)*8,values,8);}else{auto at=size_t(x)*3;row[at]=BYTE(x*255ull/width);row[at+1]=BYTE(y*255ull/height);row[at+2]=BYTE((x/19+y/13)%256);}}winrt::check_hresult(frame->WritePixels(1,UINT(row.size()),UINT(row.size()),row.data()));}
 winrt::check_hresult(frame->Commit());winrt::check_hresult(encoder->Commit());
}
Pixels Reference(const fs::path& path,UINT width,UINT height){
 ComPtr<IWICImagingFactory> f;winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)));ComPtr<IWICBitmapDecoder> d;winrt::check_hresult(f->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&d));ComPtr<IWICBitmapFrameDecode> frame;winrt::check_hresult(d->GetFrame(0,&frame));UINT w,h;winrt::check_hresult(frame->GetSize(&w,&h));double scale=std::min({1.0,double(width)/w,double(height)/h});w=std::max(1u,UINT(w*scale));h=std::max(1u,UINT(h*scale));
 ComPtr<IWICBitmapScaler> scaler;winrt::check_hresult(f->CreateBitmapScaler(&scaler));winrt::check_hresult(scaler->Initialize(frame.Get(),w,h,WICBitmapInterpolationModeFant));ComPtr<IWICFormatConverter> converter;winrt::check_hresult(f->CreateFormatConverter(&converter));winrt::check_hresult(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));Pixels p{w,h,std::vector<BYTE>(size_t(w)*h*4)};winrt::check_hresult(converter->CopyPixels(nullptr,w*4,UINT(p.data.size()),p.data.data()));return p;
}
}
void RunImageDecodeTests(const fs::path& root,std::ostream& report){
 using namespace mylist;auto check=[&](bool ok,const char* message){Need(ok,message);report<<"PASS: "<<message<<std::endl;};
 auto base=root/(L"image-decode-"+Unique());Directory(base);auto png=base/L"rgb8.png",rgba=base/L"rgba16.png",adam=base/L"adam7.png",tiny=base/L"tiny.png";
 Png(png,false,false);Png(rgba,true,false);Png(adam,false,true);Png(tiny,false,false,32,24);
 Progress progress;auto original=Hash(png,progress),original16=Hash(rgba,progress),originalAdam=Hash(adam,progress);auto info=image::Inspect(png),info16=image::Inspect(rgba),infoAdam=image::Inspect(adam);
 check(info.width==7680&&info.height==4320&&!info.interlaced&&info16.depth==16&&info16.color==6&&infoAdam.interlaced,"generated fixtures cover normal 8K RGB, 16bit RGBA and Adam7 PNG");
 auto plan=image::Estimate(info,1920,1080);check(plan.total<=30*MiB&&plan.work==16*MiB,"8K normal PNG FHD reservation is below 30MiB, rather than two original buffers");
 {auto wide=info;wide.width=10000000;wide.height=1;check(image::Estimate(wide,1920,1080).work>=uint64_t(wide.width)*8,"very wide PNG retains a source-row-sized working allowance");}
 for(auto size:{std::pair<UINT,UINT>{1920,1080},{2560,1440},{3840,2160}}){image::Request r;r.path=png;r.width=size.first;r.height=size.second;r.budget=image::Estimate(info,r.width,r.height).total;auto began=GetTickCount64();auto actual=image::Load(r).pixels;auto ms=GetTickCount64()-began;auto expected=Reference(png,r.width,r.height);check(actual.width==size.first&&actual.height==size.second&&actual.data==expected.data,"normal PNG pixels equal legacy WIC Fant/PBGRA at FHD/WQHD/4K");report<<"  "<<size.first<<'x'<<size.second<<" reservation="<<r.budget<<" bytes decode="<<ms<<"ms\n";}
 for(auto input:{rgba,adam}){image::Request r;r.path=input;r.width=1920;r.height=1080;r.budget=image::Estimate(image::Inspect(input),r.width,r.height).total;auto actual=image::Load(r).pixels;auto expected=Reference(input,r.width,r.height);check(actual.data==expected.data,"16bit alpha / Adam7 FHD pixels equal legacy WIC Fant/PBGRA");}
 image::Request limited;limited.path=adam;limited.width=1920;limited.height=1080;limited.budget=30*MiB;bool budget=false;try{image::Load(limited);}catch(const image::Error& e){budget=e.kind==image::Failure::Budget&&e.required>30*MiB;}check(budget,"Adam7 retains conservative budget and structured shortage");
 image::Request shrink;shrink.path=png;shrink.width=3840;shrink.height=2160;shrink.budget=20*MiB;auto reduced=image::Load(shrink).pixels;check(reduced.width==960&&reduced.height==540,"output shrinks to remaining budget without changing original dimensions");
 UpdateRamBudget(300000000,32*MiB,true);{auto ram=ReserveDecode(png,1920,1080,progress);check(ram->bytes==plan.total&&AvailableRam()>200*MiB,"300MB shared pool reserves only required decode work and output");auto actual=DecodeImage(png,1920,1080,ram->bytes,progress);check(actual.width==1920&&actual.height==1080,"isolated 8K PNG FHD decoder succeeds within 30MiB");}
 {auto ram=ReserveDecode(tiny,64,64,progress);auto actual=DecodeImage(tiny,64,64,ram->bytes,progress);check(ram->bytes==MiB&&actual.width==32&&actual.height==24,"small-image reservation respects worker minimum without reserving entire pool");}
 bool workerBudget=false;try{DecodeImage(png,1920,1080,MiB,progress);}catch(const image::Error& e){workerBudget=e.kind==image::Failure::Budget&&e.required==plan.total;}check(workerBudget,"isolated worker preserves shortage kind and required bytes");
 auto invalid=base/L"bad.png";fs::copy_file(tiny,invalid);{File out(CreateFileW(invalid.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr));out.Seek(29);BYTE b=0;out.Write(&b,1);}bool bad=false;try{DecodeImage(invalid,64,64,10*MiB,progress);}catch(const image::Error& e){bad=e.kind==image::Failure::Invalid;}check(bad,"broken IHDR CRC is invalid data, not a memory-allocation request");
 image::Request cancel;cancel.path=png;int checks=0;cancel.check=[&]{if(++checks==3)throw image::Error(image::Failure::Cancelled,"test cancellation");};bool cancelled=false;try{image::Load(cancel);}catch(const image::Error& e){cancelled=e.kind==image::Failure::Cancelled;}check(cancelled,"generation/cancellation callback stops common pipeline");
 auto packet=image::ParseErrorPacket(image::ErrorPacket(image::Error(image::Failure::Budget,"test|details",123,45)));check(packet.kind==image::Failure::Budget&&packet.required==123&&packet.budget==45&&std::string(packet.what())=="test|details"&&image::ParseErrorPacket("メモリを含む通常のエラー").kind==image::Failure::Codec,"worker errors use structured kinds rather than message-text matching");
 {std::ifstream in(tiny,std::ios::binary);std::vector<BYTE> data((std::istreambuf_iterator<char>(in)),{});auto pixels=image::LoadMemory(data.data(),data.size(),16,16);check(pixels.data==Reference(tiny,16,16).data,"embedded PNG resource uses identical common WIC output");}
 check(Hash(png,progress)==original&&Hash(rgba,progress)==original16&&Hash(adam,progress)==originalAdam&&ReservedRam()==0,"original PNG bytes unchanged and all decode reservations released");
 // The archive header check, source replacement and actual worker must agree on 8K budgets.
 UpdateRamBudget(64*MiB,0,true);auto store=std::make_shared<Store>(base/L"sender");auto list=store->Create(L"8K budget test");store->Add(list,{png.wstring()},progress);auto item=store->Items(list).front();store->Specify(item.id,png,progress);auto package=base/L"8k.zip";SevenZipOptions native;ExportZip(*store,list,package,native,L"",progress);auto receiver=std::make_shared<Store>(base/L"receiver");auto imported=ImportZip(*receiver,package,base/L"received",native,L"",progress);auto rows=receiver->Items(imported);check(rows.size()==1&&Hash(rows[0].path,progress)==original,"8K PNG source replacement and ZIP validation/import succeed with 64MiB pool");
 RunWebPTests(base,report);
}
