// Hardware probe. No HWND, no swap chain. Measure the position of a moving
// object directly in each NGX output. Success requires ordered distinct samples.
#include "texture_fg.hpp"
#include "native_fg.hpp"
#include <DirectXPackedVector.h>
#include <cmath>
#include <iostream>

using namespace lens;
namespace {
template<class T> void upload(Gpu& gpu,ID3D12Resource* tex,const std::vector<T>& data) {
    gpu.upload(tex,{reinterpret_cast<const uint8_t*>(data.data()),data.size()*sizeof(T)});
}
constexpr int width=960,height=540,step=24;
double center(const std::vector<uint8_t>& pixels) {
    double sum=0,count=0;
    for (int y=0;y<height;y++) for (int x=0;x<width;x++) {
        const auto* p=&pixels[4*(y*width+x)];
        if (p[0]+p[1]+p[2]>400) { sum+=x; count++; }
    }
    return count>1000 ? sum/count : -1000.;
}
}
int wmain(int argc,wchar_t** argv) try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::cout<<std::unitbuf;
    const auto path=argc>1 ? std::filesystem::absolute(argv[1]) : NativeFg::directory()/L"local/streamline-2.14.16/bin/x64";
    fg::Community community;
    Gpu gpu(false,{},[&](const DXGI_ADAPTER_DESC1& adapter) {
        community=NativeFg::prepareRuntime(path,&adapter);
    });
    TextureFg fg(gpu,path,NativeFg::directory()/L"fg-cache",community.generatedLimit);
    std::cout<<"headless=1 max="<<fg.maximum()<<" community="<<NativeFg::communityLoaded()<<'\n';
    auto color=gpu.make(width,height,DXGI_FORMAT_R8G8B8A8_UNORM);
    auto vectors=gpu.make(width,height,DXGI_FORMAT_R16G16_FLOAT);
    auto depth=gpu.make(width,height,DXGI_FORMAT_R32_FLOAT);
    std::vector<uint32_t> rgb(width*height),mv(width*height);
    std::vector<float> z(width*height);
    bool ok=fg.maximum()>=2;
    for(unsigned n=2;n<=fg.maximum();n++) {
        fg.configure(width,height,width,height);
        int good=0;
        for(int i=0;i<16;i++) {
            const int cx=180+i*step;
            for (int y=0;y<height;y++) for (int x=0;x<width;x++) {
                const unsigned j=y*width+x;
                const bool object=std::abs(x-cx)<74 && std::abs(y-height/2)<86;
                rgb[j]=object ? ((x-cx+80)%24<8 ? 0xffd675ffu : 0xfffaeb76u)
                              : (!(x%40)||!(y%40) ? 0xff452e28u : 0xff201510u);
                mv[j]=object ? DirectX::PackedVector::XMConvertFloatToHalf(-float(step)) : 0;
                z[j]=object ? .6f : .03f;
            }
            upload(gpu,color.Get(),rgb);
            upload(gpu,vectors.Get(),mv);
            upload(gpu,depth.Get(),z);
            double prev=0;
            bool valid=true;
            for(unsigned k=1;k<n;k++) {
                auto* frame=fg.interpolate(color.Get(),vectors.Get(),depth.Get(),n,k,i==0);
                const double offset=center(gpu.read(frame))-(cx-step);
                if(i==4||i==15) std::cout<<" x"<<n<<" i="<<i<<" k="<<k<<" offset="<<offset<<'\n';
                valid &= offset>prev+1 && offset<step-1 && std::abs(offset-double(step)*k/n)<3;
                prev=offset;
            }
            if(i>=4 && valid) good++;
        }
        std::cout<<"factor="<<n<<" ordered="<<good<<"/12\n";
        ok &= good>=11;
        fg.clear();
    }
    return ok?0:1;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
