#include "adaptive_scale.hpp"
#include <iostream>
int main() {
    for (double gpu:{30.,480.,490.,500.,520.}) {
        for(double dt:{499.,500.,501.,510.,540.,2000.}) {
            if(dt<gpu) continue;
            lens::AdaptiveScale a;
            a.reset(1.f,60);
            for (int i=0;i<80;i++) a.sample(gpu,dt);
            std::cout << "gpu="<<gpu<<"ms interval="<<dt<<"ms n=80 scale="<<a.scale()<<" limited="<<a.limited()<<'\n';
        }
    }
}
