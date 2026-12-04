#define NOMINMAX
#include "ImageDecode.h"
#include "Performance.h"
#include "PngCrc.h"
#include <wrl/client.h>
#include <winrt/base.h>
#include <webp/decode.h>
#include <algorithm>
#include <fstream>
#include <cstring>
using Microsoft::WRL::ComPtr;
namespace image {
namespace {
void Require(bool ok,const char* text){if(!ok)throw Error(Failure::Invalid,text);}
void Check(const Request& r){if(r.check)r.check();}
ComPtr<IWICImagingFactory> Factory(IWICImagingFactory* supplied=nullptr){ComPtr<IWICImagingFactory> f=supplied;if(!f)winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&f)));return f;}
uint32_t Big(const BYTE* b){return uint32_t(b[0])<<24|uint32_t(b[1])<<16|uint32_t(b[2])<<8|b[3];}
void Dimensions(const Info& i){Require(i.width&&i.height&&uint64_t(i.width)*i.height<=UINT64_MAX/32,"画像寸法が不正または計算範囲外です。");}
Error Hresult(const winrt::hresult_error& e){return Error(e.code()==E_OUTOFMEMORY?Failure::Allocation:Failure::Codec,winrt::to_string(e.message()));}
}
Info PngHeader(const BYTE* b,size_t size,uint64_t encoded){
 Require(b&&size>=33&&memcmp(b,"\x89PNG\r\n\x1a\n",8)==0&&Big(b+8)==13&&memcmp(b+12,"IHDR",4)==0,"PNGヘッダーが不正です。");
 Require(PngCrc(std::string_view(reinterpret_cast<const char*>(b+12),17))==Big(b+29),"PNG寸法ヘッダーのCRCが一致しません。");
 Info i;i.width=Big(b+16);i.height=Big(b+20);i.depth=b[24];i.color=b[25];i.interlaced=b[28]!=0;i.encodedBytes=encoded;
 bool valid=i.color==0?(i.depth==1||i.depth==2||i.depth==4||i.depth==8||i.depth==16):i.color==3?(i.depth==1||i.depth==2||i.depth==4||i.depth==8):(i.color==2||i.color==4||i.color==6)&&(i.depth==8||i.depth==16);
 Require(valid&&b[26]==0&&b[27]==0&&b[28]<=1,"PNG形式・ビット深度が不正です。");Dimensions(i);return i;
}
namespace {
Info InspectFile(const std::filesystem::path& path,const std::function<void()>& check,IWICImagingFactory* supplied,IWICBitmapDecoder** opened=nullptr,IWICBitmapFrameDecode** openedFrame=nullptr){
 if(check)check();try{
 std::ifstream file(path,std::ios::binary);if(!file)throw Error(Failure::Io,"画像ファイルを開けません。");auto length=std::filesystem::file_size(path);BYTE head[64]{};file.read(reinterpret_cast<char*>(head),sizeof(head));auto n=size_t(file.gcount());
 if(n>=8&&memcmp(head,"\x89PNG\r\n\x1a\n",8)==0)return PngHeader(head,n,length);
 Info info;info.encodedBytes=length;
 if(n>=12&&memcmp(head,"RIFF",4)==0&&memcmp(head+8,"WEBP",4)==0){WebPBitstreamFeatures f{};Require(WebPGetFeatures(head,n,&f)==VP8_STATUS_OK&&f.width>0&&f.height>0,"WebPヘッダーが不正です。");info.format=Format::WebP;info.width=f.width;info.height=f.height;info.animated=f.has_animation!=0;}
 else if(n>=2&&head[0]==255&&head[1]==216){info.format=Format::Jpeg;auto factory=Factory(supplied);ComPtr<IWICBitmapDecoder> decoder;winrt::check_hresult(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder));ComPtr<IWICBitmapFrameDecode> frame;winrt::check_hresult(decoder->GetFrame(0,&frame));winrt::check_hresult(frame->GetSize(&info.width,&info.height));if(opened)*opened=decoder.Detach();if(openedFrame)*openedFrame=frame.Detach();}
 else throw Error(Failure::Unsupported,"PNG／JPEG／WebPの画像ではありません。");
 Dimensions(info);if(check)check();return info;
 }catch(const winrt::hresult_error& e){throw Hresult(e);}catch(const std::bad_alloc&){throw Error(Failure::Allocation,"画像情報の読込みでメモリを確保できません。");}
}
}
Info Inspect(const std::filesystem::path& path,const std::function<void()>& check){return InspectFile(path,check,nullptr);}
Plan Estimate(const Info& i,UINT width,UINT height){
 Dimensions(i);double scale=std::min({1.0,double(std::max(1u,width))/i.width,double(std::max(1u,height))/i.height});Plan p;p.width=std::max(1u,UINT(i.width*scale));p.height=std::max(1u,UINT(i.height*scale));
 uint64_t source=uint64_t(i.width)*i.height;
 // Normal PNG is a lazy WIC pipeline. Adam7 retains the conservative source-sized allowance.
 p.work=i.format==Format::Png?(i.interlaced?source*8:std::min<uint64_t>(std::max<uint64_t>(16*MiB,uint64_t(i.width)*64),source*8)):i.format==Format::Jpeg?MiB+uint64_t(i.width)*64:i.encodedBytes+source*12;
 p.output=uint64_t(p.width)*p.height*4;p.total=p.work+p.output;if(i.format==Format::WebP){Require(i.encodedBytes<=UINT64_MAX/3,"WebP容量が計算範囲外です。");p.total=std::max(p.total,i.encodedBytes*3);}return p;
}
Plan Fit(const Info& i,const Request& r){
 if(r.pixelLimit&&uint64_t(i.width)*i.height>r.pixelLimit)throw Error(Failure::Unsupported,"画像の画素数がこの用途の上限を超えます。");
 auto p=Estimate(i,r.width,r.height);auto required=p.total;
 if(p.work>=r.budget||(i.format==Format::WebP&&i.encodedBytes>r.budget/3))throw Error(Failure::Budget,"デコード作業用の設定メモリが不足しています。",required,r.budget);
 while((p.output>r.budget-p.work||p.output>MAXUINT)&&(p.width>1||p.height>1)){p.width=std::max(1u,p.width/2);p.height=std::max(1u,p.height/2);p.output=uint64_t(p.width)*p.height*4;}
 if(p.output>r.budget-p.work||p.output>MAXUINT)throw Error(Failure::Budget,"画像表示用の設定メモリが不足しています。",required,r.budget);
 p.total=p.work+p.output;if(i.format==Format::WebP)p.total=std::max(p.total,i.encodedBytes*3);return p;
}
Pixels FromWicFrame(IWICImagingFactory* f,IWICBitmapFrameDecode* frame,const Request& r,const Info* known){
 Check(r);try{Info i;if(known)i=*known;else{winrt::check_hresult(frame->GetSize(&i.width,&i.height));}auto local=r;std::unique_ptr<perf::Lease> admission;if(!r.scheduled){admission=perf::Acquire(&i,r);if(admission->ram)local.budget=admission->ram->bytes;}auto p=Fit(i,local);ComPtr<IWICBitmapSource> input=frame;ComPtr<IWICBitmapScaler> scaler;
 if(r.alwaysScale||p.width!=i.width||p.height!=i.height){winrt::check_hresult(f->CreateBitmapScaler(&scaler));winrt::check_hresult(scaler->Initialize(frame,p.width,p.height,WICBitmapInterpolationModeFant));input=scaler;}
 ComPtr<IWICFormatConverter> converter;winrt::check_hresult(f->CreateFormatConverter(&converter));winrt::check_hresult(converter->Initialize(input.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
 Pixels pixels{p.width,p.height,std::vector<BYTE>(size_t(p.output))};Check(r);winrt::check_hresult(converter->CopyPixels(nullptr,p.width*4,UINT(p.output),pixels.data.data()));Check(r);if(admission&&admission->ram){pixels.ram=admission->ram;mylist::ShrinkReservation(admission->ram,pixels.data.size(),false);}return pixels;
 }catch(const winrt::hresult_error& e){throw Hresult(e);}catch(const std::bad_alloc&){throw Error(Failure::Allocation,"デコード時にメモリを確保できません。");}
}
Result Load(const Request& r){
 Check(r);try{Result result;auto factory=Factory(r.factory);ComPtr<IWICBitmapDecoder> decoder;ComPtr<IWICBitmapFrameDecode> frame;result.source=InspectFile(r.path,r.check,factory.Get(),&decoder,&frame);auto local=r;auto admission=perf::Acquire(&result.source,r);local.scheduled=true;if(admission->ram)local.budget=admission->ram->bytes;auto finish=[&]{if(admission->ram&&!result.pixels.data.empty()){result.pixels.ram=admission->ram;mylist::ShrinkReservation(admission->ram,result.pixels.data.size(),false);}};if(result.source.format==Format::WebP){result=WebPBackend(local,result.source);finish();return result;}
 if(!decoder){winrt::check_hresult(factory->CreateDecoderFromFilename(r.path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder));winrt::check_hresult(decoder->GetFrame(0,&frame));}UINT w,h;winrt::check_hresult(frame->GetSize(&w,&h));Require(w==result.source.width&&h==result.source.height,"読込み中に画像寸法が変わりました。");
 if(r.wicMetadata)r.wicMetadata(decoder.Get(),frame.Get());Check(r);if(!r.informationOnly)result.pixels=FromWicFrame(factory.Get(),frame.Get(),local,&result.source);finish();return result;
 }catch(const winrt::hresult_error& e){throw Hresult(e);}catch(const std::bad_alloc&){throw Error(Failure::Allocation,"画像の読込みでメモリを確保できません。");}catch(const Error&){throw;}catch(const std::filesystem::filesystem_error& e){throw Error(Failure::Io,e.what());}catch(const std::exception& e){throw Error(Failure::Codec,e.what());}
}
Pixels LoadMemory(const BYTE* data,size_t size,UINT width,UINT height){
 if(!data||!size||size>MAXDWORD)throw Error(Failure::Invalid,"埋込み画像の容量が不正です。");auto f=Factory();ComPtr<IWICStream> stream;winrt::check_hresult(f->CreateStream(&stream));winrt::check_hresult(stream->InitializeFromMemory(const_cast<BYTE*>(data),DWORD(size)));ComPtr<IWICBitmapDecoder> d;winrt::check_hresult(f->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&d));ComPtr<IWICBitmapFrameDecode> frame;winrt::check_hresult(d->GetFrame(0,&frame));Request r;r.width=width;r.height=height;r.scheduled=true;return FromWicFrame(f.Get(),frame.Get(),r);
}
std::string ErrorPacket(const Error& e){return "KPEIMG1|"+std::to_string(int(e.kind))+"|"+std::to_string(e.required)+"|"+std::to_string(e.budget)+"|"+e.what();}
Error ParseErrorPacket(const std::string& s){try{if(s.rfind("KPEIMG1|",0)!=0)return Error(Failure::Codec,s);size_t a=8,b=s.find('|',a),c=s.find('|',b+1),d=s.find('|',c+1);if(b==s.npos||c==s.npos||d==s.npos)throw std::runtime_error("packet");int kind=std::stoi(s.substr(a,b-a));if(kind<0||kind>int(Failure::Codec))throw std::runtime_error("kind");return Error(Failure(kind),s.substr(d+1),std::stoull(s.substr(b+1,c-b-1)),std::stoull(s.substr(c+1,d-c-1)));}catch(...){return Error(Failure::Codec,"デコーダーから正しいエラー情報を取得できません。");}}
}
