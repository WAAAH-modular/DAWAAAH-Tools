#pragma once
// Copiado de DAWAAAH! (Source/dsp/Song.h): ORBITA, OSCILOSCOPIO, ARPEGIADOR, REBOTES, AUTOTUNE, COMB y VOCODER.
// Cambios: BounceBall::colour y BounceBall::outs (las salidas de Rack); fuentes de modulacion CV en el VOCODER.
#include "RadarCore.h"
#include <array>

namespace gbastudio
{

// ÓRBITA: secuenciador de gravedad. Un sol en el centro atrae a las bolitas que se lanzan; cada bolita tiene su
// gravedad (su masa: las que más tienen atraen más a las demás). Al sol no se llega (rebotan en un borde a su
// alrededor) y del sistema no se sale (rebotan en el borde de fuera). Cuando dos bolitas chocan, rebotan y cada una
// toca su sonido; las mudas no tocan nada (pero al chocar hacen sonar a la otra). La física la lleva el motor (cada
// choque, en su muestra exacta). Coordenadas: el sistema es un círculo de radio 1 con el sol en (0, 0).
struct OrbitBall
{
    int id = 0;               // (el motor sigue cada bolita por su id)
    float x = 0.5f, y = 0.0f; // dónde se lanzó
    float vx = 0.0f, vy = 1.0f; // y con qué velocidad (radios por segundo)
    float mass = 1.0f;        // su gravedad (0,1..10)
    float speed = 1.0f;       // su velocidad (×0,1..×4): su tiempo va más deprisa o más despacio
    bool silent = false;      // muda: no toca nada
    RadarShape sound;         // lo que toca (nota, pad o acorde, como en el RADAR) y su color (sound.colour)
};
// Una secuencia de la órbita: sus bolitas (cada una con su sonido) y su color.
struct OrbitSequence
{
    std::vector<OrbitBall> balls;
    int colour = 0;
};
struct OrbitSystem
{
    bool on = false;
    float speed = 1.0f;   // VELOCIDAD de todo (0,1..4)
    float sun = 1.0f;     // SOL: lo fuerte que atrae (0..4)
    float bounce = 0.9f;  // REBOTE de los choques (0..1)
    float gate = 0.12f;   // LARGO de cada golpe (segundos)
    int serial = 0;       // REINICIAR: cada vez que sube, las bolitas vuelven a donde se lanzaron
    // Las secuencias, como en el RADAR: varias, la que se ve, y la cadena con sus repeticiones y su orden. Cada trozo
    // de la cadena dura la DURACIÓN (al tempo, en pulsos; libre, en segundos); al cambiar, empiezan de nuevo.
    bool sync = true;
    double turnBeats = 4.0, turnSeconds = 2.0;
    std::vector<OrbitSequence> sequences = { OrbitSequence {} };
    int edit = 0;
    std::vector<RadarChainItem> chain;
    std::string chainText;
    RadarOrder order = RadarOrder::Forward;
    bool chainOn = true;
    int nextId = 1;
    std::vector<OrbitBall>& editBalls() { return sequences[(size_t) std::clamp (edit, 0, (int) sequences.size() - 1)].balls; }
    const std::vector<OrbitBall>& editBalls() const { return sequences[(size_t) std::clamp (edit, 0, (int) sequences.size() - 1)].balls; }
    bool hasBalls() const
    {
        for (const auto& s : sequences)
            if (! s.balls.empty())
                return true;
        return false;
    }
    bool used() const { return on || hasBalls() || sequences.size() > 1; }
    int chainItemAt (long long turn) const { return gbastudio::chainItemAt (chain, order, chainOn, turn); }
    int sequenceAt (long long turn) const
    {
        const int item = chainItemAt (turn);
        if (item < 0)
            return std::clamp (edit, 0, (int) sequences.size() - 1);
        const int s = chain[(size_t) item].sequence - 1;
        return s >= 0 && s < (int) sequences.size() ? s : -1;
    }
    // Una bolita de cualquier secuencia, por su id (los ids no se repiten entre secuencias).
    const OrbitBall* ballById (int id) const
    {
        for (const auto& s : sequences)
            for (const auto& b : s.balls)
                if (b.id == id)
                    return &b;
        return nullptr;
    }
};
inline constexpr int kOrbitMaxBalls = 32;
inline constexpr float kOrbitSunRadius = 0.09f; // el borde alrededor del sol (con el radio de cada bolita)
inline float orbitBallRadius (float mass) { return 0.025f + 0.012f * std::sqrt (std::clamp (mass, 0.1f, 10.0f)); }

// OSCILOSCOPIO: herramienta de las pistas, los buses y la general. Pinta el audio del canal (después del fader: lo
// que se oye) en una pantalla de tubo, y lo panea como el osciloscopio WAAAH! (antes del fader): PAN (balance),
// ROTATE (gira el campo estéreo: en X-Y gira la figura) y ORBIT (gira la figura en profundidad, con perspectiva).
struct ScopeTool
{
    bool added = false; // puesta en el canal
    bool on = true;     // encendida (apagada no toca el sonido ni pinta)
    float pan = 0.0f;   // -1 (izquierda) .. 1 (derecha)
    float rotate = 0.0f, orbit = 0.0f; // grados, -180..180
    // Lo que se ve (como los mandos del osciloscopio).
    bool xy = false;            // MODO: Y-T (la onda en el tiempo) o X-Y (izquierdo contra derecho)
    float timebaseMs = 20.0f;   // TIEMPO: lo que cabe a lo ancho (1..200 ms)
    float gain = 1.0f;          // GANANCIA (0,1..20)
    bool trigger = true;        // DISPARO: la onda quieta (si no, barrido libre)
    float trigLevel = 0.0f;     // su nivel (-1..1)
    float persistence = 0.35f;  // PERSISTENCIA del fósforo (0..1)
    float intensity = 1.0f;     // INTENSIDAD del haz (0,1..2)
    float bloom = 20.0f;        // FOCO: el resplandor (0..100)
    bool grid = true;           // CUADRÍCULA (el cristal iluminado)
    int beam = 0;               // HAZ: su color (kScopeBeams)
    bool active() const { return added && on; }
    bool pans() const { return active() && (pan != 0.0f || rotate != 0.0f || orbit != 0.0f); }
};
inline constexpr std::uint32_t kScopeBeams[] = { 0xff3dff7a, 0xff9dff3d, 0xffffb020, 0xffff6a1a, 0xff5aa8ff, 0xff3de8ff, 0xffff4fd8, 0xffe6eeff };
// El paneo del osciloscopio en una muestra (l, r): balance, rotación del campo y órbita con perspectiva.
inline void scopePan (float pan, float rotCos, float rotSin, float orbCos, float orbSin, float& l, float& r)
{
    l *= std::min (1.0f, 1.0f - pan);
    r *= std::min (1.0f, 1.0f + pan);
    const float x = l, y = r;
    l = x * rotCos - y * rotSin;
    r = x * rotSin + y * rotCos;
    if (orbSin != 0.0f || orbCos != 1.0f)
    {
        constexpr float cameraDistance = 3.0f;
        const float depth = l * orbSin; // + = más lejos de la cámara
        const float perspective = cameraDistance / std::max (1.0f, cameraDistance + depth); // (con tope: una señal de Rack puede llegar a la cámara)
        l = l * orbCos * perspective;
        r = r * perspective;
    }
}

// ARPEGIADOR (pistas MIDI): las notas que llegan a la pista (tocadas, de los clips, del RADAR o la ÓRBITA) se tocan
// de una en una, en orden (MODO), a su VELOCIDAD: al tempo (de 1/1 a 1/32, con tresillos; en la rejilla de la canción)
// o libre (de 20 ms a 2 s). LARGO: lo que suena cada nota (de su paso); SWING: retrasa los pasos pares; OCTAVAS: las
// repite 1..4 octavas hacia arriba; HOLD: al soltar, sigue sonando (hasta tocar otras).
inline constexpr int kArpModes = 7;
inline const char* arpModeName (int m)
{
    static const char* const names[kArpModes] = { "UP", "DOWN", "UP-DOWN", "DOWN-UP", "RANDOM", "AS PLAYED", "CHORD" };
    return names[std::clamp (m, 0, kArpModes - 1)];
}
inline constexpr int kArpSteps = 9;
inline double arpStepBeats (int i)
{
    static const double b[kArpSteps] = { 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return b[std::clamp (i, 0, kArpSteps - 1)];
}
inline const char* arpStepName (int i)
{
    static const char* const n[kArpSteps] = { "1/1", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    return n[std::clamp (i, 0, kArpSteps - 1)];
}
inline int arpStepIndexAt (float v) { return std::clamp ((int) std::lround (v * (kArpSteps - 1)), 0, kArpSteps - 1); }
inline double arpStepMsAt (float v) { return 20.0 * std::pow (100.0, (double) std::clamp (v, 0.0f, 1.0f)); }
inline int arpOctavesAt (float v) { return 1 + std::clamp ((int) std::lround (v * 3.0f), 0, 3); }
inline float arpGateAt (float v) { return 0.05f + 0.95f * std::clamp (v, 0.0f, 1.0f); }
inline float arpSwingAt (float v) { return 0.5f * std::clamp (v, 0.0f, 1.0f); } // (lo que se retrasa el paso par, de su paso)
struct ArpTool
{
    bool added = false, on = true;
    int mode = 0;
    bool sync = true, hold = false;
    // GRABA EL ARPEGIO: al grabar, entra en el clip lo que suena (el arpegio), no lo tocado; y las notas de los clips
    // ya no se arpegian (lo grabado ya es el arpegio: suena tal cual). Lo tocado en directo, sí.
    bool recordArp = false;
    float rate = 0.75f;   // (al tempo: 1/16; libre: ~630 ms)
    float gate = 0.5f;
    float swing = 0.0f;
    float octaves = 0.0f; // (1 octava)
    bool active() const { return added && on; }
};

// REBOTES (pistas MIDI): pelotas que caen en una caja y rebotan en su suelo, hecho de barras: cada barra es una nota
// de la ESCALA o el ACORDE elegido (de su TONO, desde su OCTAVA, tantas OCTAVAS como se pidan). Al tocar el suelo
// suena la barra donde caen (o, en SUBE / BAJA, la nota siguiente a la de antes), más fuerte cuanto más deprisa
// llegan; cada bote es más bajo que el anterior (REBOTE). CAÍDA: lo que tarda una pelota en caer desde arriba del
// todo. Al tempo, todas vuelven a caer desde su sitio cada tantos COMPASES (en la rejilla de la canción); libres,
// cuando dejan de botar. La física la lleva el motor (cada bote, en su muestra exacta). Caja: x 0..1, altura 0..1.
inline constexpr int kBounceScales = 9, kBounceChords = 10, kBounceMaxBalls = 16, kBounceCycles = 4;
inline const char* bounceScaleName (int i)
{
    static const char* const n[kBounceScales] = { "MAJOR", "MINOR", "MAJOR PENTATONIC", "MINOR PENTATONIC", "BLUES", "DORIAN", "MIXOLYDIAN", "HARMONIC MINOR", "CHROMATIC" };
    return n[std::clamp (i, 0, kBounceScales - 1)];
}
inline const std::vector<int>& bounceScaleSteps (int i)
{
    static const std::vector<int> s[kBounceScales] = { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 4, 7, 9 }, { 0, 3, 5, 7, 10 },
                                                       { 0, 3, 5, 6, 7, 10 }, { 0, 2, 3, 5, 7, 9, 10 }, { 0, 2, 4, 5, 7, 9, 10 }, { 0, 2, 3, 5, 7, 8, 11 },
                                                       { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } };
    return s[std::clamp (i, 0, kBounceScales - 1)];
}
inline const char* bounceChordName (int i)
{
    static const char* const n[kBounceChords] = { "MAJOR", "MINOR", "7", "MAJ7", "M7", "SUS2", "SUS4", "DIM", "AUG", "ADD9" };
    return n[std::clamp (i, 0, kBounceChords - 1)];
}
inline const std::vector<int>& bounceChordSteps (int i)
{
    static const std::vector<int> s[kBounceChords] = { { 0, 4, 7 }, { 0, 3, 7 }, { 0, 4, 7, 10 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 2, 7 }, { 0, 5, 7 },
                                                       { 0, 3, 6 }, { 0, 4, 8 }, { 0, 2, 4, 7 } };
    return s[std::clamp (i, 0, kBounceChords - 1)];
}
inline int bounceCycleBars (int i) { static const int b[kBounceCycles] = { 1, 2, 4, 8 }; return b[std::clamp (i, 0, kBounceCycles - 1)]; }
// CAÍDA: al tempo, en pulsos (1/8 .. 2); libre, en segundos (0,05 .. 2, logarítmico).
inline constexpr int kBounceFallSteps = 5;
inline double bounceFallBeats (float v)
{
    static const double b[kBounceFallSteps] = { 0.125, 0.25, 0.5, 1.0, 2.0 };
    return b[std::clamp ((int) std::lround (v * (kBounceFallSteps - 1)), 0, kBounceFallSteps - 1)];
}
inline const char* bounceFallName (float v)
{
    static const char* const n[kBounceFallSteps] = { "1/8", "1/4", "1/2", "1", "2" };
    return n[std::clamp ((int) std::lround (v * (kBounceFallSteps - 1)), 0, kBounceFallSteps - 1)];
}
inline double bounceFallSeconds (float v) { return 0.05 * std::pow (40.0, (double) std::clamp (v, 0.0f, 1.0f)); }
inline float bounceRestitution (float v) { return 0.4f + 0.55f * std::clamp (v, 0.0f, 1.0f); } // (lo que sube cada bote: 0,4..0,95 de su velocidad)
inline double bounceGateMs (float v) { return 20.0 * std::pow (50.0, (double) std::clamp (v, 0.0f, 1.0f)); } // 20 ms .. 1 s
struct BounceBall
{
    float x = 0.5f, h = 1.0f; // desde dónde cae
    float vx = 0.0f;          // y hacia dónde va de lado (cajas por segundo; rebota en las paredes)
    int colour = 0;           // RACK: su color y sus salidas (bit 0 = OUT 1)
    unsigned outs = 1u;
    float gravity = 0.5f;     // su gravedad (0..1: de ×0,25 a ×4; 0,5 = la de la caja): cae y bota más deprisa o más despacio
};
inline double bounceGravityScale (float v) { return std::pow (16.0, (double) std::clamp (v, 0.0f, 1.0f) - 0.5); }
struct BounceTool
{
    bool added = false, on = true;
    bool chord = false;       // las barras: una escala o un acorde
    int root = 0, scale = 0, chordType = 0;
    int octave = 4, octaves = 2;
    int noteMode = 0;         // 0 donde cae, 1 SUBE (cada bote, la siguiente), 2 BAJA
    bool sync = true;
    int cycle = 0;            // al tempo: vuelven a caer cada bounceCycleBars (cycle) compases
    float fall = 0.5f, restitution = 0.6f, gate = 0.35f;
    std::vector<BounceBall> balls;
    unsigned serial = 0;      // RACK: que publicacion es (para saber a cual se le han cambiado las pelotas al azar)
    bool active() const { return added && on; }
    // Las notas de las barras, de izquierda a derecha (en «out», como mucho «max»; sin pedir memoria: va en el audio).
    int notes (int* out, int max) const
    {
        int count = 0;
        const auto& steps = chord ? bounceChordSteps (chordType) : bounceScaleSteps (scale);
        for (int o = 0; o < std::clamp (octaves, 1, 4); ++o)
            for (const int s : steps)
            {
                const int m = 12 * (std::clamp (octave, 1, 7) + 1) + root + 12 * o + s;
                if (m <= 127 && count < max)
                    out[count++] = m;
            }
        return count;
    }
};

// AUTOTUNE: lleva cada nota cantada a la permitida más cercana. Las permitidas, como intervalos desde la tónica
// («notes»: bit k = k semitonos sobre «root»; las escalas solo rellenan esto, y se puede marcar a mano). CANTIDAD:
// cuánto corrige; VELOCIDAD: cuánto tarda (0 = al momento, el efecto robot; 1 = suave, ~400 ms). Se oye al grabar,
// pero no se graba (va después de lo que se graba, antes de los efectos).
struct AutotuneTool
{
    bool added = false, on = true;
    int root = 0;                       // 0 DO .. 11 SI
    std::uint16_t notes = 0x0AB5;       // (mayor: 0 2 4 5 7 9 11)
    float amount = 1.0f, speed = 0.1f;
    bool formants = true;               // conservar el timbre de la voz al moverla
    bool active() const { return added && on; }
    bool allows (int pitchClass) const { return ((notes >> (((pitchClass - root) % 12 + 12) % 12)) & 1) != 0; }
};
// COMB, como el de las máquinas Elektron: un retardo muy corto afinado a una nota que se realimenta (resuena en esa
// nota y sus armónicos; negativo, solo los impares, más hueco), con un filtro dentro del bucle.
struct CombTool
{
    bool added = false, on = true;
    float tune = 0.5f;      // la nota: de DO1 (0) a DO8 (1), por semitonos
    float feedback = 0.75f; // 0 = -0,98 (negativo) .. 0,5 = nada .. 1 = +0,98
    float damp = 0.3f;      // el filtro del bucle: 0 brillante .. 1 oscuro
    float mix = 0.5f;
    bool active() const { return added && on; }
    float note() const { return 24.0f + std::round (tune * 84.0f); }
    float gain() const { return (feedback - 0.5f) * 1.96f; }
};
// VOCODER: la voz de la pista (el modulador) le da su forma a un sinte (el portador) que tocan las notas de su pista
// MIDI auxiliar (justo debajo; no suena sola). Dos osciladores (cada uno: onda y brillo, filtro y resonancia, tono,
// fino, formante y nivel), lo que se oye de la voz (equilibrio, eses, consonantes de los golpes, vocales que siguen sus
// formantes, ataque y caída), seis zonas (de los subgraves a los agudos altos), su salida (filtros, paneo y ganancia),
// cuatro LFOs y un seguidor de su propia amplitud (ENV) que se mandan a cualquier mando. Todo 0..1 y automatizable.
enum VocParam
{
    kVoO1Level, kVoO1Pitch, kVoO1Fine, kVoO1Formant, kVoO1Wave, kVoO1Bright, kVoO1Cut, kVoO1Res,
    kVoO2Level, kVoO2Pitch, kVoO2Fine, kVoO2Formant, kVoO2Wave, kVoO2Bright, kVoO2Cut, kVoO2Res,
    kVoBalance, kVoSibilance, kVoConsonants, kVoVowels, kVoAttack, kVoRelease, kVoBreath,
    kVoSub, kVoLow, kVoMid, kVoHiMid, kVoHigh, kVoAir,
    kVoHighPass, kVoLowPass, kVoPan, kVoGain,
    kVoLfo1Rate, kVoLfo2Rate, kVoLfo3Rate, kVoLfo4Rate,
    kVoGlide, // (MONO) lo que tarda en deslizarse de una nota a otra
    kNumVocParams
};
struct VocParamInfo { const char* id; const char* name; float def; };
const std::array<VocParamInfo, kNumVocParams>& vocParamInfo();
// Los tipos de onda de los osciladores del vocoder.
inline constexpr int kVocWaves = 9;
inline const char* vocWaveName (int w)
{
    static const char* const names[kVocWaves] = { "SAW", "SUPER SAW", "SQUARE", "PULSE", "SINE", "TRIANGLE", "ROBOTIC", "COMB", "NOISE" };
    return names[std::clamp (w, 0, kVocWaves - 1)];
}
// Las fuentes de modulación del vocoder: LFO 1..4 y ENV (su amplitud).
inline constexpr int kVocLfos = 4, kVocSourceEnv = 4, kVocMaxMods = 48, kVocCvs = 4, kVocSources = 5 + kVocCvs; // RACK: 5..8, las entradas CV 1-4
struct VocLfo
{
    int shape = 0;        // 0 seno, 1 triángulo, 2 sierra arriba, 3 sierra abajo, 4 cuadrada, 5 S&H, 6 aleatorio suave
    bool sync = false;    // al tempo (la velocidad son divisiones del pulso) o libre (Hz)
    bool retrig = false;  // empieza de cero con cada nota
};
struct VocMod
{
    int source = 0;       // 0..3 LFO, 4 ENV
    int param = 0;        // VocParam
    float amount = 0.0f;  // -1..1 (lo que mueve, sobre todo el recorrido del mando)
};
struct VocoderTool
{
    bool added = false, on = true;
    int carrierTrack = -1;  // id de su pista MIDI auxiliar
    int bands = 24;         // 16, 24 o 32
    bool mono = false;      // MONO (una nota: la última pulsada, deslizándose con GLIDE) o POLI (hasta 8 a la vez)
    // El tipo de onda de cada oscilador (vocWaveNames); la X de su cuadrícula ARMÓNICOS es su forma.
    std::array<int, 2> oscType { 0, 2 };
    std::array<float, kNumVocParams> p {};
    std::array<VocLfo, kVocLfos> lfo {};
    float envAttack = 0.1f, envRelease = 0.3f, envGain = 0.5f; // el seguidor de amplitud (ENV)
    std::vector<VocMod> mods;
    std::array<float, kVocCvs> cv {}; // RACK: lo que vale cada entrada CV (-1..1)
    std::string preset;     // el nombre del preset cargado (solo para verlo)
    VocoderTool() { for (int i = 0; i < kNumVocParams; ++i) p[(size_t) i] = vocParamInfo()[(size_t) i].def; }
    bool active() const { return added && on; }
};

} // namespace gbastudio
