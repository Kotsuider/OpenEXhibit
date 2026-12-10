#pragma once
#include "camera.h"
#include <array>
namespace OpenEXhibit {
struct HandycamState {
    bool active{false},exiting{false},alternating{false},retargeting{false};
    std::array<int32_t,17> config{};
    CameraRect initial,bounds,current,from,to;
    float scaleX{1},scaleY{1};
    uint32_t randomState{0x6d2b79f5},duration{1};
    uint64_t elapsed{0},pending{0};
    int mode{0},sourceId{-1},blendFromId{-1};
    uint32_t blendElapsed{0},blendDuration{0};
};
class Handycam {
public:
    HandycamState state;
    void enter(const std::array<int32_t,17>& values,int sourceId,int logicalW,int logicalH,int sourceW,int sourceH);
    void control(const std::array<int32_t,19>& values);
    void update(uint32_t delta);
    void leave();
    void clear() { state={}; }
private:
    uint32_t random();
    int range(int low,int high);
    void chooseSegment();
};
}
