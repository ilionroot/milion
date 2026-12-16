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
    jfloatArray macros, jfloat cleanup, jfloat loudness, jobject progress)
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
    return resultToJava (env, milion::mobile::renderFile (juce::File (fromJava (env, inWav)), juce::File (fromJava (env, outWav)), s, progressOf (env, progress)));
}

// Voz e violão separados: cada faixa com seu preset, a voz afinada, e a soma no volume final.
JNIEXPORT jstring JNICALL Java_audio_milion_app_MilionNative_renderStems (JNIEnv* env, jclass,
    jstring voiceWav, jstring guitarWav, jstring outWav, jstring voicePreset, jstring guitarPreset,
    jboolean analyse, jboolean tune, jfloatArray macros, jfloat cleanup, jfloat voiceDb, jfloat loudness, jobject progress)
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
    return resultToJava (env, milion::mobile::renderStemsFile (juce::File (fromJava (env, voiceWav)), juce::File (fromJava (env, guitarWav)),
                                                               juce::File (fromJava (env, outWav)), s, progressOf (env, progress)));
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
    jboolean separate, jstring voicePreset, jstring guitarPreset, jfloat voiceDb)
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
    live (h)->setSettings (s);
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
