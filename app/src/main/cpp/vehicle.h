// Chalne wali gaadi (abhi sirf practice mode). Android se azad.
#pragma once
#include <algorithm>
#include <cmath>

struct Vehicle {
    float x, z, heading; int kind;  // 0 hypercar, 1 sports sedan
    float speed = 0, slide = 0, fuel = 100, nitro = 100, hp = 100;
    bool braking = false, boosting = false;
    float wheel = 0, spin = 0, pitch = 0, pitchV = 0, roll = 0, rollV = 0;  // steering, pahiya, suspension

    // throttle -1..1, steer -1..1 (daayein +). blocked(x, z) = wahan takkar hai
    template <class Blocked> void drive(float dt, float throttle, float steer, bool boost, bool hand, Blocked blocked) {
        const float before = speed;
        wheel += (steer - wheel) * std::min(1.0f, dt * 7);  // steering dheere ghoomta hai
        steer = wheel;
        const bool alive = hp > 0 && fuel > 0;
        if (!alive) { throttle = 0; boost = false; }
        boosting = boost && nitro > 0 && throttle >= 0;
        nitro = std::max(0.0f, std::min(100.0f, nitro + (boosting ? -30 : 6) * dt));
        const float top = (kind == 0 ? 24.0f : 20.0f) * (boosting ? 1.45f : 1.0f), power = kind == 0 ? 13.0f : 10.0f;
        braking = (throttle < -0.1f && speed > 0.5f) || hand;
        if (boosting) speed += power * 1.8f * dt;
        else if (throttle > 0.1f) speed += power * throttle * dt;
        else if (throttle < -0.1f) speed += (speed > 0 ? 26.0f : 7.0f) * throttle * dt;  // brake, phir reverse
        speed -= speed * (hand ? 1.4f : 0.35f) * dt;
        speed = std::max(-7.0f, std::min(top, speed));
        if (std::fabs(speed) < 0.15f && std::fabs(throttle) < 0.1f) speed = 0;
        fuel = std::max(0.0f, fuel - (std::fabs(throttle) * 0.9f + (boosting ? 1.2f : 0)) * dt);
        // heading badhne par gaadi baayein mudti hai, isliye minus
        const float grip = std::max(-1.0f, std::min(1.0f, speed / 7));
        const float turn = -steer * grip * (hand ? 2.8f : 1.7f) * dt;
        heading += turn;
        // drift: handbrake me gaadi purani disha me phisalti hai
        slide += turn * (hand ? 0.9f : 0.2f);
        slide *= std::max(0.0f, 1 - (hand ? 1.2f : 6.0f) * dt);
        slide = std::max(-0.8f, std::min(0.8f, slide));
        const float way = heading - slide, nx = x + std::sin(way) * speed * dt, nz = z + std::cos(way) * speed * dt;
        bool hit = false;
        for (float along : {-1.5f, 0.0f, 1.5f})
            hit |= blocked(nx + std::sin(heading) * along, nz + std::cos(heading) * along);
        if (hit) {
            if (std::fabs(speed) > 6) hp = std::max(0.0f, hp - (std::fabs(speed) - 6) * 2.5f);
            speed *= -0.25f;
            heading -= turn;
        } else { x = nx; z = nz; }
        spin += speed * dt / 0.39f;
        // spring + damper: gas par naak uthti, brake par jhukti, mod par body jhukti hai
        const float gx = (speed - before) / std::max(dt, 0.001f), side = steer * std::max(-1.0f, std::min(1.0f, speed / 12));
        auto spring = [&](float& at, float& vel, float target) {
            for (float left = dt; left > 0; left -= 0.01f) {
                const float h = std::min(left, 0.01f);
                vel += ((target - at) * 90 - vel * 9) * h;
                at += vel * h;
            }
        };
        spring(pitch, pitchV, std::max(-0.07f, std::min(0.07f, -gx * 0.003f)));
        spring(roll, rollV, side * 0.07f);
    }
};
