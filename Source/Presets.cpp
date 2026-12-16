#include "Presets.h"
#include "Parameters.h"

namespace milion
{
namespace
{
using V = std::vector<std::pair<const char*, float>>;

V operator+ (V a, const V& b) { a.insert (a.end(), b.begin(), b.end()); return a; }

// Índices de escolha (ver Parameters.cpp).
enum { Clean = 0, Opto = 1, Vintage = 2 };
enum { Plate = 0, Sala = 1, Hall = 2, Camara = 3, Ambiente = 4 };
enum { D2 = 0, D4p = 1, D4 = 2, D4t = 3, D8p = 4, D8 = 5, D8t = 6, D16 = 7 };
enum { MicNone = 0, MicBM800 = 1, MicLark = 2, MicS25 = 3 };

using namespace id;

// Base de voz: filtro, anti-pop, limpeza leve, compressor óptico, de-esser e plate curto.
const V voice {
    { source, 0 }, { hpfOn, 1 }, { hpfFreq, 85 }, { hpfSlope, 1 }, { popOn, 1 }, { popAmount, 50 },
    { eqcOn, 1 }, { mudFreq, 260 }, { mudGain, -2 }, { mudQ, 1.4f },
    { compOn, 1 }, { compStyle, Opto }, { compThresh, -21 }, { compRatio, 3.5f }, { compAttack, 10 }, { compRelease, 90 }, { compScHpf, 100 },
    { dsOn, 1 }, { dsFreq, 6200 }, { dsThresh, -12 }, { dsRange, 6 },
    { toneOn, 1 }, { rvbOn, 1 }, { rvbType, Plate }, { rvbDecay, 1.2f }, { rvbPredelay, 28 }, { rvbMix, 13 }, { rvbDuck, 35 },
    { rvbBassMult, 1.0f }, { rvbHighMult, 0.6f },
    { limOn, 1 }, { limCeiling, -1 } };

// Base de violão: sem afinação nem anti-pop, compressão suave, de-esser leve contra ruído de cordas.
const V guitar {
    { source, 1 }, { pitchOn, 0 }, { popOn, 0 }, { hpfOn, 1 }, { hpfFreq, 70 }, { hpfSlope, 1 },
    { eqcOn, 1 }, { mudFreq, 210 }, { mudGain, -2.5f }, { mudQ, 1.2f }, { nasalGain, 0 },
    { compOn, 1 }, { compStyle, Opto }, { compThresh, -22 }, { compRatio, 3 }, { compAttack, 20 }, { compRelease, 120 }, { compScHpf, 90 },
    { dsOn, 1 }, { dsFreq, 3800 }, { dsThresh, -8 }, { dsRange, 3 },
    { toneOn, 1 }, { rvbOn, 1 }, { rvbType, Plate }, { rvbDecay, 1.3f }, { rvbPredelay, 20 }, { rvbMix, 12 }, { rvbDuck, 20 },
    { rvbBassMult, 1.0f }, { rvbHighMult, 0.6f },
    { limOn, 1 }, { limCeiling, -1 } };

// Base de voz e violão juntos (um microfone só): filtro em 65 Hz (o Mi grave do violão fica),
// anti-pop leve, compressão suave com filtro no detector (a batida grave não abaixa a voz).
const V both {
    { source, 2 }, { pitchOn, 0 }, { harmOn, 0 }, { popOn, 1 }, { popAmount, 35 },
    { hpfOn, 1 }, { hpfFreq, 65 }, { hpfSlope, 0 },
    { eqcOn, 1 }, { mudFreq, 240 }, { mudGain, -2.5f }, { mudQ, 1.2f },
    { compOn, 1 }, { compStyle, Opto }, { compThresh, -22 }, { compRatio, 2.5f }, { compAttack, 15 }, { compRelease, 120 }, { compScHpf, 130 },
    { dsOn, 1 }, { dsFreq, 6500 }, { dsThresh, -12 }, { dsRange, 4 },
    { toneOn, 1 }, { rvbOn, 1 }, { rvbType, Plate }, { rvbDecay, 1.3f }, { rvbPredelay, 24 }, { rvbMix, 11 }, { rvbDuck, 15 },
    { rvbBassMult, 1.0f }, { rvbHighMult, 0.6f },
    { limOn, 1 }, { limCeiling, -1 } };

// Textura que realça a rouquidão.
V rasp (float drive, float blend, float freq = 2800, float dyn = 60, float character = 35)
{
    return { { gritOn, 1 }, { gritDrive, drive }, { gritBlend, blend }, { gritFreq, freq }, { gritDynamic, dyn },
             { gritCharacter, character }, { gritWidth, 1.0f } };
}
V tone (float warmth, float pres, float presHz, float air, float airHz = 11000, float q = 1.0f)
{
    return { { warmthGain, warmth }, { warmthFreq, 180 }, { presGain, pres }, { presFreq, presHz }, { presQ, q },
             { airGain, air }, { airFreq, airHz } };
}
V comp (int style, float thresh, float ratio, float att, float rel)
{
    return { { compStyle, (float) style }, { compThresh, thresh }, { compRatio, ratio }, { compAttack, att }, { compRelease, rel } };
}
// Cauda grave/aguda (x Decaimento) de cada tipo, como nos reverbs de estúdio: plate e sala com
// agudo mais vivo e grave enxuto; hall e câmara com grave mais longo e agudo que morre antes;
// mola e gated mais claros; shimmer com o agudo durando (é o brilho dele).
// Índices: 0 Plate, 1 Sala, 2 Hall, 3 Câmara, 4 Ambiente, 5 Catedral, 6 Mola, 7 Shimmer, 8 Gated.
V verb (int type, float decay, float mixPct, float pre = 28, float damp = 6500, float lowCut = 250, float bass = -1, float high = -1)
{
    static const float bassOf[] = { 1.0f, 1.0f, 1.3f, 1.15f, 0.9f, 1.4f, 0.8f, 1.1f, 1.0f };
    static const float highOf[] = { 0.6f, 0.55f, 0.45f, 0.5f, 0.6f, 0.4f, 0.7f, 0.8f, 0.7f };
    const int t = juce::jlimit (0, 8, type);
    return { { rvbOn, 1 }, { rvbType, (float) type }, { rvbDecay, decay }, { rvbMix, mixPct }, { rvbPredelay, pre },
             { rvbDamp, damp }, { rvbLowCut, lowCut },
             { rvbBassMult, bass > 0 ? bass : bassOf[t] }, { rvbHighMult, high > 0 ? high : highOf[t] } };
}
V echo (int div, float mixPct, float fb = 22, float duck = 60, float lp = 5000)
{
    return { { dlyOn, 1 }, { dlySync, 1 }, { dlyDiv, (float) div }, { dlyMix, mixPct }, { dlyFeedback, fb }, { dlyDuck, duck }, { dlyLP, lp } };
}
V tune (float speed, float humanize, float tolerance = 10, float vibrato = 30)
{
    return { { pitchOn, 1 }, { pitchMode, 0 }, { pitchSpeed, speed }, { pitchHumanize, humanize },
             { pitchTolerance, tolerance }, { pitchVibrato, vibrato }, { pitchAmount, 100 } };
}
// Amp de guitarra: tipo 0 Limpo, 1 Crunch, 2 Overdrive, 3 Distorção, 4 Fuzz; gabinete 0 Combo 1x12, 1 Stack 4x12.
V amp (int type, float drive, float tone, float mid, int cab, float mix = 100)
{
    return { { ampOn, 1 }, { ampType, (float) type }, { ampDrive, drive }, { ampTone, tone }, { ampMid, mid },
             { ampCab, (float) cab }, { ampMix, mix }, { dsOn, 0 }, { gritOn, 0 } };
}
V chorus (float rate, float depth, float mixPct, float widthPct = 100)
{
    return { { chOn, 1 }, { chRate, rate }, { chDepth, depth }, { chMix, mixPct }, { chWidth, widthPct } };
}
// Gate firme para cortar o chiado da distorção nas pausas.
const V hiGainGate { { gateOn, 1 }, { gateAuto, 1 }, { gateRange, 30 } };

V punch (float amount, float drive = 45) { return { { punchOn, 1 }, { punchAmount, amount }, { punchDrive, drive } }; }
V dbl (float amount, float width = 80, float detune = 8) { return { { dblOn, 1 }, { dblAmount, amount }, { dblWidth, width }, { dblDetune, detune } }; }

// Vocal rider: nivela sílabas e frases antes do compressor. Baladas e fala pedem mais; estilos
// em que a dinâmica faz parte do som (bossa, roda, rock) pedem pouco.
V ride (float amount, float range = 6, float speedMs = 60)
{
    return { { riderOn, 1 }, { riderAmount, amount }, { riderRange, range }, { riderSpeed, speedMs } };
}
// No violão o rider é mais lento: segue a frase do dedilhado, não cada nota.
V gtrRide (float amount, float range = 4, float speedMs = 150) { return ride (amount, range, speedMs); }
// De-breath: abaixa as respirações (dB). Quanto mais compressão, efeito ou vozes extras, mais elas aparecem.
V breath (float gainDb, float sens = 50) { return { { breathOn, 1 }, { breathGain, gainDb }, { breathSens, sens } }; }
// De-esser em banda inteira: abaixa a voz toda por um instante no "s" (mais natural em voz solo
// e nas vozes suaves); "Só agudos" (padrão) fica nos estilos brilhantes, para não apagar o ar.
const V dsWide { { dsMode, 1 } };
// Nivelador seguindo a música (só age com a base na entrada lateral; sem ela, não muda nada).
V followMusic (float pct) { return { { riderMusic, pct } }; }
// Filtro do detector do compressor (Hz): mais alto onde o grave/proximidade faria a voz afundar.
V compFilter (float hz) { return { { compScHpf, hz } }; }
// Banda dinâmica do EQ visual: só corta quando a faixa passa do limiar (aspereza, ressonância).
V dynCut (int band, float freq, float gainDb, float q, float threshDb)
{
    const int b = band - 1;
    return { { veqId (b, VeqField::On), 1 }, { veqId (b, VeqField::Type), (float) VeqBell }, { veqId (b, VeqField::Freq), freq },
             { veqId (b, VeqField::Gain), gainDb }, { veqId (b, VeqField::Q), q },
             { veqId (b, VeqField::Dyn), 1 }, { veqId (b, VeqField::Thresh), threshDb } };
}
// Banda livre do EQ visual (1 a 6). Nos cortes o ganho não conta.
V veq (int band, int type, float freq, float gainDb, float q = 0.71f)
{
    const int b = band - 1;
    return { { veqId (b, VeqField::On), 1 }, { veqId (b, VeqField::Type), (float) type }, { veqId (b, VeqField::Freq), freq },
             { veqId (b, VeqField::Gain), gainDb }, { veqId (b, VeqField::Q), q } };
}

std::vector<Preset> build()
{
    std::vector<Preset> l;
    auto add = [&] (const juce::String& cat, const juce::String& name, const juce::String& desc, V v) { l.push_back ({ cat, name, desc, std::move (v) }); };

    add ("Padrão"_u, "Padrão"_u, "Ponto de partida neutro para voz.", voice + tone (0, 2, 3000, 2)
             + ride (60) + breath (-8));

    // ---------------- Rouco presente (foco na voz rouca com presença)
    add ("Rouco Presente", "Rouco Presente", "Presença em 3 kHz e textura que destaca a rouquidão sem endurecer."_u,
         voice + tone (0.5f, 4, 3200, 2.5f, 11000, 0.9f) + rasp (35, 30) + punch (20, 40)
             + comp (Opto, -22, 3.5f, 12, 90) + verb (Plate, 1.1f, 12, 30) + echo (D8, 7, 20, 65) + V { { mudGain, -3 } }
             + breath (-8)); // sem rider: aqui a macro Controle faz esse papel (é o preset de teste das macros)
    add ("Rouco Presente", "Rasgado na Frente", "Rouquidão em evidência, voz bem à frente do arranjo."_u,
         voice + tone (1, 5, 2600, 2, 11000, 0.9f) + rasp (55, 45, 2400, 70, 50) + punch (30, 55)
             + comp (Vintage, -22, 4, 8, 80) + verb (Plate, 1.0f, 10, 25) + echo (D8, 6, 15, 70)
             + ride (50, 5) + breath (-6));
    add ("Rouco Presente", "Rouquidão Suave"_u, "Textura delicada que aparece mais nas frases fortes.",
         voice + tone (1, 3, 3000, 3) + rasp (25, 20, 3000, 85, 30) + comp (Opto, -21, 3, 14, 110)
             + verb (Plate, 1.4f, 15, 32) + echo (D4, 6, 20, 70)
             + breath (-6));
    add ("Rouco Presente", "Rouco Íntimo (perto do mic)"_u, "Para cantar perto do microfone: controla o grave do efeito proximidade.",
         voice + tone (2, 3, 3300, 2.5f) + rasp (30, 25) + comp (Opto, -22, 3, 12, 100)
             + verb (Sala, 0.7f, 10, 15) + V { { mudGain, -2.5f }, { mudFreq, 230 }, { hpfFreq, 95 } }
             + ride (50, 5, 90) + breath (-6) + compFilter (150) + dsWide + dynCut (2, 200, -4, 1.0f, -20));
    add ("Rouco Presente", "Rouco com Brilho", "Rouquidão com bastante ar em cima, estilo produção pop atual."_u,
         voice + tone (1, 3.5f, 3000, 5, 12500) + rasp (35, 28, 3200) + comp (Clean, -22, 4, 6, 70) + punch (20)
             + verb (Hall, 1.7f, 13, 40) + echo (D4p, 8, 25, 65) + V { { dsRange, 8 } }
             + ride (65) + breath (-10) + dynCut (3, 3600, -3, 2.0f, -24));

    // ---------------- MPB
    add ("MPB", "MPB Clássica"_u, "Natural e quente, com plate de estúdio."_u,
         voice + tone (1, 2, 3000, 2) + comp (Opto, -20, 3, 12, 110) + verb (Plate, 1.6f, 16, 25)
             + ride (45, 4, 100) + breath (-5) + dsWide);
    add ("MPB", "MPB Moderna", "Mais presença e brilho, com dobra sutil e delay de semínima."_u,
         voice + tone (1, 3, 3000, 3) + rasp (20, 15) + comp (Clean, -21, 4, 8, 80) + dbl (15)
             + verb (Hall, 1.8f, 14, 35) + echo (D4, 8, 22, 65)
             + ride (60) + breath (-8) + followMusic (25));
    add ("MPB", "MPB Voz e Violão"_u, "Voz próxima e acolhedora para formação voz e violão."_u,
         voice + tone (1.5f, 2.5f, 3200, 2) + rasp (20, 15) + comp (Opto, -21, 3, 14, 120) + verb (Sala, 1.0f, 12, 20)
             + ride (45, 4, 100) + breath (-5) + dsWide);

    // ---------------- Intimista / Indie BR
    add ("Intimista", "Intimista Quarto", "Voz perto, quente e aerada, como gravada no quarto com capricho.",
         voice + tone (2, 2.5f, 3500, 3.5f, 12000) + rasp (20, 18) + comp (Opto, -23, 3, 15, 130)
             + verb (Plate, 1.2f, 14, 35) + echo (D8, 6, 18, 70)
             + ride (50, 5, 90) + breath (-3) + dsWide);
    add ("Intimista", "Intimista Sussurrado", "Para cantar baixinho: compressão segura e muito ar, com 's' controlados."_u,
         voice + tone (1.5f, 2, 3500, 4.5f, 12500) + comp (Opto, -26, 5, 10, 120) + verb (Ambiente, 0.6f, 12, 10)
             + V { { dsRange, 8 }, { dnOn, 1 }, { dnReduction, 8 } }
             + ride (65, 6, 80) + dsWide + compFilter (130));
    add ("Intimista", "Indie Soul BR", "Soul brasileiro moderno: rouco, quente, com dobra discreta e delay pontuado.",
         voice + tone (2, 3.5f, 2800, 3) + rasp (30, 25, 2600) + comp (Vintage, -22, 4, 10, 90) + punch (25)
             + dbl (12) + verb (Plate, 1.5f, 15, 30) + echo (D4p, 9, 25, 60)
             + ride (55) + breath (-6));
    add ("Intimista", "Pop Romântico BR"_u, "Voz lisa e brilhante com afinação natural, para baladas pop atuais."_u,
         voice + tone (1, 3, 3200, 4, 12000) + comp (Opto, -22, 4, 8, 90) + tune (30, 50)
             + verb (Hall, 1.9f, 16, 40) + echo (D4, 10, 25, 65) + V { { dsRange, 7 } }
             + ride (65) + breath (-10) + followMusic (30));
    add ("Intimista", "Acústico Indie"_u, "Leve e orgânico, com sala curta, para sessões acústicas."_u,
         voice + tone (1.5f, 2.5f, 3000, 2.5f) + rasp (18, 15) + comp (Opto, -21, 3, 15, 120) + verb (Sala, 0.9f, 12, 18)
             + ride (45, 4, 100) + breath (-5) + dsWide);

    // ---------------- R&B
    add ("R&B", "R&B Moderno", "Lisa, brilhante e afinada, com dobra e delay pontuado em ping-pong.",
         voice + tone (1, 3, 3000, 4.5f, 13000) + comp (Clean, -23, 5, 5, 70) + tune (15, 40) + dbl (18) + punch (20)
             + verb (Hall, 2.2f, 16, 40) + echo (D8p, 10, 28, 60) + V { { dsRange, 8 } }
             + ride (70) + breath (-12) + followMusic (35) + dynCut (3, 3200, -2.5f, 2.0f, -24));
    add ("R&B", "R&B Anos 90", "Mais quente e encorpada, com plate generoso.",
         voice + tone (2.5f, 2, 2500, 2) + comp (Vintage, -21, 4, 10, 100) + verb (Plate, 1.8f, 18, 30) + echo (D4, 8, 22, 60)
             + ride (55) + breath (-8));
    add ("R&B", "R&B Lead Agudo", "Para agudos e melismas: ar extra e afinação rápida que preserva o vibrato."_u,
         voice + tone (0.5f, 2.5f, 3500, 5, 13000) + comp (Clean, -22, 4, 6, 80) + tune (10, 30, 5, 80)
             + verb (Hall, 2.0f, 15, 45) + echo (D8p, 9, 25, 60) + V { { dsRange, 8 } }
             + ride (60, 6, 50) + breath (-10) + dynCut (3, 2800, -3, 1.6f, -22));

    // ---------------- Soul
    add ("Soul", "Soul Vintage", "Compressão de válvula, rouquidão saturada e câmara analógica."_u,
         voice + tone (2, 3, 2200, 1) + rasp (40, 35, 2200, 60, 60) + comp (Vintage, -22, 6, 15, 150)
             + verb (Camara, 1.4f, 16, 20, 5000) + echo (D8, 7, 20, 60, 3500)
             + breath (-6));
    // Inspirado na estética do soul brasileiro atual (ex.: Os Garotin): compressão rápida de válvula,
    // fita saturando os médios-altos, agudo extremo contido, câmara, slapback e afinação quase invisível.
    add ("Soul", "Soul Carioca (estilo Os Garotin)", "Soul brasileiro setentista com acabamento moderno: médios na frente, rasgado de fita, câmara e slapback."_u,
         voice + tone (1.5f, 3.5f, 2400, 1, 10000, 0.9f) + rasp (40, 32, 2200, 65, 55) + comp (Vintage, -23, 5, 6, 90)
             + punch (25, 50) + dbl (12, 70, 6) + tune (45, 60, 15, 80) + verb (Camara, 1.5f, 15, 22, 5000, 220)
             + V { { dlyOn, 1 }, { dlySync, 0 }, { dlyTime, 120 }, { dlyFeedback, 10 }, { dlyMix, 9 }, { dlyPingPong, 0 },
                   { dlyLP, 3500 }, { dlyHP, 400 }, { dlyDuck, 30 }, { dsRange, 7 } }
             + ride (45, 4, 90) + breath (-6) + veq (4, VeqBell, 1200, 1.5f, 0.8f) + veq (6, VeqHighShelf, 14000, -1.5f));
    add ("Soul", "Soul Carioca Falsete (estilo Os Garotin)", "Variação para falsete: mais ar, menos rasgado, afinação que segura os agudos."_u,
         voice + tone (1.5f, 3, 2800, 3, 11000) + rasp (25, 20, 2600, 70, 45) + comp (Vintage, -23, 5, 6, 90) + dbl (15, 80, 7)
             + tune (30, 50, 10, 85) + verb (Camara, 1.7f, 17, 25, 5500, 250)
             + V { { dlyOn, 1 }, { dlySync, 0 }, { dlyTime, 120 }, { dlyFeedback, 10 }, { dlyMix, 8 }, { dlyPingPong, 0 },
                   { dlyLP, 3500 }, { dlyHP, 400 }, { dlyDuck, 30 }, { dsRange, 8 } }
             + ride (50, 5, 90) + breath (-6) + veq (4, VeqBell, 1200, 1.0f, 0.8f));
    add ("Soul", "Neo Soul", "Quente e macio, com textura leve e espaço elegante."_u,
         voice + tone (2.5f, 2.5f, 2800, 3) + rasp (25, 20) + comp (Opto, -22, 4, 12, 110) + dbl (10)
             + verb (Plate, 1.6f, 15, 30) + echo (D4p, 8, 25, 60)
             + ride (50) + breath (-8));

    // ---------------- Brasileiros
    add ("Bossa Nova", "Bossa Sussurrada", "Natural e suave, quase sem efeito, como a bossa pede.",
         voice + tone (1, 1.5f, 3000, 2.5f) + comp (Opto, -20, 2.5f, 15, 130) + verb (Sala, 0.9f, 10, 15)
             + ride (35, 3, 150) + dsWide);
    add ("Samba e Pagode", "Pagode Romântico"_u, "Voz presente e afinada para pagode romântico."_u,
         voice + tone (1, 3, 3000, 3) + comp (Clean, -21, 4, 8, 80) + tune (25, 40)
             + verb (Hall, 1.6f, 14, 35) + echo (D4, 8, 22, 65)
             + ride (60) + breath (-10) + followMusic (30));
    add ("Samba e Pagode", "Samba de Roda", "Ambiente de roda: natural, com sala curta.",
         voice + tone (1, 2.5f, 3000, 2) + rasp (20, 15) + comp (Opto, -20, 3, 12, 100) + verb (Sala, 1.0f, 12, 15)
             + ride (40, 4, 120));
    add ("Sertanejo", "Sertanejo Atual", "Bem afinada, presente e larga, com dobra e hall.",
         voice + tone (1, 4, 3500, 3) + comp (Clean, -22, 5, 6, 70) + tune (10, 30) + dbl (15)
             + verb (Hall, 2.0f, 15, 40) + echo (D4, 10, 25, 65)
             + ride (70) + breath (-12) + followMusic (40) + dynCut (3, 3500, -3, 2.0f, -24));
    add ("Gospel", "Gospel Worship", "Grande e aberta, com hall longo e delay pontuado.",
         voice + tone (1, 3, 3000, 3.5f) + comp (Opto, -22, 4, 10, 100) + tune (30, 50)
             + verb (Hall, 2.8f, 20, 45) + echo (D4p, 12, 30, 55)
             + ride (60) + breath (-10) + followMusic (35));

    // ---------------- Pop / Rock / Urbano
    add ("Pop", "Pop Brilhante", "Brilhante e firme, pronta para competir com o arranjo.",
         voice + tone (0.5f, 3.5f, 3200, 5, 12500) + comp (Clean, -22, 4, 6, 70) + punch (25) + tune (20, 40) + dbl (15)
             + verb (Plate, 1.4f, 12, 35) + echo (D8, 8, 20, 65) + V { { dsRange, 8 } }
             + ride (70) + breath (-12) + followMusic (40) + dynCut (3, 3500, -3, 2.0f, -24));
    add ("Rock", "Rock Rasgado", "Rouquidão saturada, compressão agressiva e slapback."_u,
         voice + tone (1, 4, 2500, 2) + rasp (60, 50, 2400, 50, 60) + comp (Vintage, -24, 6, 5, 70) + punch (35, 60)
             + verb (Sala, 1.0f, 10, 15)
             + V { { dlyOn, 1 }, { dlySync, 0 }, { dlyTime, 110 }, { dlyFeedback, 8 }, { dlyMix, 12 }, { dlyPingPong, 0 }, { dlyDuck, 20 } }
             + ride (40, 4) + breath (-6) + compFilter (130));
    add ("Rap e Trap", "Rap Seco na Cara", "Seca, firme e muito presente.",
         voice + tone (1, 4, 3000, 3) + comp (Clean, -24, 6, 3, 60) + punch (35, 60) + dbl (10, 60)
             + verb (Ambiente, 0.5f, 6, 5) + V { { dsRange, 8 } }
             + ride (70, 6, 35) + breath (-14) + veq (2, VeqLowShelf, 120, 1.5f) + compFilter (120));
    add ("Rap e Trap", "Trap Melódico"_u, "Afinação dura característica, ar alto e delay pontuado."_u,
         voice + tone (0.5f, 3, 3200, 5, 13000) + comp (Clean, -23, 5, 4, 60) + tune (0, 0, 0, 0)
             + verb (Hall, 2.4f, 16, 40) + echo (D4p, 14, 30, 55) + V { { dsRange, 8 } }
             + ride (65) + breath (-12) + followMusic (35));
    add ("Lo-fi", "Lo-fi Quarto", "Faixa estreita, saturada e nostálgica."_u,
         voice + tone (2, 2, 2000, -3) + rasp (35, 30, 1800, 40, 50) + comp (Vintage, -22, 5, 10, 100)
             + verb (Sala, 1.0f, 18, 20, 3500, 250, 1.0f, 0.35f) + echo (D4, 12, 30, 40, 2500) + V { { hpfFreq, 150 } }
             + veq (6, VeqHighCut, 6500, 0, 0.71f));

    // ---------------- Efeitos e apoio
    add ("Efeitos", "Afinação Robótica"_u, "Efeito de afinação dura e instantânea."_u,
         voice + tone (0, 3, 3000, 3) + tune (0, 0, 0, 0)
             + ride (60) + breath (-12));
    add ("Efeitos", "Vocal de Fundo", "Para backing vocals: mais fino, largo e afastado.",
         voice + tone (-2, 1, 3000, 3) + comp (Clean, -25, 6, 6, 80) + dbl (35, 100, 12) + verb (Hall, 2.0f, 22, 40)
             + V { { hpfFreq, 150 }, { width, 160 } }
             + ride (70) + breath (-14) + veq (2, VeqLowShelf, 250, -3));
    add ("Efeitos", "Dobra Larga (Refrão)"_u, "Abre a voz no refrão com dobra larga."_u,
         voice + tone (1, 3, 3000, 3.5f) + rasp (20, 15) + dbl (40, 100, 12) + verb (Plate, 1.5f, 14, 30) + V { { width, 150 } }
             + ride (60) + breath (-10));

    add ("Efeitos", "Shimmer Etéreo"_u, "Cauda brilhante com oitava acima, para pontes e finais atmosféricos (worship, ambient)."_u,
         voice + tone (0.5f, 2.5f, 3000, 4, 12000) + comp (Opto, -22, 4, 10, 100) + verb (7, 4.5f, 26, 40, 9000, 400)
             + echo (D4p, 10, 30, 60, 4500)
             + ride (55) + breath (-12));
    add ("Efeitos", "Eco de Fita Vintage", "Delay de fita que oscila e envelhece a cada repetição, com plate curto.",
         voice + tone (1.5f, 3, 2800, 1) + comp (Vintage, -22, 4, 10, 90) + verb (Plate, 1.0f, 10)
             + echo (D8p, 16, 40, 45, 4000) + V { { dlyMode, 1 } }
             + ride (50) + breath (-10));
    add ("Efeitos", "Delay Reverso (fim de frase)", "Repetições de trás para frente que 'puxam' a próxima frase.",
         voice + tone (1, 3, 3000, 3) + comp (Opto, -22, 4, 10, 100) + verb (Hall, 2.0f, 14)
             + echo (D4, 18, 25, 70, 6000) + V { { dlyMode, 3 } }
             + ride (50) + breath (-12));
    add ("Efeitos", "Voz Anos 80 (Gated)", "Reverb grande que corta de repente, com compressor FET na cara.",
         voice + tone (0.5f, 3.5f, 3000, 3) + comp (3, -24, 6, 2, 60) + verb (8, 3.0f, 30, 10, 8000, 300)
             + breath (-10));

    // ---------------- Harmonias (vozes extras; ajuste o Tom e a Escala da música)
    add ("Harmonias", "Coro em 3ª e 5ª"_u, "Duas vozes extras (3ª e 5ª acima) abertas no estéreo, como um coro de apoio."_u,
         voice + tone (1, 2.5f, 3000, 3) + comp (Opto, -21, 3.5f, 10, 90) + verb (Hall, 1.8f, 16, 35)
             + V { { harmOn, 1 }, { hv1On, 1 }, { hv1Interval, 6 }, { hv1Level, -7 }, { hv1Pan, -55 },
                   { hv2On, 1 }, { hv2Interval, 8 }, { hv2Level, -9 }, { hv2Pan, 55 } }
             + ride (60) + breath (-12));
    add ("Harmonias", "Gospel em Bloco", "Três vozes (3ª acima, 5ª acima e 3ª abaixo) para refrões cheios."_u,
         voice + tone (1, 3, 3000, 3) + comp (Opto, -22, 4, 10, 90) + verb (Hall, 2.2f, 18, 35)
             + V { { harmOn, 1 }, { hv1On, 1 }, { hv1Interval, 6 }, { hv1Level, -7 }, { hv1Pan, -60 },
                   { hv2On, 1 }, { hv2Interval, 8 }, { hv2Level, -9 }, { hv2Pan, 60 },
                   { hv3On, 1 }, { hv3Interval, 4 }, { hv3Level, -9 }, { hv3Pan, 0 } }
             + ride (60) + breath (-12));
    add ("Harmonias", "Oitava Abaixo (grave)", "Uma voz uma oitava abaixo, discreta, para dar corpo."_u,
         voice + tone (1.5f, 2, 3000, 2) + comp (Opto, -21, 3.5f, 10, 90) + verb (Plate, 1.3f, 13, 28)
             + V { { harmOn, 1 }, { hv1On, 1 }, { hv1Interval, 0 }, { hv1Level, -10 }, { hv1Pan, 0 }, { hv1Formant, -0.5f },
                   { hv2On, 0 }, { hv3On, 0 } }
             + ride (60) + breath (-12));

    // ---------------- Fala
    add ("Fala", "Podcast / Fala", "Voz falada limpa, nivelada e sem reverb.",
         voice + tone (1, 2.5f, 3000, 2) + comp (Opto, -22, 4, 8, 120)
             + V { { rvbOn, 0 }, { dnOn, 1 }, { dnReduction, 12 }, { gateOn, 1 }, { gateRange, 10 },
                   { riderOn, 1 }, { riderAmount, 70 }, { riderRange, 6 }, { breathOn, 1 }, { breathGain, -10 } }
             + dsWide + compFilter (120));

    // ---------------- Microfones
    add ("Microfones", "BM-800 Ajustado", "Compensa o agudo áspero e o grave magro do BM-800."_u,
         voice + tone (1.5f, 3, 3200, 1.5f) + rasp (30, 25) + comp (Opto, -22, 3.5f, 12, 90) + verb (Plate, 1.2f, 13, 30)
             + V { { micProfile, MicBM800 }, { micAmount, 100 }, { dnOn, 1 }, { dnReduction, 8 }, { dnHiss, 80 } }
             + ride (55) + breath (-8));
    add ("Microfones", "Lapela Lark A1", "Tira a ressonância do peito e devolve presença à lapela."_u,
         voice + tone (1, 2, 3200, 1.5f) + comp (Opto, -22, 4, 10, 100) + verb (Sala, 0.8f, 10, 15)
             + V { { micProfile, MicLark }, { micAmount, 100 }, { dnOn, 1 }, { dnReduction, 12 }, { gateOn, 1 } }
             + ride (70, 6, 100) + breath (-10));
    add ("Microfones", "Celular S25 Ultra", "Devolve corpo e suaviza o processamento do celular.",
         voice + tone (1, 1.5f, 3200, 1.5f) + comp (Opto, -22, 4, 10, 100) + verb (Sala, 0.8f, 10, 15)
             + V { { micProfile, MicS25 }, { micAmount, 100 }, { dnOn, 1 }, { dnReduction, 14 }, { gateOn, 1 } }
             + ride (70, 6, 100) + breath (-10));

    // ---------------- Violão
    add ("Violão"_u, "Aço - Dedilhado"_u, "Violão de aço microfonado, dedilhado: definido e com ar."_u,
         guitar + tone (1, 1.5f, 4000, 2.5f, 12000) + verb (Plate, 1.4f, 12)
             + V { { gtrString, 0 }, { gtrPickup, 0 }, { gtrAmount, 100 } }
             + gtrRide (45) + dynCut (3, 700, -2.5f, 1.2f, -26));
    add ("Violão"_u, "Aço - Batida"_u, "Violão de aço em batida: grave controlado e punch."_u,
         guitar + tone (0.5f, 2, 3500, 2) + comp (Clean, -22, 4, 15, 100) + punch (20) + verb (Sala, 0.9f, 10)
             + V { { gtrString, 0 }, { gtrPickup, 0 }, { mudGain, -3 }, { mudFreq, 220 }, { width, 130 } }
             + compFilter (140));
    add ("Violão"_u, "Aço Plugado"_u, "Violão de aço na linha (piezo): tira o fanhoso e devolve corpo."_u,
         guitar + tone (1, 1.5f, 3500, 2) + verb (Sala, 1.0f, 14)
             + V { { gtrString, 0 }, { gtrPickup, 1 }, { gtrAmount, 100 } }
             + gtrRide (40));
    add ("Violão"_u, "Nylon Bossa", "Nylon microfonado, macio e natural.",
         guitar + tone (1, 1, 3500, 2) + comp (Opto, -20, 2.5f, 20, 130) + verb (Sala, 1.1f, 12)
             + V { { gtrString, 1 }, { gtrPickup, 0 }, { mudFreq, 200 } }
             + gtrRide (40));
    add ("Violão"_u, "Nylon MPB Intimista", "Nylon próximo e aerado para MPB intimista."_u,
         guitar + tone (1, 1.5f, 3500, 2.5f) + verb (Plate, 1.4f, 14) + V { { gtrString, 1 }, { gtrPickup, 0 } }
             + gtrRide (45));
    add ("Violão"_u, "Nylon Plugado", "Nylon na linha: menos fanhoso, mais madeira.",
         guitar + tone (1.5f, 1, 3000, 2) + verb (Plate, 1.3f, 15) + V { { gtrString, 1 }, { gtrPickup, 1 } }
             + gtrRide (40));
    add ("Violão"_u, "Violão R&B / Soul"_u, "Quente e redondo, com delay pontuado discreto.",
         guitar + tone (2, 1, 3000, 1.5f) + comp (Vintage, -22, 3, 20, 120) + verb (Plate, 1.6f, 14) + echo (D8p, 6, 20, 40)
             + V { { gtrString, 0 }, { gtrPickup, 0 }, { width, 120 } }
             + gtrRide (40));
    add ("Violão"_u, "Violão Lo-fi"_u, "Abafado, saturado e nostálgico."_u,
         guitar + tone (2, 0, 3000, -4) + rasp (20, 20, 1500, 40, 50) + comp (Vintage, -22, 4, 15, 120) + verb (Sala, 1.0f, 16, 20, 3500, 250, 1.0f, 0.35f)
             + V { { gtrString, 0 }, { gtrPickup, 0 } }
             + veq (6, VeqHighCut, 5500, 0, 0.71f));
    add ("Violão"_u, "Violão Indie Brilhante"_u, "Aço com bastante brilho e hall aberto."_u,
         guitar + tone (0, 2, 4000, 4, 12000) + comp (Clean, -22, 3, 15, 100) + verb (Hall, 1.8f, 14)
             + V { { gtrString, 0 }, { gtrPickup, 0 }, { width, 130 } }
             + gtrRide (40));

    // ---------------- Som de guitarra (violão com amp, gabinete, chorus...)
    enum { AClean = 0, ACrunch, AOD, ADist, AFuzz };
    enum { Combo = 0, Stack = 1 };
    add ("Violão"_u, "Guitarra · Acústico de Palco"_u, "Violão grande de show: brilhante, comprimido, com chorus leve e hall."_u,
         guitar + tone (0.5f, 2.5f, 3500, 4, 12000) + comp (Clean, -24, 4, 10, 90) + chorus (0.5f, 30, 20) + verb (Hall, 1.8f, 14)
             + V { { gtrAmount, 100 }, { width, 130 } }
             + gtrRide (50, 5, 120));
    add ("Violão"_u, "Guitarra · Violão Elétrico"_u, "Violão plugado num amp limpo: mais médio, firme, com um toque de chorus."_u,
         guitar + amp (AClean, 20, 55, 2, Combo, 60) + tone (0, 1.5f, 3000, 1.5f) + comp (Opto, -22, 3.5f, 12, 100)
             + chorus (0.6f, 25, 15) + verb (Plate, 1.4f, 12));
    add ("Violão"_u, "Guitarra · Limpa Jazz/Soul"_u, "Guitarra limpa, quente e redonda, para soul, jazz e R&B."_u,
         guitar + amp (AClean, 25, 35, 2, Combo) + tone (1.5f, 0, 3000, -1) + comp (Opto, -22, 3, 15, 120) + verb (Plate, 1.4f, 14));
    add ("Violão"_u, "Guitarra · Limpa Funk/Pop"_u, "Limpa, brilhante e com ataque, para levadas de funk e pop."_u,
         guitar + amp (AClean, 35, 70, 1, Combo) + tone (0, 2, 3000, 2) + comp (Clean, -24, 5, 3, 60) + verb (Sala, 0.7f, 8));
    add ("Violão"_u, "Guitarra · Indie com Chorus"_u, "Limpa com chorus largo, delay pontuado e reverb aberto.",
         guitar + amp (AClean, 30, 60, 0, Combo) + chorus (0.6f, 60, 45) + comp (Opto, -22, 3, 12, 100)
             + echo (D8p, 12, 30, 40, 4000) + verb (Hall, 2.0f, 16));
    add ("Violão"_u, "Guitarra · Dream Pop"_u, "Atmosférica: chorus profundo, delay longo e reverb enorme."_u,
         guitar + amp (AClean, 25, 55, -1, Combo) + chorus (0.35f, 80, 50) + echo (D4p, 18, 45, 30, 3500) + verb (Hall, 4.0f, 28, 60)
             + V { { width, 150 } });
    add ("Violão"_u, "Guitarra · Crunch Blues"_u, "Leve rasgado de amp valvulado, que limpa quando você toca fraco.",
         guitar + amp (ACrunch, 45, 50, 2, Combo) + comp (Opto, -20, 2.5f, 20, 120) + verb (Sala, 1.0f, 12) + hiGainGate);
    add ("Violão"_u, "Guitarra · Rock Clássico"_u, "Overdrive de rock clássico com slapback curto."_u,
         guitar + amp (AOD, 60, 55, 3, Stack) + comp (Opto, -20, 2.5f, 20, 120) + verb (Sala, 0.9f, 10) + hiGainGate
             + V { { dlyOn, 1 }, { dlySync, 0 }, { dlyTime, 110 }, { dlyFeedback, 8 }, { dlyMix, 10 }, { dlyPingPong, 0 }, { dlyDuck, 20 } });
    add ("Violão"_u, "Guitarra · Distorção Pesada"_u, "Distorção alta, médios cavados e dobra larga, como guitarra gravada duas vezes."_u,
         guitar + amp (ADist, 70, 55, -3, Stack) + dbl (30, 100, 6) + comp (Clean, -20, 2, 20, 100) + verb (Sala, 0.9f, 8) + hiGainGate
             + V { { width, 140 } });
    add ("Violão"_u, "Guitarra · Fuzz Anos 70"_u, "Fuzz sujo e encorpado, com plate vintage.",
         guitar + amp (AFuzz, 60, 45, 2, Combo) + verb (Plate, 1.2f, 12, 20, 5000) + hiGainGate);
    add ("Violão"_u, "Guitarra · Funk com Phaser"_u, "Limpa e estalada, com phaser girando e compressor FET.",
         guitar + amp (AClean, 35, 70, 2, Combo) + comp (3, -24, 5, 2, 60) + verb (Sala, 0.6f, 8)
             + V { { chOn, 1 }, { chMode, 2 }, { chRate, 0.5f }, { chDepth, 60 }, { chMix, 55 } });
    add ("Violão"_u, "Guitarra · Surf com Mola"_u, "Limpa e brilhante com reverb de mola encharcado, estilo surf music.",
         guitar + amp (AClean, 30, 70, 0, Combo) + verb (6, 2.5f, 35, 5, 5000, 300) + V { { width, 110 } });
    add ("Violão"_u, "Guitarra · Flanger Jato"_u, "Overdrive com flanger lento, o 'avião passando' do rock.",
         guitar + amp (AOD, 55, 55, 2, Stack) + verb (Sala, 0.9f, 10) + hiGainGate
             + V { { chOn, 1 }, { chMode, 1 }, { chRate, 0.2f }, { chDepth, 70 }, { chMix, 50 } });
    add ("Violão"_u, "Guitarra · Solo com Delay"_u, "Para solos: overdrive com sustain, delay pontuado e hall.",
         guitar + amp (AOD, 65, 60, 4, Stack) + comp (Opto, -24, 4, 15, 150) + echo (D8p, 18, 32, 50, 4500) + verb (Hall, 2.2f, 16)
             + hiGainGate
             + gtrRide (40, 4, 120));

    // ---------------- Voz e violão (os dois no mesmo microfone, como num vídeo gravado no celular)
    // Sem afinação nem harmonias (puxariam as notas do violão junto), filtro de graves baixo para não
    // afinar o violão, compressão suave que segura a voz sem esmagar a batida e de-esser leve.
    add ("Voz e violão"_u, "Voz e Violão - Natural"_u, "Voz e violão no mesmo microfone: limpo, equilibrado e com um plate curto."_u,
         both + tone (0.5f, 1.5f, 3200, 1.5f) + verb (Plate, 1.3f, 11, 24));
    add ("Voz e violão"_u, "Voz e Violão - Celular"_u, "Gravado no celular: tira o chiado, devolve corpo e suaviza o agudo duro."_u,
         both + tone (1.5f, 1.5f, 3200, 1) + verb (Sala, 0.9f, 10, 18)
             + V { { dnOn, 1 }, { dnReduction, 10 }, { dnHiss, 70 }, { mudGain, -3 } });
    add ("Voz e violão"_u, "Voz e Violão - Intimista"_u, "Perto e quente, pouca compressão e sala pequena: luau, voz e violão de quarto."_u,
         both + tone (2, 1, 3000, 1) + comp (Opto, -24, 2, 20, 150) + verb (Sala, 0.8f, 8, 12));
    add ("Voz e violão"_u, "Voz e Violão - Ao Vivo"_u, "Som de palco: mais pegada, brilho e um hall aberto.",
         both + tone (0.5f, 2.5f, 3500, 2.5f) + comp (Opto, -24, 3, 10, 100) + verb (Hall, 2.0f, 15, 30) + V { { width, 120 } });
    add ("Voz e violão"_u, "Voz e Violão - Roda"_u, "Samba e pagode de roda: batida na frente, médio vivo e ambiente.",
         both + tone (0, 2, 2800, 1.5f) + comp (Clean, -22, 3, 12, 90) + punch (20) + verb (Ambiente, 0.7f, 10, 10));
    return l;
}
} // namespace

const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> list = build();
    return list;
}

int presetMode (const Preset& p)
{
    if (p.category == "Violão"_u) return GuitarMode;
    if (p.category == "Voz e violão"_u) return BothMode;
    return VoiceMode;
}

int firstPresetOfMode (int mode)
{
    const auto& list = factoryPresets();
    for (int i = 0; i < (int) list.size(); ++i)
        if (presetMode (list[(size_t) i]) == mode) return i;
    return 0;
}

bool keptAcrossPresets (const juce::String& pid)
{
    // Coisas da gravação e da música, não do som: Tom e Escala (afinação e harmonias), microfone
    // e o volume que chega. O preset só muda esses se ele mesmo disser um valor.
    static const juce::StringArray kept { id::pitchKey, id::pitchScale, id::micProfile, id::micAmount,
                                          id::inGain, id::autoLevel, id::autoLevelTarget };
    return kept.contains (pid);
}

void applyPreset (juce::AudioProcessorValueTreeState& apvts, const Preset& p)
{
    for (auto* prm : apvts.processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
            if (! keptAcrossPresets (r->getParameterID()))
                r->setValueNotifyingHost (r->getDefaultValue());

    for (auto& [pid, value] : p.values)
        if (auto* r = apvts.getParameter (pid))
            r->setValueNotifyingHost (r->convertTo0to1 (value));
}

juce::File userPresetFolder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Milion").getChildFile ("Presets");
    f.createDirectory();
    return f;
}

juce::Array<juce::File> userPresets()
{
    auto files = userPresetFolder().findChildFiles (juce::File::findFiles, false, "*.milionpreset");
    files.sort();
    return files;
}

bool saveUserPreset (juce::AudioProcessorValueTreeState& apvts, const juce::String& name)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    if (xml == nullptr) return false;
    xml->setAttribute ("presetName", name);
    return xml->writeTo (userPresetFolder().getChildFile (juce::File::createLegalFileName (name) + ".milionpreset"));
}

bool loadUserPreset (juce::AudioProcessorValueTreeState& apvts, const juce::File& f)
{
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return false;
    apvts.replaceState (juce::ValueTree::fromXml (*xml));
    return true;
}
} // namespace milion
