#pragma once
#include "DspTypes.h"
#include <memory>

namespace mc {
class Engine {
    struct Rack;
    std::unique_ptr<Rack> rack;
public:
    Engine();
    ~Engine();
    void prepare(double sampleRate);
    void reset() noexcept;
    void process(float* left, float* right, int frames, const Settings& settings) noexcept;
};
}
