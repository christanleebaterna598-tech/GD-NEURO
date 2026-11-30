#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <unordered_map>

namespace gdneuro {

// Small tabular Q-learning core. Live game observation and jump input
// are not connected yet. Action 0 = wait, action 1 = jump.
class Brain {
public:
    struct Decision {
        int action = 0;
        bool exploring = false;
    };

    Decision choose(std::uint32_t state) {
        auto& values = q_[state];
        std::uniform_real_distribution<float> chance(0.f, 1.f);

        if (chance(rng_) < epsilon_) {
            std::uniform_int_distribution<int> action(0, 1);
            return { action(rng_), true };
        }

        return { values[1] > values[0] ? 1 : 0, false };
    }

    void learn(std::uint32_t state, int action, float reward,
               std::uint32_t nextState, bool terminal) {
        action = std::clamp(action, 0, 1);
        auto& current = q_[state];
        auto& next = q_[nextState];

        const float future = terminal ? 0.f : std::max(next[0], next[1]);
        current[action] += alpha_ *
            (reward + gamma_ * future - current[action]);

        if (terminal) {
            epsilon_ = std::max(0.05f, epsilon_ * 0.995f);
        }
    }

    float explorationRate() const { return epsilon_; }
    std::size_t knownStates() const { return q_.size(); }

private:
    std::unordered_map<std::uint32_t, std::array<float, 2>> q_;
    std::mt19937 rng_{ std::random_device{}() };
    float alpha_ = 0.15f;
    float gamma_ = 0.90f;
    float epsilon_ = 1.0f;
};

} // namespace gdneuro
