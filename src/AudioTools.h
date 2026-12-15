#pragma once
// HERRAMIENTAS DE AUDIO de las pistas de audio (lo que suena en tiempo real): AUTOTUNE, COMB y VOCODER. Van después de
// lo que se graba y antes de los efectos de la pista, así que se oyen al grabar pero no se graban. (El LIMPIADOR DE
// CLICKS no está aquí: se aplica a los archivos, una vez, desde su ventana.)

#include "ToolsCore.h"

#include <array>
#include <memory>
#include <vector>

namespace gbastudio
{
// La altura que se oye (YIN, sobre la señal a 1/4 de su frecuencia). 0 si no hay una nota clara.
class PitchTracker
{
public:
    void prepare (double sampleRate);
    void reset();
    // Mete lo que suena (mono); cada pocos milisegundos vuelve a mirar. Devuelve la última altura (Hz, 0 = ninguna).
    float push (const float* mono, int n);
    float pitch() const { return hz; }

private:
    double rate = 48000.0;
    static constexpr int kDecim = 4, kWindow = 512, kHop = 64;
    std::array<float, kWindow> ring {};
    int pos = 0, sinceHop = 0, decimCount = 0;
    float decimSum = 0.0f;
    std::array<float, kWindow> diff {};
    float hz = 0.0f;
    void analyse();
};

// AUTOTUNE: la altura que se oye, la nota permitida más cercana y la voz movida hasta ella con PSOLA (trozos de un
// periodo de la nota, con su ventana, puestos más juntos o más separados): el tono exacto, el timbre de la voz se queda
// y tarda poco (~35 ms, que compensa el PDC).
class AutotuneDsp
{
public:
    void prepare (double sampleRate, int maxBlock);
    void reset();
    int latencySamples() const { return latency; }
    // amount, speed y root ya con su automatización.
    void process (float* l, float* r, int n, const AutotuneTool& tool, float amount, float speed, int root);
    float lastShift() const { return shift; }   // (semitonos que mueve ahora)
    float lastPitch() const { return tracker.pitch(); }
    float targetNote() const { return (float) target; }

private:
    PitchTracker tracker;
    double rate = 48000.0;
    int latency = 0;
    float shift = 0.0f;
    int target = -1;
    std::vector<float> mono;
    // PSOLA: lo que entra y lo que se va sumando para salir (anillos), en «tiempo de entrada» (muestras desde el
    // principio). Las marcas de análisis van cada periodo; los trozos se ponen cada periodo / proporción.
    static constexpr int kRing = 16384;
    std::array<std::vector<float>, 2> inRing, outRing;
    long long now = 0;          // las muestras que han entrado
    double nextSynth = 0.0;     // dónde va el siguiente trozo
    long long lastMark = 0;     // la última marca de análisis
    float period = 240.0f;      // (muestras) el periodo de ahora
    std::vector<float> window;  // (una ventana de Hann, para no calcularla cada vez)
    void addGrain (long long from, double at, int half, float gain);
};

class CombDsp
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (float* l, float* r, int n, float tune, float feedback, float damp, float mix);

private:
    double rate = 48000.0;
    std::array<std::vector<float>, 2> line;
    int pos = 0;
    std::array<float, 2> low {};
    float delay = 0.0f; // (muestras, suavizado: sin chasquidos al moverlo)
};

// VOCODER: la voz (modulador) en 16/24/32 bandas de 60 Hz a 15 kHz; cada banda le da su forma a lo mismo del portador
// (dos osciladores por nota, con su onda, brillo, filtro, tono y formante). Además: las eses (lo agudo cuando la voz no
// tiene tono) pasan como ruido y tal cual; los golpes rápidos (consonantes) dan un soplo de ruido; con VOCALES, unas
// resonancias siguen los formantes de lo que entra (una voz o un ritmo) y lo convierten en A, E, I, O, U. Seis zonas,
// filtros, paneo y ganancia a la salida. 4 LFOs y ENV (su amplitud) se mandan a cualquier mando.
class VocoderDsp
{
public:
    struct Note
    {
        int offset, pitch;
        float velocity;    // 0 = soltar; con «bend», los semitonos de su curva (PITCH, notas ligadas)
        bool bend = false;
    };
    static constexpr int kMaxBands = 32, kVoices = 8;
    void prepare (double sampleRate, int maxBlock);
    void reset();
    // params: los de la herramienta con su automatización (0..1, kNumVocParams). bpm y beat: para los LFOs al tempo.
    void process (float* l, float* r, int n, const VocoderTool& tool, const float* params, double bpm, double beat, bool playing,
                  const Note* notes, int numNotes);
    // Para verlo: lo que valen ahora los LFOs (-1..1), ENV (0..1), cada banda (0..1), las eses, los golpes y los formantes.
    float lfoNow (int i) const { return lfoOut[(size_t) i]; }
    float envNow() const { return envOut; }
    int bandCount() const { return bandsMade; }
    float bandNow (int b) const { return bandShow[(size_t) b]; }
    float unvoicedNow() const { return unvoiced; }
    float burstNow() const { return burst; }
    float formantNow (int k) const { return vowelHz[(size_t) k]; }
    // Lo que vale un mando con sus modulaciones (lo que suena), para dibujarlo.
    float modulated (int param) const { return now[(size_t) param]; }
    int heldVoices() const { int c = 0; for (const auto& v : voices) c += v.held ? 1 : 0; return c; }
    // (La nota que suena de verdad: con su curva de PITCH y su glide.)
    int heldPitch (int i) const { int c = 0; for (const auto& v : voices) if (v.held && c++ == i) return (int) std::lround (v.pitchNow + v.bendSemis); return -1; }

private:
    struct Biquad
    {
        float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void bandpass (double rate, double hz, double q);
        float run (float x)
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    struct Svf // (filtro de estado variable, TPT: paso bajo, banda y alto a la vez)
    {
        float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
        void set (double rate, double hz, double q);
        void run (float x, float& low, float& band, float& high);
    };
    struct Osc
    {
        float phase = 0.0f, bright = 0.0f;
        std::array<float, 7> spread {};      // (SUPER SAW) las otras sierras
        std::array<float, 1024> comb {};     // (COMB) su retardo
        int combPos = 0;
        float colour = 0.0f;                 // (RUIDO) su filtro
        Svf filter;
    };
    float oscSample (Osc& os, int type, float dt, float shape);
    struct Voice
    {
        int pitch = -1;
        float pitchNow = 60.0f; // (la que suena: en MONO se desliza hacia «pitch»)
        float bendSemis = 0.0f; // (su curva de PITCH: ligadas y curvas de la nota)
        float level = 0.0f, velocity = 0.0f;
        bool held = false;
        std::array<Osc, 2> osc {};
    };
    double rate = 48000.0;
    int bandsMade = 0;
    std::array<float, 2> formantMade { -1.0f, -1.0f };
    std::array<Biquad, kMaxBands> mod1, mod2;
    std::array<std::array<Biquad, kMaxBands>, 2> car1, car2;
    std::array<Biquad, kMaxBands> nz1, nz2; // (el ruido de eses, aliento y consonantes: su propio juego de bandas)
    // env: la energía de cada banda de la voz (suavizada); carEnv y noiseEnv: la del portador y la del ruido en esa banda.
    // Con ellas, el nivel: lo que sale suma la misma energía que lo que entra (con cualquier onda, nota o número de
    // bandas), sin cambiar el color del portador (BRILLO, CORTE...).
    std::array<float, kMaxBands> env {}, carEnv {}, noiseEnv {}, bandHz {}, bandShow {};
    std::array<Voice, kVoices> voices {};
    std::array<float, kNumVocParams> now {};
    // Las eses, los golpes y las vocales.
    float hpState = 0.0f, hpPrev = 0.0f, unvoiced = 0.0f, fastEnv = 0.0f, slowEnv = 0.0f, burst = 0.0f;
    float gateEnv = 0.0f, gateGain = 0.0f; // PUERTA: con la voz callada, el sinte calla de verdad (nada que suba un efecto detrás)
    float burstNowLevel = 0.0f;            // (el soplo de las consonantes, entrando en ~1 ms: sin chasquido)
    float vowelPow = 0.0f, plainPow = 0.0f, vowelMatch = 1.0f; // VOCALES: su camino, al mismo nivel que sin ellas
    // Los mandos que tocan el volumen, en rampa (sin escalones: sin clicks al moverlos o modularlos).
    float smOut = -1.0f, smSynth = 1.0f, smVoice = 0.0f, smPanL = 1.0f, smPanR = 1.0f, smVowels = 0.0f;
    std::array<float, 2> smLevel {};
    std::array<Svf, 3> vowelFilter;
    std::array<float, 3> vowelHz { 500.0f, 1500.0f, 2500.0f };
    // La salida.
    std::array<Svf, 2> highPass, lowPass;
    // LFOs y ENV.
    std::array<double, kVocLfos> lfoPhase {};
    std::array<float, kVocLfos> lfoOut {}, lfoHold {}, lfoPrevHold {};
    float envOut = 0.0f;
    unsigned noiseSeed = 22222u, lfoSeed = 777u;
    float random01() { lfoSeed = lfoSeed * 1664525u + 1013904223u; return (float) (lfoSeed >> 8) / 16777216.0f; }
    void design (int bands);
    void designCarrier (int which, float formantSemis);
    void noteOn (int pitch, float velocity, const VocoderTool& tool);
    void noteOff (int pitch, const VocoderTool& tool);
    std::vector<int> monoStack; // (MONO) las pulsadas, por orden: suena la última
    std::array<float, 128> pendingBend {}; // (la curva de cada nota: llega justo antes de que empiece)
    void bendNote (int pitch, float semis);
    unsigned voiceAge = 0;      // (POLI) para robar la más vieja si no hay sitio
    std::array<unsigned, kVoices> bornAt {};
};

// Cómo suena cada mando del vocoder (de su 0..1).
namespace vocmap
{
inline float semis (float v) { return std::round ((v - 0.5f) * 48.0f); }        // TONO: ±24 semitonos
inline float cents (float v) { return (v - 0.5f) * 200.0f; }                     // FINO: ±100 cents
inline float formant (float v) { return (v - 0.5f) * 24.0f; }                    // FORMANTE: ±12 semitonos
inline float brightHz (float v) { return 300.0f * std::pow (66.0f, v); }         // BRILLO: 300 Hz .. 20 kHz
inline float cutHz (float v) { return 40.0f * std::pow (450.0f, v); }            // CORTE: 40 Hz .. 18 kHz
inline float attackMs (float v) { return 0.2f * std::pow (150.0f, v); }          // ATAQUE: 0,2 .. 30 ms
inline float releaseMs (float v) { return 5.0f * std::pow (80.0f, v); }          // CAÍDA: 5 .. 400 ms
inline float zoneDb (float v) { return (v - 0.5f) * 24.0f; }                     // ZONAS: ±12 dB
inline float highPassHz (float v) { return 20.0f * std::pow (100.0f, v); }       // PASO ALTO: 20 Hz .. 2 kHz
inline float lowPassHz (float v) { return 500.0f * std::pow (40.0f, v); }        // PASO BAJO: 500 Hz .. 20 kHz
inline float gainDb (float v) { return (v - 0.5f) * 24.0f; }                     // GANANCIA: ±12 dB
inline float lfoHz (float v) { return 0.02f * std::pow (1000.0f, v); }           // LFO libre: 0,02 .. 20 Hz
inline float glideMs (float v) { return v < 0.01f ? 0.0f : 5.0f * std::pow (120.0f, v); } // GLIDE: 0 .. 600 ms
inline double lfoBeats (float v)                                                 // LFO al tempo: de 4 compases a 1/32
{
    static const double list[] = { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
    return list[std::clamp ((int) std::lround (v * 7.0f), 0, 7)];
}
} // namespace vocmap

// LIMPIAR CLICKS (una vez, sobre el sonido entero): busca saltos que la onda no puede dar por sí sola (lo que se aparta
// mucho de seguir la línea de las dos muestras de antes, comparado con lo normal alrededor) y rehace la onda por encima
// (una curva desde dos muestras antes hasta dos después). Sensibilidad 0..1: más alta, encuentra más. Devuelve cuántos.
int repairClicks (float* const* channels, int numChannels, long long numSamples, double rate, float sensitivity);

// Las escalas para rellenar las notas permitidas del AUTOTUNE (intervalos desde la tónica, bit k = k semitonos).
struct AutotuneScale { const char* name; std::uint16_t mask; };
const std::vector<AutotuneScale>& autotuneScales();
} // namespace gbastudio
