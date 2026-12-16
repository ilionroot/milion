// Ponto de entrada que o JUCE espera no Android (o JNI_OnLoad do juce_core registra initialiseJUCE aqui).
package com.rmsl.juce;

import android.content.Context;

public class Java
{
    static
    {
        System.loadLibrary ("juce_jni");
    }

    public native static void initialiseJUCE (Context appContext);
}
