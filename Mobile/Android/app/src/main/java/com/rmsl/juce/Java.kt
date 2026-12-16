// Ponto de entrada que o JUCE espera no Android: o JNI_OnLoad do juce_core registra o
// initialiseJUCE nativo nesta classe (com.rmsl.juce.Java) quando a biblioteca é carregada.
package com.rmsl.juce

import android.content.Context

object Java {
    init {
        System.loadLibrary("juce_jni")
    }

    @JvmStatic external fun initialiseJUCE(appContext: Context)
}
