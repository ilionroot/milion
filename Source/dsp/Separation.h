#pragma once
// Separação de voz e violão (ou qualquer acompanhamento) com IA: rede BS-RoFormer
// (Band-Split RoPE Transformer), um dos melhores modelos abertos para isolar voz.
//
// A rede recebe o espectro (STFT) de um trecho de 8 s e devolve uma máscara complexa da voz.
// Voz = espectro x máscara; o resto (violão) = mistura - voz, então somar as duas faixas
// devolve exatamente o áudio original.
//
// Tudo roda no computador, sem internet depois de baixar o modelo e sem bibliotecas de fora:
// no Mac as multiplicações de matriz usam o Accelerate; no Windows/Linux, um núcleo próprio.
// O formato do arquivo de pesos (.msep) está em Tools/separacao/converter_modelo.py.
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace milion::sep
{
// Camada linear com pesos já transpostos (entrada x saída) para C = A * W + b.
struct Linear
{
    int in = 0, out = 0;
    std::vector<float> w; // in * out
    std::vector<uint16_t> wh; // in * out em float16 (no lugar de w, ver Model::halfWeights)
    std::vector<float> b; // out (vazio = sem bias)
};

struct TransformerLayer
{
    std::vector<float> norm1, norm2; // RMSNorm (gamma)
    Linear qkv, gates, out, ff1, ff2;
    std::vector<float> rotaryFreqs;  // dimHead / 2
};

struct Band
{
    int offset = 0, width = 0;       // posição/largura na linha do espectro (bins x canais x 2)
    std::vector<float> normIn;
    Linear in;                       // width -> dim
    Linear mask1, mask2;             // dim -> hidden (tanh) -> 2 * width (GLU)
};

class Model
{
public:
    bool load (const juce::File& file, juce::String& error);
    bool loadFromMemory (const void* data, size_t size, juce::String& error);
    bool isLoaded() const { return loaded; }

    // Guardar os pesos das camadas em float16 (metade da memória: ~320 MB em vez de ~640 MB).
    // Padrão: sim no celular (ARM), não no computador. Mudar antes de load().
    bool halfWeights = defaultHalfWeights();
    static bool defaultHalfWeights();

    int sampleRate = 44100, nfft = 2048, hop = 441, chunk = 352800;
    int channels = 2, dim = 512, depth = 12, heads = 8, dimHead = 64;
    int bins() const { return nfft / 2 + 1; }
    int rowWidth() const { return bins() * channels * 2; }   // floats por quadro do espectro
    int framesPerChunk() const { return 1 + chunk / hop; }

    // spec: frames x rowWidth(), na ordem (bin, canal, real/imag). mask: mesmo formato.
    // progress(0..1) devolve false para cancelar; aí a função devolve false.
    bool forward (const float* spec, int frames, float* mask, const std::function<bool (float)>& progress = {}) const;

private:
    bool loaded = false;
    std::vector<Band> bands;
    std::vector<TransformerLayer> timeLayers, freqLayers;
    std::vector<float> finalNorm;
    void transformer (float* x, int numSeq, int seqLen, const TransformerLayer& L) const;
};

struct Result
{
    bool ok = false, cancelled = false;
    juce::String error;
};

// Separa a voz de "mix" (1 ou 2 canais, qualquer taxa de amostragem). "voice" sai com os mesmos
// canais e tamanho do original. O acompanhamento é mix - voice (ver accompaniment()).
// progress recebe 0..1 e devolve false para cancelar.
// bestQuality: trechos com 50% de sobreposição (cada ponto é ouvido duas vezes pela rede, um pouco
// mais limpo, o dobro do tempo); senão, sobreposição de 1 s só para emendar os trechos.
Result separateVoice (const Model& model, const juce::AudioBuffer<float>& mix, double sampleRate,
                      juce::AudioBuffer<float>& voice, std::function<bool (float)> progress = {},
                      bool bestQuality = true);
// Quantas vezes a rede roda para "seconds" de áudio (para estimar o tempo).
int chunksFor (const Model& model, double seconds, bool bestQuality);

// mix - voice (mesmo formato).
juce::AudioBuffer<float> accompaniment (const juce::AudioBuffer<float>& mix, const juce::AudioBuffer<float>& voice);

// Peças expostas para os testes.
namespace detail
{
// STFT como torch.stft(center=True, pad_mode="reflect", janela Hann periódica, sem normalizar).
// Saída: frames x (bins x 2) por canal, intercalada no formato do modelo (bin, canal, re/im).
void stft (const float* const* x, int numChannels, int length, int nfft, int hop, std::vector<float>& spec, int& frames);
// Inversa (torch.istft com length = length).
void istft (const float* spec, int frames, int numChannels, int nfft, int hop, int length, float* const* out);
// Troca de taxa (sinc janelado), mesmo número de canais.
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double fromSr, double toSr, int outLength = -1);
} // namespace detail
} // namespace milion::sep
