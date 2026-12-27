#include "adaptive_scale.hpp"
#include "cadence.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void check(bool good,const char* why) {
    if (!good) throw std::runtime_error(why);
}
void checkScale() {
    lens::AdaptiveScale a;
    auto hold=[&](int seconds,double ms) {
        for (int i=0;i<60*seconds;i++) a.sample(ms,1000./60);
    };
    a.reset(1.f,60);
    for (int i=0;i<10;i++) a.sample(200.,1000./60);
    check(a.scale()==1.f,"isolated overload");
    hold(6,25);
    check(a.scale()==.5f && a.limited(),"persistent GPU pressure at floor");
    hold(1,4);
    check(a.scale()==.5f,"premature upgrade");
    hold(15,4);
    check(a.scale()==1.f && !a.limited(),"recovery");
    a.reset(.91f,120);
    hold(4,9);
    check(a.scale()==.5f,"120 Hz target");
    hold(16,1);
    check(a.scale()==.91f,"never overshoot custom ceiling");
    a.reset(.333f,30);
    hold(3,50);
    check(a.limited() && a.scale()==.333f,"manual ceiling below floor");
    a.reset(.75f,60);
    for (int i=0;i<240;i++) {
        a.sample(std::numeric_limits<double>::quiet_NaN(),10);
        a.sample(40,1000);
        a.sample(i%2 ? 19 : 1,16);
    }
    check(a.scale()==.75f,"half-rate and invalid samples");
    a.reset(1.f,60);
    hold(1,24);
    hold(4,1);
    check(a.scale()==1.f,"first upgrade");
    hold(2,20);
    auto lower=a.scale();
    hold(6,1);
    check(lower<1.f && a.scale()<=lower,"failed upgrade cooldown");
    a.reset(1.f,60);
    for (int i=0;i<20;i++) a.sample(15.,2000.);
    check(a.scale()==1.f,"idle photo treated as overload");
    a.sample(760.,812.);
    a.sample(755.,807.);
    check(a.scale()==.875f,"persistent multi-pass overload");
}
void checkCadence() {
    lens::Cadence cadence;
    for (int n=1;n<=6;++n) {
        const auto p=cadence.next(n,0,20,300);
        check(p.frames==n && (n==1 || std::abs(n*p.spacingMs-20)<.001),"fixed spacing");
    }
    check(cadence.next(6,0,80,60).frames==1,"hitch");
    check(cadence.next(6,0,0,60).frames==1,"duplicate");
    check(cadence.next(6,0,170,60).frames==1,"stale input");
    check(cadence.next(6,0,100,60).frames==6,"10 fps on 60 Hz");
    check(cadence.next(6,0,16.67,60).frames==1,"10 to 60 fps without a burst");
    cadence={};
    check(cadence.next(6,0,150,40).frames==4,"slots limited by pacing horizon");
    cadence={};
    check(cadence.next(6,0,50,60,2,4).frames==1,"flip pressure won't lower source rate");
    cadence={};
    check(cadence.next(6,0,33.3,60).frames==2,"respect 60 Hz");
    cadence={};
    check(cadence.next(6,0,140,60).spacingMs*5<84,"delay bound");
    for (int n=1;n<=6;++n) {
        cadence={};
        for (int i=0;i<1200;i++) {
            const auto plan=cadence.next(0,i*25.,25.,40.*n);
            check(plan.frames>=1 && plan.frames<=6,"automatic range");
        }
        check(cadence.extra==n-1,"automatic refresh matching");
    }
}
}
int main() try {
    checkScale();
    checkCadence();
    std::cout << "Live performance policies OK\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
