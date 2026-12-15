// LA ORBITA sin Rack: la fisica de DAWAAAH! (SongPlayer.cpp) en pasos de 1 ms, con su cadena y sus 8 salidas.
#pragma once
#include "Common.h"

namespace waaah
{
struct OrbitInputs
{
    bool clockConnected = false, clock = false, reset = false, run = true;
    int pulsesPerBeat = 1;
    double beats = 4.0, seconds = 2.0; // lo que dura cada trozo de la cadena
    float speed = 1.0f, sun = 1.0f, bounce = 0.9f, gate = 0.12f;
    int sequence = -1;
    int polyVoices = 8;
};

struct OrbitEngine : OutBank
{
    struct Body { int id = 0; double x = 0, y = 0, vx = 0, vy = 0, cooldown = 0; unsigned hits = 0; };
    // Para la pantalla.
    struct View
    {
        std::array<std::atomic<float>, kOrbitMaxBalls> x {}, y {};
        std::array<std::atomic<int>, kOrbitMaxBalls> id {};
        std::array<std::atomic<unsigned>, kOrbitMaxBalls> hits {};
        std::atomic<int> count { 0 };
    } view;
    std::atomic<int> playing { -1 }, chainPos { -1 };
    BeatClock clock;
    Handoff<OrbitSystem> systems;
    void publish (const OrbitSystem& o) { systems.publish (new OrbitSystem (o)); }

    std::array<Body, kOrbitMaxBalls> bodies;
    int count = 0;

    void process (double dt, const OrbitInputs& in)
    {
        tickOuts (dt);
        const auto* before = systems.now;
        systems.take();
        bool fresh = systems.now != before;
        const auto* orbit = systems.now;
        clock.process (dt, in.clockConnected, in.clock, in.reset, in.run, in.pulsesPerBeat);
        if (in.reset || clock.changed)
        {
            free = 0.0;
            turnWas = pulsed = -1;
            if (in.reset) // todas vuelven a donde se lanzaron
                count = 0, fresh = true;
        }
        if (orbit == nullptr)
            return;
        if (! in.clockConnected && in.run)
            free += dt / std::max (0.05, in.seconds);
        // El trozo de la cadena por donde va; al cambiar de trozo, todas empiezan de nuevo.
        const double at = in.clockConnected ? clock.to / std::max (0.25, in.beats) : free;
        const long long turn = (long long) std::floor (at);
        if (turn != turnWas)
        {
            turnWas = turn;
            fresh = true;
        }
        if (turn != pulsed && in.run && (! in.clockConnected || clock.to > clock.from))
        {
            pulsed = turn;
            turnPulse = 0.001;
        }
        if (in.sequence != sequenceWas)
        {
            sequenceWas = in.sequence;
            fresh = true;
        }
        if (fresh)
        {
            const int sequences = (int) orbit->sequences.size();
            const int item = in.sequence >= 0 ? -1 : orbit->chainItemAt (turn);
            const int seq = in.sequence >= 0 ? std::min (in.sequence, sequences - 1) : orbit->sequenceAt (turn);
            if (item != itemNow || seq != seqNow)
            {
                itemNow = item;
                seqNow = seq;
                count = 0;
            }
            playing.store (seqNow, std::memory_order_relaxed);
            chainPos.store (itemNow, std::memory_order_relaxed);
            syncBalls (*orbit);
        }
        pending += in.run ? dt : 0.0;
        if (pending >= 0.001)
        {
            pending -= 0.001;
            step (in);
            show();
        }
        else if (fresh)
            show();
    }

private:
    std::array<const OrbitBall*, kOrbitMaxBalls> spec {};
    double free = 0.0, pending = 0.0;
    long long turnWas = -1, pulsed = -1;
    int itemNow = -2, seqNow = -2, sequenceWas = -1;

    // Las bolitas de la secuencia que suena: las nuevas entran donde se lanzaron; las que ya no estan, fuera.
    void syncBalls (const OrbitSystem& orbit)
    {
        static const std::vector<OrbitBall> none;
        const auto& balls = seqNow >= 0 && seqNow < (int) orbit.sequences.size() ? orbit.sequences[(size_t) seqNow].balls : none;
        auto find = [&] (int id) -> const OrbitBall* {
            for (const auto& b : balls)
                if (b.id == id)
                    return &b;
            return nullptr;
        };
        for (int i = 0; i < count;)
            if (find (bodies[(size_t) i].id) != nullptr)
                ++i;
            else
                bodies[(size_t) i] = bodies[(size_t) --count];
        for (const auto& b : balls)
        {
            bool known = false;
            for (int i = 0; i < count && ! known; ++i)
                known = bodies[(size_t) i].id == b.id;
            if (! known && count < kOrbitMaxBalls)
                bodies[(size_t) count++] = { b.id, b.x, b.y, b.vx, b.vy, 0.0, 0 };
        }
        for (int i = 0; i < count; ++i)
            spec[(size_t) i] = find (bodies[(size_t) i].id);
    }
    void sound (const OrbitBall& ball, float strength, const OrbitInputs& in)
    {
        if (ball.silent)
            return;
        int pitches[kRadarMaxChord];
        const int n = radarShapePitches (ball.sound, pitches);
        play (pitches, n, std::clamp (ball.sound.velocity * strength, 0.05f, 1.0f), ball.sound.outs, std::clamp ((double) in.gate, 0.002, 4.0), in.polyVoices);
    }
    void step (const OrbitInputs& in)
    {
        const double dt = 0.001 * std::clamp ((double) in.speed, 0.02, 8.0);
        const double sunGM = 0.5 * std::clamp ((double) in.sun, 0.0, 4.0), bounce = std::clamp ((double) in.bounce, 0.0, 1.0);
        constexpr double minBounce = 0.3; // (lo minimo con que sale de un rebote: nunca se quedan pegadas)
        double pace[kOrbitMaxBalls], mass[kOrbitMaxBalls], radius[kOrbitMaxBalls], fastest = 0.0;
        for (int i = 0; i < count; ++i)
        {
            const auto& a = bodies[(size_t) i];
            pace[i] = std::clamp ((double) spec[(size_t) i]->speed, 0.1, 4.0);
            mass[i] = std::clamp ((double) spec[(size_t) i]->mass, 0.1, 10.0);
            radius[i] = orbitBallRadius (spec[(size_t) i]->mass);
            fastest = std::max (fastest, std::sqrt (a.vx * a.vx + a.vy * a.vy) * pace[i]);
        }
        const int subs = std::clamp ((int) std::ceil (fastest * dt / 0.003), 1, 24);
        const double h = dt / subs;
        for (int sub = 0; sub < subs; ++sub)
        {
            // Gravedad: la del sol y la de las demas bolitas (suavizada de cerca).
            for (int i = 0; i < count; ++i)
            {
                auto& a = bodies[(size_t) i];
                const double r2 = std::max (1.0e-4, a.x * a.x + a.y * a.y), r = std::sqrt (r2);
                double ax = -sunGM * a.x / (r2 * r), ay = -sunGM * a.y / (r2 * r);
                for (int j = 0; j < count; ++j)
                    if (j != i)
                    {
                        const auto& b = bodies[(size_t) j];
                        const double dx = b.x - a.x, dy = b.y - a.y, dd = dx * dx + dy * dy, d2 = dd + 0.05 * 0.05;
                        const double near = std::clamp ((std::sqrt (dd) - radius[i] - radius[j]) / 0.15, 0.0, 1.0);
                        const double f = near * 0.006 * mass[j] / (d2 * std::sqrt (d2));
                        ax += f * dx;
                        ay += f * dy;
                    }
                a.vx += ax * h * pace[i];
                a.vy += ay * h * pace[i];
                const double speed = std::sqrt (a.vx * a.vx + a.vy * a.vy);
                if (speed > 8.0)
                {
                    a.vx *= 8.0 / speed;
                    a.vy *= 8.0 / speed;
                }
            }
            for (int i = 0; i < count; ++i)
            {
                auto& a = bodies[(size_t) i];
                a.x += a.vx * h * pace[i];
                a.y += a.vy * h * pace[i];
                a.cooldown = std::max (0.0, a.cooldown - 0.001 / subs);
                // Al sol no se llega, y del sistema no se sale: rebotan.
                const double r = std::max (1.0e-6, std::sqrt (a.x * a.x + a.y * a.y));
                const double nx = a.x / r, ny = a.y / r, inner = kOrbitSunRadius + radius[i], outer = 1.0 - radius[i];
                if (r >= inner && r <= outer)
                    continue;
                const bool sun = r < inner;
                a.x = nx * (sun ? inner : outer);
                a.y = ny * (sun ? inner : outer);
                const double vr = (a.vx * nx + a.vy * ny) * pace[i];
                const double sunKick = inner < 0.35 ? std::sqrt (2.0 * sunGM * (1.0 / inner - 1.0 / 0.35)) : 0.0;
                const double give = std::clamp (bounce * (1.15 - 0.35 * std::log10 (mass[i] / 0.1)), 0.0, 1.0);
                const double away = sun ? std::max ({ give * std::abs (vr), minBounce, sunKick }) : std::max (give * std::abs (vr), minBounce);
                const double hit = sun ? -vr : vr;
                if (hit > 0.15 && a.cooldown <= 0.0)
                {
                    sound (*spec[(size_t) i], (float) std::clamp (0.35 + hit * 0.5, 0.35, 1.0), in);
                    ++a.hits;
                    a.cooldown = 0.04;
                }
                if ((sun && vr < away) || (! sun && vr > -away))
                {
                    const double want = sun ? away : -away;
                    a.vx += (want - vr) / pace[i] * nx;
                    a.vy += (want - vr) / pace[i] * ny;
                }
            }
            // Choques entre bolitas: rebotan segun sus masas y, cada una, su golpe.
            for (int i = 0; i < count; ++i)
                for (int j = i + 1; j < count; ++j)
                {
                    auto& a = bodies[(size_t) i];
                    auto& b = bodies[(size_t) j];
                    const double dx = b.x - a.x, dy = b.y - a.y, d = std::sqrt (dx * dx + dy * dy), minD = radius[i] + radius[j];
                    if (d >= minD)
                        continue;
                    const double nx = d > 1.0e-9 ? dx / d : 1.0, ny = d > 1.0e-9 ? dy / d : 0.0;
                    const double push = (minD - d) / (mass[i] + mass[j]);
                    a.x -= nx * push * mass[j];
                    a.y -= ny * push * mass[j];
                    b.x += nx * push * mass[i];
                    b.y += ny * push * mass[i];
                    const double vn = (b.vx * pace[j] - a.vx * pace[i]) * nx + (b.vy * pace[j] - a.vy * pace[i]) * ny;
                    const double apart = std::max (bounce * std::max (0.0, -vn), minBounce);
                    if (vn < apart)
                    {
                        const double impulse = (apart - vn) / (1.0 / mass[i] + 1.0 / mass[j]);
                        a.vx -= impulse / mass[i] * nx / pace[i];
                        a.vy -= impulse / mass[i] * ny / pace[i];
                        b.vx += impulse / mass[j] * nx / pace[j];
                        b.vy += impulse / mass[j] * ny / pace[j];
                    }
                    if (vn < 0.0 && a.cooldown <= 0.0 && b.cooldown <= 0.0)
                    {
                        const float strength = (float) std::clamp (0.35 + std::abs (vn) * 0.5, 0.35, 1.0);
                        sound (*spec[(size_t) i], strength, in);
                        sound (*spec[(size_t) j], strength, in);
                        ++a.hits;
                        ++b.hits;
                    }
                    if (vn < 0.0)
                        a.cooldown = b.cooldown = 0.04;
                }
        }
    }
    void show()
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& b = bodies[(size_t) i];
            view.x[(size_t) i].store ((float) b.x, std::memory_order_relaxed);
            view.y[(size_t) i].store ((float) b.y, std::memory_order_relaxed);
            view.id[(size_t) i].store (b.id, std::memory_order_relaxed);
            view.hits[(size_t) i].store (b.hits, std::memory_order_relaxed);
        }
        view.count.store (count, std::memory_order_release);
    }
};
} // namespace waaah
