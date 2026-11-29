#pragma once
#include <juce_core/juce_core.h>

// Literais com acento: "Violão"_u vira juce::String em UTF-8.
inline juce::String operator""_u (const char* s, size_t n) { return juce::String::fromUTF8 (s, (int) n); }
