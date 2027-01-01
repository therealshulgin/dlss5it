// The motion search and the overlay protection of FSR's generated frames.
// AMD's runtime is not needed here: every displacement and every midpoint is known.
#include "far_motion.hpp"
#include "overlay_guard.hpp"
#include "pan_scene.hpp"

#include <DirectXPackedVector.h>
#include <format>
#include <functional>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace lens;
namespace {
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;
void require(bool ok, const std::string& why) { if (!ok) throw std::runtime_error(why); }

// Largest difference of the three colours, at the first byte of a pixel in each.
int off(const Pixels& a, const Pixels& b, size_t i, size_t j) {
    return std::max({std::abs(a[i]-b[j]),std::abs(a[i+1]-b[j+1]),std::abs(a[i+2]-b[j+2])});
}
int off(const Pixels& a, const Pixels& b, size_t i) { return off(a,b,i,i); }

struct Vector { float x, y; };
std::vector<Vector> field(Gpu& gpu, ID3D12Resource* texture) {
    const auto bytes = gpu.read(texture);
    std::vector<Vector> v(bytes.size()/4);
    for (size_t i = 0; i < v.size(); ++i) {
        uint16_t half[2];
        std::memcpy(half,&bytes[4*i],4);
        v[i] = {DirectX::PackedVector::XMConvertHalfToFloat(half[0]),DirectX::PackedVector::XMConvertHalfToFloat(half[1])};
    }
    return v;
}
Texture image(Gpu& gpu, int w, int h, const Pixels& pixels, DXGI_FORMAT format = rgba) {
    auto t = gpu.make(w,h,format,format == rgba);
    if (format == rgba) gpu.upload(t.Get(),pixels);
    else {
        auto swapped = pixels;
        for (size_t i = 0; i < swapped.size(); i += 4) std::swap(swapped[i],swapped[i+2]);
        gpu.upload(t.Get(),swapped);
    }
    return t;
}
std::vector<Vector> search(Gpu& gpu, FarMotion& motion, ID3D12Resource* previous, ID3D12Resource* current, int w, int h) {
    auto* vectors = motion.record(gpu.begin(),previous,current,w,h);
    gpu.finish();
    const auto d = vectors->GetDesc();
    require(int(d.Width) == w && int(d.Height) == h && d.Format == DXGI_FORMAT_R16G16_FLOAT,"Unexpected field");
    return field(gpu,vectors);
}

// Displacements far beyond the seven pixels of the regular search. A clear sky
// may stand still, as long as nothing changed there.
void pans(Gpu& gpu, FarMotion& motion) {
    struct Case { int w, h, down, dx, dy; double share; };
    for (const auto& c : {Case{1280,720,1,2,0,.97},Case{1280,720,1,-6,4,.97},Case{1280,720,1,16,0,.97},Case{1280,720,1,-40,24,.95},
                          Case{1280,720,1,0,-60,.93},Case{1280,720,1,80,0,.93},Case{1920,1080,2,96,-32,.93},Case{1920,1080,1,120,0,.93},
                          Case{3840,2160,2,208,40,.93},Case{641,363,1,-10,8,.95},Case{963,541,3,30,12,.9},Case{256,144,1,8,-6,.9},
                          Case{130,128,1,4,2,.85},Case{144,256,2,4,8,.75},Case{129,97,1,6,-2,.85},Case{2560,136,1,48,0,.9},
                          Case{136,1000,1,0,30,.9}}) {
        const Pan pan(c.w,c.h,c.dx,c.dy,1);
        const auto a = pan.at(0), b = pan.at(2);
        const auto format = c.dx < 0 ? DXGI_FORMAT_B8G8R8A8_UNORM : rgba; // Captures come in both.
        const auto previous = image(gpu,c.w,c.h,a,format), current = image(gpu,c.w,c.h,b,format);
        const int w = c.w/c.down, h = c.h/c.down;
        const double start = gpu.elapsedMs();
        const auto v = search(gpu,motion,previous.Get(),current.Get(),w,h);
        const double cost = gpu.elapsedMs()-start;
        size_t right = 0, seen = 0;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            if (!pan.visible(x*c.down,y*c.down)) continue;
            ++seen;
            const auto& f = v[size_t(y)*w+x];
            right += (std::abs(f.x*c.w/w-c.dx) <= c.down && std::abs(f.y*c.h/h-c.dy) <= c.down) ||
                     (f.x == 0 && f.y == 0 && off(a,b,4*(size_t(y)*c.down*c.w+x*c.down)) <= 2);
        }
        const double share = double(right)/double(seen);
        std::cout << std::format("{}x{} 1/{} ({},{}): {:.2f} % of the vectors are right, {:.3f} ms\n",
                                 c.w,c.h,c.down,c.dx,c.dy,100*share,cost);
        require(share >= c.share,"The search misses a pan");
        // The same pair again, then after an empty state, gives the same bits.
        const auto same = [&](const std::vector<Vector>& other) {
            return !std::memcmp(other.data(),v.data(),v.size()*sizeof(Vector));
        };
        require(same(search(gpu,motion,previous.Get(),current.Get(),w,h)),"The same pair gives another field");
        motion.clear();
        require(same(search(gpu,motion,previous.Get(),current.Get(),w,h)),"The search depends on its textures");
    }
}

// Below 100 % a motion of whole output pixels falls between two model pixels.
// Each capture moves by half the vector: it has to land on its own pixels.
void fractions(Gpu& gpu, FarMotion& motion) {
    struct Case { int down, dx, dy; };
    for (const auto& c : {Case{3,4,0},Case{3,-8,10},Case{3,20,-14},Case{2,6,-10},Case{1,6,4}}) {
        const Pan pan(1920,1080,c.dx,c.dy,1);
        const auto a = image(gpu,pan.w,pan.h,pan.at(0)), b = image(gpu,pan.w,pan.h,pan.at(2));
        const int w = pan.w/c.down, h = pan.h/c.down;
        const auto v = search(gpu,motion,a.Get(),b.Get(),w,h);
        size_t exact = 0, seen = 0;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (pan.visible(x*c.down,y*c.down)) {
            const auto& f = v[size_t(y)*w+x];
            ++seen;
            exact += std::abs(f.x*c.down/2-c.dx/2) < .02 && std::abs(f.y*c.down/2-c.dy/2) < .02;
        }
        const double share = double(exact)/double(seen);
        std::cout << std::format("1/{} ({},{}): {:.2f} % of the vectors land on whole pixels, the right ones\n",c.down,c.dx,c.dy,100*share);
        require(share > .8,"A fraction of a model pixel is lost");
    }
}

// A front with a window every 37 pixels. At half size its period falls on whole
// pixels once the camera has moved by 5, and the true motion does not.
void windows(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720;
    for (int down : {1,2,3}) for (int dx : {3,5,7}) {
        const auto draw = [&](int offset) {
            Pixels p(size_t(w)*h*4,255);
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                const int at = x+offset, column = at%37, row = y%53;
                const bool glass = column >= 9 && column < 28 && row >= 12 && row < 42, frame = column == 18 || row == 27;
                const int shade = (at/37*29+y/53*47)%23; // No two windows are quite alike.
                auto* q = &p[4*(size_t(y)*w+x)];
                q[0] = uint8_t(glass && !frame ? 40+shade : 176); q[1] = uint8_t(glass && !frame ? 52+shade : 158); q[2] = uint8_t(glass && !frame ? 66+shade : 132);
            }
            return p;
        };
        const auto a = image(gpu,w,h,draw(dx)), b = image(gpu,w,h,draw(2*dx));
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t right = 0, seen = 0;
        for (int y = 0; y < h/down; ++y) for (int x = 16/down; x < w/down-16/down; ++x) {
            const auto& f = v[size_t(y)*(w/down)+x];
            ++seen;
            right += std::abs(f.x*down-dx) <= 1.1*down && std::abs(f.y*down) <= 1.1*down;
        }
        const double share = double(right)/double(seen);
        std::cout << std::format("repeated windows at 1/{}, {} px: {:.2f} % follow the camera\n",down,dx,100*share);
        require(share > .95,"A repeated pattern moves by its period");
    }
}

// The same front fills most of the picture, next to a street. The camera moves
// by more than half a period: only the street tells which way.
void street(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, dx = 20, front = 1000;
    const auto texture = makeScene(w+2*dx,h,2);
    for (int down : {1,2,3}) {
        const auto draw = [&](int offset) {
            Pixels p(size_t(w)*h*4,255);
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                const int at = x+offset, column = at%37, row = y%53;
                const bool glass = column >= 9 && column < 28 && row >= 12 && row < 42 && column != 18 && row != 27;
                const auto* t = &texture.rgba[4*(size_t(y)*texture.width+at)];
                auto* q = &p[4*(size_t(y)*w+x)];
                for (int c = 0; c < 3; ++c) q[c] = at >= front ? t[c] : uint8_t(glass ? 40+13*c : 176-22*c);
            }
            return p;
        };
        const auto a = image(gpu,w,h,draw(dx)), b = image(gpu,w,h,draw(2*dx));
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t right = 0, seen = 0;
        for (int y = 0; y < h/down; ++y) for (int x = 2*dx/down; x < (w-2*dx)/down; ++x) {
            const auto& f = v[size_t(y)*(w/down)+x];
            ++seen;
            right += std::abs(f.x*down-dx) <= 1.1*down && std::abs(f.y*down) <= 1.1*down;
        }
        const double share = double(right)/double(seen);
        std::cout << std::format("a front beside a street at 1/{}: {:.2f} % follow the camera\n",down,100*share);
        require(share > .95,"A repeated pattern votes for its period");
    }
}

// Thin poles in front of an empty sky. Hardly anything is left of them in the
// small formats, and the sky around them has nothing to say.
void poles(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1920, h = 1080, ground = 620, foot = 760;
    const auto texture = makeScene(w+128,h,2);
    const auto pole = [](int at, int y) { return y < foot && at%170 < 5; };
    const auto draw = [&](int offset) {
        Pixels p(size_t(w)*h*4,255);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            auto* q = &p[4*(size_t(y)*w+x)];
            const auto* t = &texture.rgba[4*(size_t(y)*(w+128)+x+offset)];
            for (int k = 0; k < 3; ++k) q[k] = pole(x+offset,y) ? uint8_t(48-4*k) : y >= ground ? t[k] :
                                               uint8_t(k == 0 ? 120+y/12 : k == 1 ? 165+y/16 : 215+y/40);
        }
        return p;
    };
    for (int down : {1,2}) for (int dx : {32,64}) {
        const auto a = image(gpu,w,h,draw(0)), b = image(gpu,w,h,draw(dx));
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t right = 0, seen = 0;
        for (int y = 0; y < ground; ++y) for (int x = 0; x < w-dx; ++x) if (pole(x+dx,y)) {
            const auto& f = v[size_t(y/down)*(w/down)+x/down];
            ++seen;
            right += std::abs(f.x*down-dx) <= down && std::abs(f.y*down) <= 2*down;
        }
        const double share = double(right)/double(seen);
        std::cout << std::format("thin poles at 1/{}, {} px: {:.2f} % follow the camera\n",down,dx,100*share);
        require(share > .9,"Thin objects stay behind");
    }
}

// Plain posts in front of an even sky, while the ground moves a little slower.
// A straight edge says nothing of the motion along itself. Across has to do.
void posts(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, width = 30, foot = 520;
    const Pan ground(w,h,2,0,1);
    for (int down : {1,2}) for (int dx : {3,4,5}) {
        const auto draw = [&](Pixels p, int offset) {
            for (int y = 0; y < foot; ++y) for (int x = 0; x < w; ++x)
                for (int c = 0; c < 3; ++c) p[4*(size_t(y)*w+x)+c] = uint8_t(((x+offset+90)%290 < width ? 40 : 170)+8*c);
            return p;
        };
        const auto before = draw(ground.at(0),0), after = draw(ground.at(2),dx);
        const auto a = image(gpu,w,h,before), b = image(gpu,w,h,after);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t right = 0, seen = 0;
        for (int y = 0; y < foot-40; ++y) for (int x = 0; x < w-dx; ++x) {
            const auto post = [&](const Pixels& p, int at) { return p[4*(size_t(y)*w+at)] == 40; };
            // Where a post arrives, and covers the model pixel.
            if (post(before,x) || !post(after,x) || !post(after,x/down*down)) continue;
            const int from = std::clamp(x+int(std::lround(v[size_t(y/down)*(w/down)+x/down].x*down)),0,w-1);
            ++seen;
            right += post(before,from);
        }
        const double share = double(right)/double(seen);
        std::cout << std::format("plain posts at 1/{}, {} px: {:.2f} % of their front edges move along\n",down,dx,100*share);
        require(share > .98,"Plain posts stay behind");
    }
}

// Water, leaves, smoke: the ground changes everywhere, all the time, and
// matches nothing. What crosses in front of it keeps its motion.
void water(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, dx = 24, half = 90;
    const auto texture = makeScene(400,400,1);
    std::mt19937 random(7);
    const auto draw = [&](int cx) {
        Pixels p(size_t(w)*h*4,255);
        std::vector<int> waves((w/4+1)*(h/4+1));
        for (auto& wave : waves) wave = int(random()%90);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const int tone = waves[size_t(y/4)*(w/4+1)+x/4];
            auto* q = &p[4*(size_t(y)*w+x)];
            q[0] = uint8_t(30+tone); q[1] = uint8_t(60+tone); q[2] = uint8_t(90+tone);
        }
        for (int y = -half; y < half; ++y) for (int x = -half; x < half; ++x)
            std::memcpy(&p[4*(size_t(h/2+y)*w+cx+x)],&texture.rgba[4*(size_t(200+y)*400+200+x)],4);
        return image(gpu,w,h,p);
    };
    for (int down : {1,2}) {
        const auto a = draw(300), b = draw(300+dx);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t right[2]{}, seen[2]{}; // Inside, and close to the outline.
        for (int y = -half; y < half; ++y) for (int x = -half; x < half; ++x) {
            const auto& f = v[size_t((h/2+y)/down)*(w/down)+(300+dx+x)/down];
            const bool outline = std::max({-x,-y,x+1,y+1}) > half-8;
            ++seen[outline];
            right[outline] += std::abs(f.x*down+dx) <= down && std::abs(f.y*down) <= down;
        }
        const double in = double(right[0])/double(seen[0]), edge = double(right[1])/double(seen[1]);
        std::cout << std::format("an object in front of water at 1/{}: {:.2f} % right, {:.2f} % along its outline\n",down,100*in,100*edge);
        require(in > .95 && edge > (down == 1 ? .8 : .9),"The changing ground stops what crosses in front of it");
    }
}

// Do the vectors lead to the right colour? An even sky looks the same a few
// pixels away, and any vector will do there. Then the share without motion.
std::pair<double,double> colours(const std::vector<Vector>& v, const Pan& pan, const Pixels& before, const Pixels& after, int down) {
    size_t right = 0, still = 0, seen = 0;
    const auto same = [&](int x, int y, double fromX, double fromY) {
        const int i = std::clamp(int(std::lround(fromX)),0,pan.w-1), j = std::clamp(int(std::lround(fromY)),0,pan.h-1);
        return off(before,after,4*(size_t(j)*pan.w+i),4*(size_t(y)*pan.w+x)) <= 8;
    };
    for (int y = 0; y < pan.h; ++y) for (int x = 0; x < pan.w; ++x) if (pan.visible(x,y)) {
        const auto& f = v[size_t(y/down)*(pan.w/down)+x/down];
        ++seen;
        right += same(x,y,x+f.x*down,y+f.y*down);
        still += same(x,y,x,y);
    }
    return {double(right)/double(seen),double(still)/double(seen)};
}

Pixels noisy(Pixels p, std::mt19937& random) {
    for (size_t i = 0; i < p.size(); i += 4) {
        const int n = int(random()%25)-12;
        for (int c = 0; c < 3; ++c) p[i+c] = uint8_t(std::clamp(p[i+c]+n,0,255));
    }
    return p;
}

// Film grain changes every pixel. The picture still moves as one.
void grain(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720;
    std::mt19937 random(5);
    for (int down : {1,2}) for (int dx : {4,10}) {
        const Pan pan(w,h,dx,0,1);
        const auto before = pan.at(0), after = pan.at(2);
        const auto a = image(gpu,w,h,noisy(before,random)), b = image(gpu,w,h,noisy(after,random));
        const auto [right,still] = colours(search(gpu,motion,a.Get(),b.Get(),w/down,h/down),pan,before,after,down);
        std::cout << std::format("grain, 1/{}, {} px: {:.2f} % of the vectors lead to the right colour, {:.2f} % without motion\n",
                                 down,dx,100*right,100*still);
        require(right > .96 && still < .9,"Grain stops the picture");
    }
}

// The scene darkens while it moves. The brightness must not pick the vector.
void fade(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, dx = 12;
    const Pan pan(w,h,dx,0,1);
    auto dark = pan.at(2);
    for (size_t i = 0; i < dark.size(); ++i) if (i%4 < 3) dark[i] = uint8_t(std::lround(dark[i]*.92));
    const auto before = pan.at(0), after = pan.at(2);
    const auto a = image(gpu,w,h,before), b = image(gpu,w,h,dark);
    const auto [right,still] = colours(search(gpu,motion,a.Get(),b.Get(),w,h),pan,before,after,1);
    std::cout << std::format("fade: {:.2f} % of the vectors lead to the right colour, {:.2f} % without motion\n",100*right,100*still);
    require(right > .97 && still < .9,"A fade breaks the search");
}

// Nothing moves: exact zeros, on a picture, a repeated pattern and flat ground.
void still(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720;
    const Pan pan(w,h,0,0,1);
    Pixels bars(size_t(w)*h*4,255), flat(size_t(w)*h*4,120);
    for (size_t i = 0; i < bars.size(); i += 4) bars[i] = bars[i+1] = bars[i+2] = uint8_t((i/4)%w%16 < 5 ? 40 : 200);
    for (const Pixels* pixels : std::initializer_list<const Pixels*>{&pan.world.rgba,&bars,&flat}) {
        const auto a = image(gpu,w,h,*pixels), b = image(gpu,w,h,*pixels);
        for (int down : {1,2,3})
            for (const auto& f : search(gpu,motion,a.Get(),b.Get(),w/down,h/down))
                require(f.x == 0 && f.y == 0,"A still image moves");
    }
    std::cout << "still images: every vector is exactly zero\n";
}

// A panel that crosses a still background. Each keeps its own motion.
void panel(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, dx = 48, half = 90, border = 16;
    const Pan ground(w,h,0,0,1);
    const auto texture = makeScene(400,400,1);
    const auto draw = [&](int cx) {
        auto p = ground.at(0);
        for (int y = -half; y < half; ++y) for (int x = -half; x < half; ++x)
            std::memcpy(&p[4*(size_t(h/2+y)*w+cx+x)],&texture.rgba[4*(size_t(200+y)*400+200+x)],4);
        return p;
    };
    const auto a = image(gpu,w,h,draw(500)), b = image(gpu,w,h,draw(500+dx));
    const auto v = search(gpu,motion,a.Get(),b.Get(),w,h);
    size_t inside = 0, insideRight = 0, outside = 0, outsideRight = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const auto& f = v[size_t(y)*w+x];
        const int px = std::abs(x-500-dx), py = std::abs(y-h/2);
        if (px < half-border && py < half-border) { ++inside; insideRight += std::abs(f.x+dx) <= 1 && std::abs(f.y) <= 1; }
        else if (py > half+border || x < 500-half-border || x > 500+dx+half+border) { ++outside; outsideRight += f.x == 0 && f.y == 0; }
    }
    const double in = double(insideRight)/double(inside), out = double(outsideRight)/double(outside);
    std::cout << std::format("panel: {:.2f} % right inside, {:.2f} % still around it\n",100*in,100*out);
    require(in > .95 && out > .98,"A moving object and its background share one motion");
}

// A menu opens between two captures. Nothing in it comes from anywhere. Over a
// still picture the whole field is zero, and the captures blend. During a pan,
// the menu must not borrow vectors: it stands still or follows the picture.
// Film grain changes nothing to that.
void appears(Gpu& gpu, FarMotion& motion) {
    struct Case { int zoom, dx; bool grain; };
    std::mt19937 random(3);
    for (const auto& [zoom,dx,grain] : {Case{1,0,false},Case{1,2,false},Case{1,8,false},Case{1,32,false},Case{2,20,false},Case{1,0,true},Case{1,8,true}}) {
        const int w = 1280*zoom, h = 720*zoom, left = 400*zoom, top = 200*zoom, right = 880*zoom, bottom = 520*zoom;
        const Pan pan(w,h,dx,0,1);
        const auto before = pan.at(0);
        auto open = pan.at(2);
        for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
            const int u = (x-left)/zoom, v = (y-top)/zoom, row = v%20, letter = (u/9*73+v/20*151)%97;
            const bool ink = row > 4 && row < 16 && letter > 14 && (letter>>(row/4)&1 ? u%9 < 2 : u%9 > 3 && row%4 < 2);
            auto* p = &open[4*(size_t(y)*w+x)];
            p[0] = p[1] = p[2] = uint8_t(ink ? 230 : 28);
        }
        const auto a = image(gpu,w,h,grain ? noisy(before,random) : before), b = image(gpu,w,h,grain ? noisy(open,random) : open);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w,h);
        size_t calm = 0, inside = 0, right_ = 0, outside = 0;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const auto& f = v[size_t(y)*w+x];
            const bool still = f.x == 0 && f.y == 0, follows = std::abs(f.x-dx) <= 1 && std::abs(f.y) <= 1;
            if (x >= left+16 && x < right-16 && y >= top+16 && y < bottom-16) { ++inside; calm += still || follows; }
            else if ((x < left-16 || x >= right+16 || y < top-16 || y >= bottom+16) && pan.visible(x,y)) {
                // An even sky looks the same a few pixels away.
                const int from = std::clamp(x+int(std::lround(f.x)),0,w-1), row = std::clamp(y+int(std::lround(f.y)),0,h-1);
                ++outside;
                right_ += dx || grain ? follows || off(before,open,4*(size_t(row)*w+from),4*(size_t(y)*w+x)) <= 8 : still;
            }
        }
        const double in = double(calm)/double(inside), out = double(right_)/double(outside);
        std::cout << std::format("a menu opens at {} x {}, pan {} px{}: {:.2f} % calm inside, {:.2f} % right around it\n",w,h,dx,grain ? " in film grain" : "",100*in,100*out);
        if (!dx && !grain) require(in == 1 && out == 1,"New content over a still picture moves");
        require(in > .98 && out > .98,"New content borrows vectors from elsewhere");
    }
}

// A list gets one more row, a bag one more slot. The ones beside it look the
// same, but they stayed where they were: the new one does not come from them.
void rows(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, left = 480, top = 240, before = 3;
    const Pan ground(w,h,0,0,1);
    struct Case { const char* name; int width, height, dx, dy; bool words; };
    for (const auto& c : {Case{"row",320,36,0,46,false},Case{"row of words",320,36,0,46,true},Case{"slot",72,72,80,0,false}}) for (int down : {1,2}) {
        const auto list = [&](int count) {
            auto p = ground.at(0);
            for (int k = 0; k < count; ++k) for (int y = 0; y < c.height; ++y) for (int x = 0; x < c.width; ++x) {
                const int edge = std::min({x,y,c.width-1-x,c.height-1-y}), letter = ((x-12)/9*73+k*151)%97;
                const bool ink = c.words && x >= 12 && x < 200 && y > 11 && y < 24 && letter > 14 && (letter>>((y-12)/3)&1 ? (x-12)%9 < 2 : (x-12)%9 > 3 && y%4 < 2);
                auto* q = &p[4*(size_t(top+k*c.dy+y)*w+left+k*c.dx+x)];
                q[0] = uint8_t(ink ? 235 : edge < 2 ? 200 : 38);
                q[1] = uint8_t(ink ? 235 : edge < 2 ? 170 : 42);
                q[2] = uint8_t(ink ? 235 : edge < 2 ? 90 : 52);
            }
            return p;
        };
        const auto a = image(gpu,w,h,list(before)), b = image(gpu,w,h,list(before+1));
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t moving = 0, near_ = 0;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const auto& f = v[size_t(y/down)*(w/down)+x/down];
            if (std::abs(f.x*down) < .5f && std::abs(f.y*down) < .5f) continue;
            const int u = x-left-before*c.dx, t = y-top-before*c.dy;
            ++(u >= 0 && u < c.width && t >= 0 && t < c.height ? moving : near_);
        }
        const double area = double(c.width)*c.height;
        std::cout << std::format("one more {} at 1/{}: {:.2f} % of it moves, and as much as {:.2f} % around it\n",c.name,down,100*moving/area,100*near_/area);
        require(moving < .02*area && near_ < .02*area,"A new row comes from the one beside it");
    }
}

// Gunfire, a lamp that blinks: light comes and goes in front of a wall. What it
// uncovers comes from nowhere, even if each tile looks like the next one. It
// stands still or follows the camera, like the wall.
void shots(Gpu& gpu, FarMotion& motion) {
    constexpr int size = 150, side = 2*size;
    std::mt19937 random(11);
    std::vector<int> tones(1000*1000);
    for (auto& tone : tones) tone = int(random()%1000);
    struct Case { int w, h, dx; };
    for (const auto& [w,h,dx] : {Case{1280,720,0},Case{1280,720,6},Case{2560,1440,20}}) for (bool tiles : {false,true}) for (int down : {1,2}) {
        const auto wall = [&](int offset) {
            Pixels p(size_t(w)*h*4,255);
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                const int i = tiles ? (x+offset)%96 : x+offset, j = tiles ? y%64 : y;
                const int tone = 40+(50*(tones[j/32*1000+i/32]+tones[j/8*1000+i/8])+20*tones[j/3*1000+i/3])/1000;
                for (int c = 0; c < 3; ++c) p[4*(size_t(y)*w+x)+c] = uint8_t(tone+10*c);
            }
            return p;
        };
        const auto light = [&](Pixels p, int shape) {
            for (int v = -size; v < size; ++v) for (int u = -size; u < size; ++u) {
                const double bright = std::clamp(1.6-std::hypot(u,v)/size*(1.6+.9*std::cos(5*std::atan2(v,u)+shape)),0.,1.);
                auto* q = &p[4*(size_t(h/2+v)*w+w/2+u)];
                for (int c = 0; c < 3; ++c) q[c] = uint8_t(std::lround(std::lerp(double(q[c]),255.-40*c,bright)));
            }
            return p;
        };
        size_t moving = 0;
        constexpr int shapes = 2;
        for (int shape = 0; shape < shapes; ++shape) {
            const auto before = image(gpu,w,h,wall(0)), lit = image(gpu,w,h,light(wall(dx),shape)), after = image(gpu,w,h,wall(2*dx));
            for (const auto& [a,b] : {std::pair{before.Get(),lit.Get()},std::pair{lit.Get(),after.Get()}}) {
                const auto v = search(gpu,motion,a,b,w/down,h/down);
                for (int y = (h/2-size)/down; y < (h/2+size)/down; ++y) for (int x = (w/2-size)/down; x < (w/2+size)/down; ++x) {
                    // In front of a wall that moves, a clear light follows either.
                    const auto& f = v[size_t(y)*(w/down)+x];
                    moving += std::abs(f.x*down-std::clamp(f.x*down,0.f,float(dx))) > 6 || std::abs(f.y*down) > 6;
                }
            }
        }
        const double share = double(moving)*down*down/(2.*shapes*side*side);
        std::cout << std::format("shots in front of {} in {} x {} at 1/{}, pan {} px: {:.3f} % of the lit area moves\n",tiles ? "tiles" : "a wall",w,h,down,dx,100*share);
        require(share < (tiles && dx ? .13 : .01),"Light that goes out moves the picture");
    }
}

// Aiming down the sights: the motion changes from cell to cell.
void zoom(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720;
    struct Case { double scale; int down; double least; };
    for (const auto& [scale,down,least] : {Case{1.03,1,.88},Case{1.03,2,.94},Case{1.08,1,.68},Case{1.08,2,.8}}) {
        const auto world = makeScene(w,h,1);
        Pixels after(size_t(w)*h*4,255);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const double u = (x+.5-w/2)/scale+w/2-.5, v = (y+.5-h/2)/scale+h/2-.5;
            const int i = int(u), j = int(v);
            for (int c = 0; c < 3; ++c) {
                const auto at = [&](int a, int b) { return double(world.rgba[4*(size_t(b)*w+a)+c]); };
                after[4*(size_t(y)*w+x)+c] = uint8_t(std::lround(std::lerp(std::lerp(at(i,j),at(i+1,j),u-i),std::lerp(at(i,j+1),at(i+1,j+1),u-i),v-j)));
            }
        }
        const auto a = image(gpu,w,h,Pixels(world.rgba.begin(),world.rgba.end())), b = image(gpu,w,h,after);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t right = 0;
        for (int y = 0; y < h/down; ++y) for (int x = 0; x < w/down; ++x) {
            const auto& f = v[size_t(y)*(w/down)+x];
            const double dx = ((x+.5)*down-w/2)*(1/scale-1), dy = ((y+.5)*down-h/2)*(1/scale-1);
            right += std::abs(f.x*down-dx) <= 1.5*down && std::abs(f.y*down-dy) <= 1.5*down;
        }
        const double share = double(right)*down*down/(double(w)*h);
        std::cout << std::format("zoom by {} at 1/{}: {:.2f} % of the vectors are right\n",scale,down,100*share);
        require(share > least,"A zoom stands still");
    }
}

// The colour that a pixel of the image in between takes from the current capture.
size_t carries(int w, int h, int x, int y, double dx, double dy) {
    return 4*(size_t(std::clamp(int(std::lround(y-dy/2)),0,h-1))*w+std::clamp(int(std::lround(x-dx/2)),0,w-1));
}
// What enters the picture has no place in the previous one. It takes the motion
// of the nearest cells that have, here of a ground that is closer than the rest,
// or that of the camera.
void borders(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, wide = w+200;
    struct Case { int down, dx, foot; unsigned hills, road; };
    for (const auto& c : {Case{1,-64,560,1,2},Case{2,-64,560,1,2},Case{2,-64,400,0,1}}) {
        const auto hills = makeScene(wide,h,c.hills), road = makeScene(wide,h,c.road);
        const auto draw = [&](int capture) {
            Pixels p(size_t(w)*h*4);
            for (int y = 0; y < h; ++y) {
                const int left = 100+(y < c.foot ? c.dx/2 : c.dx)*capture;
                std::memcpy(&p[4*size_t(y)*w],&(y < c.foot ? hills : road).rgba[4*(size_t(y)*wide+left)],size_t(w)*4);
            }
            return p;
        };
        const auto after = draw(1);
        const auto a = image(gpu,w,h,draw(0)), b = image(gpu,w,h,after);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/c.down,h/c.down);
        size_t wrong = 0, seen = 0;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const int dx = y < c.foot ? c.dx/2 : c.dx;
            if (std::abs(y-c.foot) < 24 || (x+dx/2 >= 0 && x+dx/2 < w)) continue;
            const auto& f = v[size_t(y/c.down)*(w/c.down)+x/c.down];
            ++seen;
            wrong += off(after,after,carries(w,h,x,y,f.x*c.down,f.y*c.down),carries(w,h,x,y,dx,0)) > 24;
        }
        const double share = double(wrong)/double(seen);
        std::cout << std::format("ground that enters at 1/{}, {} px: {:.2f} % wrong\n",c.down,c.dx,100*share);
        require(share < .03,"What enters the picture gets a strange motion");
    }
}
// What an object uncovers was hidden before. It may look like another place,
// but goes with the camera.
void uncovered(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, wide = w+200, left = 560, top = 200, across = 160, tall = 400, pan = 16;
    const auto world = makeScene(wide,h,2), object = makeScene(across,tall,1);
    for (int down : {1,2}) for (int dx : {-24,-48}) {
        const auto draw = [&](int capture) {
            Pixels p(size_t(w)*h*4);
            for (int y = 0; y < h; ++y) std::memcpy(&p[4*size_t(y)*w],&world.rgba[4*(size_t(y)*wide+100+pan*capture)],size_t(w)*4);
            for (int y = 0; y < tall; ++y) std::memcpy(&p[4*(size_t(y+top)*w+left-dx*capture)],&object.rgba[4*size_t(y)*across],size_t(across)*4);
            return p;
        };
        const auto after = draw(1);
        const auto a = image(gpu,w,h,draw(0)), b = image(gpu,w,h,after);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t wrong = 0, seen = 0;
        for (int y = top+8; y < top+tall-8; ++y) for (int x = left-100; x < left+across+100; ++x) {
            const int now = x-left+dx, before = x-left+pan;
            if ((now >= -10 && now < across+10) || before < 0 || before >= across) continue;
            const auto& f = v[size_t(y/down)*(w/down)+x/down];
            ++seen;
            wrong += off(after,after,carries(w,h,x,y,f.x*down,f.y*down),carries(w,h,x,y,pan,0)) > 24;
        }
        const double share = double(wrong)/double(seen);
        std::cout << std::format("uncovered at 1/{} by an object that moves {} px: {:.2f} % wrong\n",down,-dx,100*share);
        require(share < .43,"What an object uncovers stands still");
    }
}

// A panel with a few lines of text stays in its corner while the world goes by.
void corner(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720, left = 40, top = 40, right = 320, bottom = 200;
    for (int dx : {2,3,6,48}) {
        const Pan pan(w,h,dx,0,1);
        const auto draw = [&](int at) {
            auto p = pan.at(at);
            for (int y = top; y < bottom; ++y) for (int x = left; x < right; ++x) {
                const int u = x-left-16, v = y-top-16, letter = (u/9*73+v/40*151)%97;
                const bool ink = u >= 0 && v >= 0 && u < 180 && v%40 < 14 && letter > 14 && (letter>>(v%40/4)&1 ? u%9 < 2 : u%9 > 3 && v%4 < 2);
                auto* q = &p[4*(size_t(y)*w+x)];
                q[0] = uint8_t(ink ? 230 : 28); q[1] = uint8_t(ink ? 225 : 32); q[2] = uint8_t(ink ? 200 : 40);
            }
            return p;
        };
        const auto before = draw(0), after = draw(2);
        const auto a = image(gpu,w,h,before), b = image(gpu,w,h,after);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w,h);
        size_t wrong = 0; // The even parts may move, as long as nothing shows.
        for (int y = top+8; y < bottom-8; ++y) for (int x = left+8; x < right-8; ++x)
            for (const auto& [from,side] : {std::pair{&before,.5},std::pair{&after,-.5}}) {
                const auto& f = v[size_t(y)*w+x];
                const int u = std::clamp(x+int(std::lround(side*f.x)),0,w-1), t = std::clamp(y+int(std::lround(side*f.y)),0,h-1);
                if (off(*from,after,4*(size_t(t)*w+u),4*(size_t(y)*w+x)) > 32) { ++wrong; break; }
            }
        const double share = double(wrong)/double((bottom-top-16)*(right-left-16));
        std::cout << std::format("a panel in a corner, pan {} px: {:.2f} % of it changes\n",dx,100*share);
        require(share < .003,"A fixed panel follows the world");
    }
}

// An even band opens across the whole picture. Close to the border nothing
// contradicts a vector that comes from outside.
void band(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1920, h = 1080, top = 430, bottom = 650;
    for (int dx : {0,8}) {
        const Pan pan(w,h,dx,0,1);
        auto open = pan.at(2);
        for (size_t i = 4*size_t(top)*w; i < 4*size_t(bottom)*w; i += 4) open[i] = 200, open[i+1] = 150, open[i+2] = 40;
        const auto a = image(gpu,w,h,pan.at(0)), b = image(gpu,w,h,open);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w,h);
        size_t lost = 0;
        for (int y = top+16; y < bottom-16; ++y) for (int x = 0; x < w; ++x) {
            const auto& f = v[size_t(y)*w+x];
            lost += std::abs(f.y) > 1 || std::abs(f.x) > 1 && std::abs(f.x-dx) > 1;
        }
        const double share = double(lost)/(double(w)*(bottom-top-32));
        std::cout << std::format("a band opens across the picture, pan {} px: {:.3f} % of it moves\n",dx,100*share);
        require(share < .005,"New content comes from outside the picture");
    }
}

// Few things stand out from a night sky, each with a motion of its own. They
// have hardly any neighbours to confirm it.
void stars(Gpu& gpu, FarMotion& motion) {
    constexpr int w = 1280, h = 720;
    constexpr double scale = 1.03;
    struct Star { double x, y, radius, light; };
    std::vector<Star> stars(450);
    std::mt19937 random(9);
    const auto pick = [&](double from, double to) { return from+(to-from)*random()/4294967296.; };
    for (auto& s : stars) { s.x = pick(-w/2+30,w/2-30); s.y = pick(-h/2+30,h/2-30); s.radius = pick(1.,4.); s.light = pick(90,240); }
    const auto cover = [](const Star& s, double zoom, int x, int y) {
        return std::clamp(s.radius*zoom-std::hypot(x+.5-w/2-zoom*s.x,y+.5-h/2-zoom*s.y)+.5,0.,1.);
    };
    const auto around = [&](const Star& s, double zoom, auto&& visit) {
        const int cx = int(w/2+zoom*s.x), cy = int(h/2+zoom*s.y);
        for (int y = std::max(0,cy-7); y < std::min(h,cy+8); ++y) for (int x = std::max(0,cx-7); x < std::min(w,cx+8); ++x)
            if (const double ink = cover(s,zoom,x,y)) visit(x,y,ink);
    };
    const auto draw = [&](double zoom) {
        Pixels p(size_t(w)*h*4,255);
        for (size_t i = 0; i < p.size(); i += 4) p[i] = 6, p[i+1] = 7, p[i+2] = 14;
        for (const auto& s : stars) around(s,zoom,[&](int x, int y, double ink) {
            for (int c = 0; c < 3; ++c) { auto& q = p[4*(size_t(y)*w+x)+c]; q = uint8_t(std::lround(std::lerp(double(q),s.light,ink))); }
        });
        return image(gpu,w,h,p);
    };
    for (int down : {1,2}) {
        const auto a = draw(1), b = draw(scale);
        const auto v = search(gpu,motion,a.Get(),b.Get(),w/down,h/down);
        size_t right = 0, seen = 0;
        for (const auto& s : stars) around(s,scale,[&](int x, int y, double ink) {
            if (ink < .5) return;
            const auto& f = v[size_t(y/down)*(w/down)+x/down];
            const double dx = (x+.5-w/2)*(1/scale-1), dy = (y+.5-h/2)*(1/scale-1);
            ++seen;
            right += std::abs(f.x*down-dx) <= 1.5*down && std::abs(f.y*down-dy) <= 1.5*down;
        });
        const double share = double(right)/double(seen);
        std::cout << std::format("stars in a zoom at 1/{}: {:.2f} % of their pixels are right\n",down,100*share);
        require(share > .9,"Lonely details stand still");
    }
}

struct Guard {
    Gpu& gpu;
    OverlayGuard guard{gpu};
    Texture vectors(int w, int h, const std::function<Vector(int,int)>& at) {
        auto t = gpu.make(w,h,DXGI_FORMAT_R16G16_FLOAT);
        std::vector<uint16_t> v;
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
            for (float f : {at(x,y).x,at(x,y).y}) v.push_back(DirectX::PackedVector::XMConvertFloatToHalf(f));
        gpu.upload(t.Get(),{reinterpret_cast<const uint8_t*>(v.data()),v.size()*2});
        return t;
    }
    Pixels run(const Pan& pan, const Pixels& a, const Pixels& b, const Pixels& between, int down, bool after = false) {
        const Vector v{float(pan.dx)/down,float(pan.dy)/down};
        return run(pan.w,pan.h,vectors(pan.w/down,pan.h/down,[&](int,int) { return v; }),a,b,between,after);
    }
    // Without `after`, the first pair that the protection ever sees.
    Pixels run(int w, int h, const Texture& motion, const Pixels& a, const Pixels& b, const Pixels& between, bool after = false) {
        const auto previous = image(gpu,w,h,a), current = image(gpu,w,h,b), middle = image(gpu,w,h,between);
        if (!after) guard.forget();
        guard.record(gpu.begin(),{previous.Get(),current.Get()},previous.Get(),current.Get(),motion.Get(),middle.Get());
        gpu.finish();
        return gpu.read(middle.Get());
    }
};
// What a perfect interpolation makes of an overlay that it takes for picture:
// two pale copies, half a vector to each side, and nothing left in the middle.
Pixels carried(const Pan& pan, const Pixels& a, const Pixels& b, Pixels between) {
    const int half = pan.dx/2;
    for (int y = 0; y < pan.h; ++y) for (int x = half; x < pan.w-half; ++x) for (int c = 0; c < 3; ++c) {
        const auto row = size_t(y)*pan.w;
        between[4*(row+x)+c] = uint8_t((a[4*(row+x+half)+c]+b[4*(row+x-half)+c]+1)/2);
    }
    return between;
}
// Without an overlay, the protection leaves every bit of the midpoint alone.
void untouched(Guard& g) {
    constexpr int w = 1280, h = 720, step = 16;
    const Pan pan(w,h,step,0,1), down(w,h,0,step,1);
    Pixels bars(size_t(w)*h*4,255);
    for (size_t i = 0; i < bars.size(); i += 4) {
        const auto x = (i/4)%w;
        bars[i] = bars[i+1] = bars[i+2] = uint8_t(x%step < 5 ? 40+x%step*30 : 150+x%step*4);
    }
    const Pixels flat(size_t(w)*h*4,120);
    // Two walls of one colour, 120 pixels apart. The second one takes the place
    // of the first, while the vectors around them say 16 pixels.
    const auto walls = [](int first) {
        Pixels p(size_t(w)*h*4,60);
        for (size_t i = 0; i < p.size(); i += 4)
            for (int left : {first,first+120}) if (int(i/4%w) >= left && int(i/4%w) < left+30) p[i] = p[i+1] = p[i+2] = 200;
        return p;
    };
    struct Case { const char* name; const Pan* pan; Pixels before, after, between; };
    for (const auto& c : {Case{"horizontal pan",&pan,pan.at(0),pan.at(2),pan.at(1)},Case{"vertical pan",&down,down.at(0),down.at(2),down.at(1)},
                          Case{"pattern that slides by its period",&pan,bars,bars,bars},Case{"flat surface",&pan,flat,flat,flat},
                          Case{"wall in the place of another",&pan,walls(500),walls(380),walls(440)}}) {
        const auto result = g.run(*c.pan,c.before,c.after,c.between,1);
        size_t changed = 0;
        for (size_t i = 0; i < result.size(); i += 4) changed += !std::equal(&result[i],&result[i]+4,&c.between[i]);
        std::cout << std::format("{}: {} pixels changed\n",c.name,changed);
        require(!changed,"The protection touched a picture without overlay");
    }
}

void crosshair(Guard& g) {
    for (int down : {1,2}) for (int step : {6,16,40}) {
        Pan pan(1280,720,step,0,1);
        const auto truthWithout = pan.at(1);
        pan.overlay();
        const auto a = pan.at(0), b = pan.at(2), truth = pan.at(1);
        const auto between = carried(pan,a,b,truthWithout), result = g.run(pan,a,b,between,down);
        const auto errors = [&](const Pixels& p) {
            size_t lost = 0, copies = 0;
            for (size_t i = 0; i < p.size(); i += 4)
                (std::find(pan.ink.begin(),pan.ink.end(),i) != pan.ink.end() ? lost : copies) += off(p,truth,i) > 8;
            return std::pair{lost,copies};
        };
        const auto before = errors(between), after = errors(result);
        std::cout << std::format("crosshair at 1/{}, {} px: pixels lost {} -> {}, pale copies {} -> {}\n",down,step,
                                 before.first,after.first,before.second,after.second);
        require(before.first > pan.ink.size()/2 && before.second > pan.ink.size(),"The fixture no longer needs the protection");
        require(!after.first && after.second*10 <= before.second,"The crosshair is not protected");
    }
}

// Walking forward. The centre of the picture goes nowhere while everything
// around it moves, yet it is no overlay. A marker aside from the centre is one.
void walk(Guard& g) {
    constexpr int w = 1280, h = 720;
    constexpr double step = 1.08;
    // Grass: a small error shows at once.
    auto world = makeScene(w,h,1);
    std::mt19937 random(3);
    std::vector<int> blades((w/5+1)*(h/5+1));
    for (auto& blade : blades) blade = int(random()%110);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) for (int k = 0; k < 3; ++k)
        world.rgba[4*(size_t(y)*w+x)+k] = uint8_t(30+20*k+blades[size_t(y/5)*(w/5+1)+x/5]);
    const auto draw = [&](double scale) {
        Pixels p(size_t(w)*h*4,255);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const double u = (w-1)/2.+(x-(w-1)/2.)/scale, v = (h-1)/2.+(y-(h-1)/2.)/scale;
            const int i = std::min(int(u),w-2), j = std::min(int(v),h-2);
            for (int c = 0; c < 3; ++c) {
                const auto at = [&](int ox, int oy) { return double(world.rgba[4*(size_t(j+oy)*w+i+ox)+c]); };
                const double top = std::lerp(at(0,0),at(1,0),u-i), bottom = std::lerp(at(0,1),at(1,1),u-i);
                p[4*(size_t(y)*w+x)+c] = uint8_t(std::lround(std::lerp(top,bottom,v-j)));
            }
        }
        return p;
    };
    const auto motion = g.vectors(w,h,[&](int x, int y) {
        return Vector{float((x-(w-1)/2.)*(1/step-1)),float((y-(h-1)/2.)*(1/step-1))};
    });
    auto a = draw(1), b = draw(step), between = draw(std::sqrt(step));
    const auto result = g.run(w,h,motion,a,b,between);
    size_t changed = 0;
    for (size_t i = 0; i < result.size(); i += 4) changed += off(result,between,i) > 8;
    std::cout << std::format("walking forward: {:.3f} % of the picture changed\n",400.*double(changed)/double(result.size()));
    require(changed*4 < result.size()/1000,"The still centre of a zoom passes for overlay");
    std::vector<size_t> ink;
    for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) if (std::min(std::abs(x-10),std::abs(y-10)) < 2) ink.push_back(4*(size_t(200+y)*w+300+x));
    for (auto* p : {&a,&b}) for (auto i : ink) (*p)[i] = (*p)[i+1] = (*p)[i+2] = 255;
    const auto marked = g.run(w,h,motion,a,b,between);
    const auto lost = std::count_if(ink.begin(),ink.end(),[&](size_t i) { return marked[i] != 255; });
    std::cout << std::format("a marker while walking: {} pixels lost of {}\n",lost,ink.size());
    require(!lost,"A marker is lost while walking");
}

// Digits and a bar with strokes far wider than those of a crosshair. A turn
// that starts slowly leaves nothing to repair once it is fast.
void letters(Guard& g) {
    for (int down : {1,2}) for (const auto& steps : {std::vector{16},std::vector{40},std::vector{6,12,24,40}}) {
        for (size_t turn = 0; turn < steps.size(); ++turn) {
            Pan pan(1280,720,steps[turn],0,1);
            const auto without = pan.at(1);
            for (int digit = 0; digit < 3; ++digit) for (int y = 0; y < 42; ++y) for (int x = 0; x < 28; ++x)
                if (x < 8 || x >= 20 || y < 8 || y >= 34) pan.ink.push_back(4*(size_t(560+y)*pan.w+300+digit*40+x));
            for (int y = 0; y < 10; ++y) for (int x = 0; x < 160; ++x) pan.ink.push_back(4*(size_t(620+y)*pan.w+300+x));
            const auto a = pan.at(0), b = pan.at(2), truth = pan.at(1);
            const auto between = carried(pan,a,b,without), result = g.run(pan,a,b,between,down,turn > 0);
            const auto lost = [&](const Pixels& p) {
                return size_t(std::count_if(pan.ink.begin(),pan.ink.end(),[&](size_t i) { return off(p,truth,i) > 32; }));
            };
            const auto before = lost(between), after = lost(result), area = pan.ink.size();
            std::cout << std::format("digits and a bar at 1/{}, {} px, pair {}: pixels lost {} -> {} of {}\n",
                                     down,steps[turn],turn+1,before,after,area);
            if (steps[turn] < 16) continue;
            require(before > area/8,"The fixture no longer needs the protection");
            require(after*(turn ? 100 : 10) <= area,"Large text is not protected");
        }
    }
}

// An object crosses a still scene and hides nothing for long. The protection
// must not take it, or what it uncovers, for overlay.
void objects(Guard& g, FarMotion& motion) {
    constexpr int w = 1280, h = 720, half = 60;
    const Pan ground(w,h,0,0,1);
    const auto texture = makeScene(400,400,1);
    const auto draw = [&](int cx) {
        auto p = ground.at(0);
        for (int y = -half; y < half; ++y) for (int x = -half; x < half; ++x)
            std::memcpy(&p[4*(size_t(h/2+y)*w+cx+x)],&texture.rgba[4*(size_t(200+y)*400+200+x)],4);
        return p;
    };
    for (int step : {8,24,64}) {
        g.guard.forget();
        size_t changed = 0;
        for (int n = 0; n < 4; ++n) {
            const auto a = image(g.gpu,w,h,draw(400+n*step)), b = image(g.gpu,w,h,draw(400+(n+1)*step));
            const auto truth = draw(400+n*step+step/2);
            const auto middle = image(g.gpu,w,h,truth);
            auto* list = g.gpu.begin();
            auto* vectors = motion.record(list,a.Get(),b.Get(),w,h);
            g.guard.record(list,{a.Get(),b.Get()},a.Get(),b.Get(),vectors,middle.Get());
            g.gpu.finish();
            const auto result = g.gpu.read(middle.Get());
            for (size_t i = 0; i < result.size(); i += 4) changed += off(result,truth,i) > 32;
        }
        const double share = double(changed)/(4.*4*half*half);
        std::cout << std::format("object at {} px per capture: {:.2f} % of its area changed\n",step,100*share);
        require(share < .03,"The protection erases a moving object");
    }
}
}
int main() try {
    SetErrorMode(SEM_NOGPFAULTERRORBOX|SEM_FAILCRITICALERRORS);
    std::cout << std::unitbuf;
    Gpu gpu(false);
    FarMotion motion(gpu);
    pans(gpu,motion);
    fractions(gpu,motion);
    grain(gpu,motion);
    windows(gpu,motion);
    street(gpu,motion);
    poles(gpu,motion);
    posts(gpu,motion);
    water(gpu,motion);
    fade(gpu,motion);
    still(gpu,motion);
    panel(gpu,motion);
    appears(gpu,motion);
    rows(gpu,motion);
    corner(gpu,motion);
    band(gpu,motion);
    shots(gpu,motion);
    zoom(gpu,motion);
    borders(gpu,motion);
    uncovered(gpu,motion);
    stars(gpu,motion);
    Guard guard{gpu};
    untouched(guard);
    crosshair(guard);
    walk(guard);
    letters(guard);
    objects(guard,motion);
    for (const auto& call : {std::pair{0u,8u},std::pair{8u,0u}}) {
        auto t = gpu.make(16,16,rgba), other = gpu.make(16,16,rgba);
        try { motion.record(gpu.begin(),t.Get(),other.Get(),call.first,call.second); }
        catch (const std::invalid_argument&) { gpu.discard(); continue; }
        throw std::runtime_error("An empty field was accepted");
    }
    require(SUCCEEDED(gpu.device()->GetDeviceRemovedReason()),"GPU lost");
    std::cout << "PASS\n";
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
