// El RADAR sin Rack: recibe reloj, reinicio y disparos, muestra a muestra, y dice que golpes suenan.
#pragma once
#include "Common.h"

namespace waaah
{
// Lo que lee el audio: las secuencias ya calculadas (cada golpe, su sitio en la vuelta), ordenadas.
struct RadarHit
{
    double at = 0.0;
    int count = 0;
    int pitch[kRadarMaxChord] {};
    float velocity = 0.8f;
    unsigned outs = 1u;
};
struct RadarPattern
{
    std::vector<std::vector<RadarHit>> sequences;
    std::vector<RadarChainItem> chain;
    RadarOrder order = RadarOrder::Forward;
    bool chainOn = true;
    int edit = 0;

    static RadarPattern* make (const Radar& r)
    {
        auto* p = new RadarPattern;
        p->chain = r.chain; p->order = r.order; p->chainOn = r.chainOn; p->edit = r.edit;
        for (const auto& seq : r.sequences)
        {
            std::vector<RadarHit> hits;
            for (const auto& s : seq.shapes)
            {
                double c[kRadarMaxCorners];
                const int n = radarCorners (s, c);
                for (int i = 0; i < n; ++i)
                {
                    RadarHit h;
                    h.at = std::round (c[i] * 1.0e6) / 1.0e6; // (el giro va en float: que lo de arriba sea 0 justo)
                    if (h.at >= 1.0) h.at = 0.0;
                    h.count = radarShapePitches (s, h.pitch);
                    h.velocity = std::clamp (s.velocity, 0.02f, 1.0f);
                    h.outs = s.outs;
                    hits.push_back (h);
                }
            }
            std::stable_sort (hits.begin(), hits.end(), [] (const RadarHit& a, const RadarHit& b) { return a.at < b.at; });
            p->sequences.push_back (std::move (hits));
        }
        return p;
    }
    int sequenceAt (long long turn, int forced) const
    {
        const int n = (int) sequences.size();
        if (forced >= 0)
            return std::min (forced, n - 1);
        const int item = gbastudio::chainItemAt (chain, order, chainOn, turn);
        if (item < 0)
            return std::clamp (edit, 0, n - 1);
        const int s = chain[(size_t) item].sequence - 1;
        return s >= 0 && s < n ? s : -1;
    }
};

struct RadarInputs
{
    bool clockConnected = false, clock = false, reset = false, trigConnected = false, trig = false, run = true;
    int pulsesPerBeat = 1;
    double beats = 4.0, seconds = 2.0; // lo que dura la vuelta (con reloj / sin reloj)
    float gate = 0.06f;                // parte de la vuelta
    int sequence = -1;                 // -1: la que diga la cadena o la que se ve
    int polyVoices = 8;
};

struct RadarEngine : OutBank
{
    std::atomic<float> phase { 0.0f };
    std::atomic<int> playing { -1 }, chainPos { -1 };
    BeatClock clock;
    Handoff<RadarPattern> patterns;
    void publish (const Radar& r) { patterns.publish (RadarPattern::make (r)); }

    void process (double dt, const RadarInputs& in)
    {
        tickOuts (dt);
        patterns.take();
        const auto* pattern = patterns.now;
        clock.process (dt, in.clockConnected, in.clock, in.reset, in.run, in.pulsesPerBeat);
        if (clock.changed)
        {
            free = 0.0;
            oneActive = false;
        }
        if (in.reset)
        {
            free = 0.0;
            oneTurn = -1;
            oneActive = false;
        }
        const double beats = std::max (0.25, in.beats);
        const double turnSeconds = in.clockConnected ? beats * clock.beatSeconds (in.pulsesPerBeat) : std::max (kRadarMinTurnSeconds, in.seconds);
        double p0 = 0.0, p1 = 0.0;
        if (in.trigConnected)
        {
            // TRIG enchufado: cada disparo da una vuelta entera y se para arriba.
            if (in.trig)
            {
                ++oneTurn;
                one = 0.0;
                oneActive = true;
            }
            p0 = p1 = std::max (0LL, oneTurn) + one;
            if (oneActive && in.run)
            {
                one += dt / turnSeconds;
                if (one >= 1.0)
                {
                    oneActive = false;
                    one = 1.0;
                }
                p1 = oneTurn + one;
                if (! oneActive)
                    one = 0.0;
            }
        }
        else if (in.clockConnected)
        {
            p0 = clock.from / beats;
            p1 = clock.to / beats;
        }
        else
        {
            p0 = p1 = free;
            if (in.run)
                p1 = free = free + dt / turnSeconds;
        }

        const long long turn = (long long) std::floor (p0);
        phase.store ((float) (p0 - std::floor (p0)), std::memory_order_relaxed);
        if (pattern == nullptr || pattern->sequences.empty())
            return;
        playing.store (pattern->sequenceAt (turn, in.sequence), std::memory_order_relaxed);
        chainPos.store (in.sequence >= 0 ? -1 : gbastudio::chainItemAt (pattern->chain, pattern->order, pattern->chainOn, turn), std::memory_order_relaxed);
        if (p1 <= p0)
            return;
        const double gateTime = std::max (0.001, std::clamp ((double) in.gate, 0.005, 1.0) * turnSeconds);
        for (double t = std::floor (p0); t < p1; t += 1.0)
        {
            if (t >= p0)
                turnPulse = 0.001;
            const int s = pattern->sequenceAt ((long long) t, in.sequence);
            if (s < 0)
                continue;
            const auto& hits = pattern->sequences[(size_t) s];
            auto it = std::lower_bound (hits.begin(), hits.end(), p0 - t, [] (const RadarHit& h, double v) { return h.at < v; });
            for (; it != hits.end() && t + it->at < p1; ++it)
                play (it->pitch, it->count, it->velocity, it->outs, gateTime, in.polyVoices);
        }
    }

private:
    long long oneTurn = -1;
    double free = 0.0, one = 0.0;
    bool oneActive = false;
};
} // namespace waaah
