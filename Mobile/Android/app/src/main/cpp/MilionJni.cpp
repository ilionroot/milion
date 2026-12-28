// Ponte entre o app Android (Kotlin, audio.milion.app.MilionNative) e o motor do Milion.
#include <jni.h>
#include <juce_events/juce_events.h>
#include "mobile/MobileEngine.h"
#include "mobile/LiveEngine.h"

namespace
{
juce::String fromJava (JNIEnv* env, jstring s)
{
    if (s == nullptr) return {};
    const char* utf = env->GetStringUTFChars (s, nullptr);
    juce::String r = juce::String::fromUTF8 (utf);
    env->ReleaseStringUTFChars (s, utf);
    return r;
}

jstring toJava (JNIEnv* env, const juce::String& s) { return env->NewStringUTF (s.toRawUTF8()); }

// Progresso para o Kotlin (MilionNative.Progress); devolve false se a pessoa cancelou.
std::function<bool (float)> progressOf (JNIEnv* env, jobject progress)
{
    jmethodID onProgress = nullptr;
    if (progress != nullptr)
    {
        jclass cls = env->GetObjectClass (progress);
        onProgress = env->GetMethodID (cls, "onProgress", "(F)Z");
        env->DeleteLocalRef (cls);
    }
    return [env, progress, onProgress] (float p)
    {
        if (progress == nullptr || onProgress == nullptr) return true;
        const bool keepGoing = env->CallBooleanMethod (progress, onProgress, (jfloat) p) == JNI_TRUE;
        if (env->ExceptionCheck()) { env->ExceptionClear(); return false; }
        return keepGoing;
    };
}

void readMacros (JNIEnv* env, jfloatArray macros, milion::mobile::MixSettings& s)
{
    if (macros != nullptr && env->GetArrayLength (macros) >= 5)
    {
        jfloat m[5];
        env->GetFloatArrayRegion (macros, 0, 5, m);
        s.presence = m[0]; s.rasp = m[1]; s.space = m[2]; s.bright = m[3]; s.control = m[4];
    }
}

// Afinação: pitch = [tom, escala, velocidade, humanizar, à mão (0/1)];
// notes = 6 floats por nota (início, fim, cantada, alvo, ligada, origem: ver NoteOrigin).
void readPitch (JNIEnv* env, jfloatArray pitch, jfloatArray notes, milion::mobile::MixSettings& s)
{
    if (pitch != nullptr && env->GetArrayLength (pitch) >= 5)
    {
        jfloat p[5];
        env->GetFloatArrayRegion (pitch, 0, 5, p);
        s.pitchKey = (int) std::lround (p[0]);
        s.pitchScale = (int) std::lround (p[1]);
        s.pitchSpeed = p[2];
        s.pitchHumanize = p[3];
        s.manualTuning = p[4] > 0.5f;
        if (s.manualTuning) s.forceTune = true; // à mão precisa do afinador, mesmo se o preset não tiver
    }
    if (notes != nullptr)
    {
        constexpr int kFields = 6;
        const int len = env->GetArrayLength (notes) / kFields;
        std::vector<jfloat> v ((size_t) len * kFields);
        if (len > 0) env->GetFloatArrayRegion (notes, 0, len * kFields, v.data());
        auto list = std::make_shared<std::vector<milion::dsp::PitchNote>>();
        for (int i = 0; i < len; ++i)
        {
            const jfloat* f = v.data() + (size_t) i * kFields;
            milion::dsp::PitchNote n;
            n.start = f[0]; n.end = f[1];
            n.detected = f[2]; n.target = f[3];
            n.enabled = f[4] > 0.5f;
            milion::mobile::setNoteOrigin (n, (milion::mobile::NoteOrigin) juce::jlimit (0, 2, (int) std::lround (f[5])));
            if (n.end > n.start) list->push_back (n);
        }
        std::sort (list->begin(), list->end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
        s.notes = list;
    }
}

jstring resultToJava (JNIEnv* env, const milion::mobile::RenderResult& r)
{
    if (r.cancelled) return toJava (env, "cancelado");
    return toJava (env, r.ok ? "ok\n" + r.summary : "erro\n" + r.error);
}
} // namespace

extern "C"
{
// Chamado uma vez, na thread principal, depois de com.rmsl.juce.Java.initialiseJUCE:
// a thread principal do app vira a thread de mensagens do JUCE.
JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_nativeInit (JNIEnv*, jclass)
{
    juce::MessageManager::getInstance();
}

JNIEXPORT jobjectArray JNICALL Java_audio_milion_app_MilionNative_presets (JNIEnv* env, jclass, jint mode)
{
    const auto list = milion::mobile::presetsForMode ((int) mode);
    jclass stringClass = env->FindClass ("java/lang/String");
    jobjectArray arr = env->NewObjectArray (list.size(), stringClass, nullptr);
    for (int i = 0; i < list.size(); ++i)
    {
        jstring s = toJava (env, list[i]);
        env->SetObjectArrayElement (arr, i, s);
        env->DeleteLocalRef (s);
    }
    return arr;
}

// Devolve "ok\n<resumo>", "erro\n<mensagem>" ou "cancelado".
JNIEXPORT jstring JNICALL Java_audio_milion_app_MilionNative_render (JNIEnv* env, jclass,
    jstring inWav, jstring outWav, jint mode, jstring preset, jboolean analyse, jboolean tune,
    jfloatArray macros, jfloat cleanup, jfloat loudness, jfloatArray pitch, jfloatArray notes, jobject progress)
{
    milion::mobile::MixSettings s;
    s.mode = (int) mode;
    s.preset = fromJava (env, preset);
    s.analyse = analyse == JNI_TRUE;
    s.tune = tune == JNI_TRUE;
    if (macros != nullptr && env->GetArrayLength (macros) >= 5)
    {
        jfloat m[5];
        env->GetFloatArrayRegion (macros, 0, 5, m);
        s.presence = m[0]; s.rasp = m[1]; s.space = m[2]; s.bright = m[3]; s.control = m[4];
    }
    s.cleanup = cleanup;
    s.loudnessLufs = loudness;
    readPitch (env, pitch, notes, s);
    return resultToJava (env, milion::mobile::renderFile (juce::File (fromJava (env, inWav)), juce::File (fromJava (env, outWav)), s, progressOf (env, progress)));
}

// Voz e violão separados: cada faixa com seu preset, a voz afinada, e a soma no volume final.
JNIEXPORT jstring JNICALL Java_audio_milion_app_MilionNative_renderStems (JNIEnv* env, jclass,
    jstring voiceWav, jstring guitarWav, jstring outWav, jstring voicePreset, jstring guitarPreset,
    jboolean analyse, jboolean tune, jfloatArray macros, jfloat cleanup, jfloat voiceDb, jfloat loudness,
    jfloatArray pitch, jfloatArray notes, jint only, jobject progress)
{
    milion::mobile::MixSettings s;
    s.mode = 2; // Voz e violão
    s.separate = true;
    s.voicePreset = fromJava (env, voicePreset);
    s.guitarPreset = fromJava (env, guitarPreset);
    s.analyse = analyse == JNI_TRUE;
    s.tune = tune == JNI_TRUE;
    s.forceTune = true;
    readMacros (env, macros, s);
    s.cleanup = cleanup;
    s.voiceDb = voiceDb;
    s.loudnessLufs = loudness;
    s.stemsOnly = (int) only;
    readPitch (env, pitch, notes, s);
    return resultToJava (env, milion::mobile::renderStemsFile (juce::File (fromJava (env, voiceWav)), juce::File (fromJava (env, guitarWav)),
                                                               juce::File (fromJava (env, outWav)), s, progressOf (env, progress)));
}

// Notas da voz separada para o editor: [tom, escala, nNotas, nCurva, notas (início, fim, cantada, alvo)..., curva (tempo, midi)...].
JNIEXPORT jfloatArray JNICALL Java_audio_milion_app_MilionNative_voiceNotes (JNIEnv* env, jclass, jstring voiceWav)
{
    juce::AudioBuffer<float> voice;
    double sr = 0;
    std::vector<jfloat> out { -1, -1, 0, 0 };
    if (milion::mobile::readWav (juce::File (fromJava (env, voiceWav)), voice, sr))
    {
        const auto v = milion::mobile::analyseVoiceNotes (voice, sr);
        const size_t step = std::max<size_t> (1, v.trace.size() / 60000);
        out[0] = (jfloat) v.key; out[1] = (jfloat) v.scale;
        out[2] = (jfloat) v.notes.size();
        for (auto& n : v.notes) { out.push_back ((jfloat) n.start); out.push_back ((jfloat) n.end); out.push_back (n.detected); out.push_back (n.target); }
        size_t count = 0;
        for (size_t i = 0; i < v.trace.size(); i += step) { out.push_back ((jfloat) v.trace[i].time); out.push_back (v.trace[i].midi); ++count; }
        out[3] = (jfloat) count;
    }
    jfloatArray arr = env->NewFloatArray ((jsize) out.size());
    env->SetFloatArrayRegion (arr, 0, (jsize) out.size(), out.data());
    return arr;
}

// Separa a voz do violão com a IA (modelo .msep) e grava as duas faixas.
JNIEXPORT jstring JNICALL Java_audio_milion_app_MilionNative_separate (JNIEnv* env, jclass,
    jstring model, jstring inWav, jstring voiceWav, jstring guitarWav, jobject progress)
{
    return resultToJava (env, milion::mobile::separateFile (juce::File (fromJava (env, model)), juce::File (fromJava (env, inWav)),
                                                            juce::File (fromJava (env, voiceWav)), juce::File (fromJava (env, guitarWav)),
                                                            progressOf (env, progress)));
}

// ---------------------------------------------------------------- prévia ao vivo
static milion::mobile::LiveEngine* live (jlong h) { return reinterpret_cast<milion::mobile::LiveEngine*> (h); }

JNIEXPORT jlong JNICALL Java_audio_milion_app_MilionNative_liveCreate (JNIEnv*, jclass)
{
    return reinterpret_cast<jlong> (new milion::mobile::LiveEngine());
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_liveDestroy (JNIEnv*, jclass, jlong h)
{
    delete live (h);
}

JNIEXPORT jboolean JNICALL Java_audio_milion_app_MilionNative_liveLoadSource (JNIEnv* env, jclass, jlong h, jstring wav)
{
    return live (h)->loadSource (juce::File (fromJava (env, wav))) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_liveSetSettings (JNIEnv* env, jclass, jlong h,
    jint mode, jstring preset, jboolean analyse, jboolean tune, jfloatArray macros, jfloat cleanup,
    jboolean separate, jstring voicePreset, jstring guitarPreset, jfloat voiceDb, jfloatArray pitch, jfloatArray notes)
{
    auto s = live (h)->getSettings();
    s.mode = (int) mode;
    s.preset = fromJava (env, preset);
    s.analyse = analyse == JNI_TRUE;
    s.tune = tune == JNI_TRUE;
    if (macros != nullptr && env->GetArrayLength (macros) >= 5)
    {
        jfloat m[5];
        env->GetFloatArrayRegion (macros, 0, 5, m);
        s.presence = m[0]; s.rasp = m[1]; s.space = m[2]; s.bright = m[3]; s.control = m[4];
    }
    s.cleanup = cleanup;
    s.separate = separate == JNI_TRUE;
    s.voicePreset = fromJava (env, voicePreset);
    s.guitarPreset = fromJava (env, guitarPreset);
    s.voiceDb = voiceDb;
    s.forceTune = s.separate;
    readPitch (env, pitch, notes, s);
    live (h)->setSettings (s);
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_liveSetListen (JNIEnv*, jclass, jlong h, jint which)
{
    live (h)->setListen ((int) which);
}

JNIEXPORT jboolean JNICALL Java_audio_milion_app_MilionNative_liveLoadStems (JNIEnv* env, jclass, jlong h, jstring voiceWav, jstring guitarWav)
{
    return live (h)->loadStems (juce::File (fromJava (env, voiceWav)), juce::File (fromJava (env, guitarWav))) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_liveClearStems (JNIEnv*, jclass, jlong h)
{
    live (h)->clearStems();
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_liveSetPositionHint (JNIEnv*, jclass, jlong h, jdouble ms)
{
    live (h)->setPositionHint ((double) ms);
}

JNIEXPORT jfloat JNICALL Java_audio_milion_app_MilionNative_liveMatchLoudness (JNIEnv*, jclass, jlong h)
{
    return live (h)->matchLoudness (20.0); // 20 s do começo bastam e não demoram no celular
}

JNIEXPORT jstring JNICALL Java_audio_milion_app_MilionNative_liveSummary (JNIEnv* env, jclass, jlong h)
{
    return toJava (env, live (h)->lastSummary());
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_livePrepare (JNIEnv*, jclass, jlong h, jint rate, jint maxFrames)
{
    live (h)->prepare ((double) rate, (int) maxFrames);
}

JNIEXPORT jint JNICALL Java_audio_milion_app_MilionNative_liveProcess (JNIEnv* env, jclass, jlong h,
    jobject in, jint frames, jint inChannels, jobject out, jint outCapacity)
{
    auto* i = static_cast<const int16_t*> (env->GetDirectBufferAddress (in));
    auto* o = static_cast<int16_t*> (env->GetDirectBufferAddress (out));
    if (i == nullptr || o == nullptr) return 0;
    return live (h)->process (i, (int) frames, (int) inChannels, o, (int) outCapacity);
}

JNIEXPORT jint JNICALL Java_audio_milion_app_MilionNative_liveDrain (JNIEnv* env, jclass, jlong h, jobject out, jint outCapacity)
{
    auto* o = static_cast<int16_t*> (env->GetDirectBufferAddress (out));
    return o == nullptr ? 0 : live (h)->drain (o, (int) outCapacity);
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_liveFlush (JNIEnv*, jclass, jlong h)
{
    live (h)->flush();
}

JNIEXPORT void JNICALL Java_audio_milion_app_MilionNative_liveSetBypass (JNIEnv*, jclass, jlong h, jboolean b)
{
    live (h)->setBypass (b == JNI_TRUE);
}
}
