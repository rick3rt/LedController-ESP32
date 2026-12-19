#include "presets.h"
#include "effects.h"

namespace presets
{
    using namespace effects;

    // Grouped by effect: the app lists them that way. Extras (true at the
    // end) are listed apart, out of the way. Which looks an
    // effect uses, and what Amount and Colour change mean for it, is in
    // EFFECTS[] in effects.cpp. Fade 0..255 runs from a flash of ~30 ms to
    // a slow fall of ~1.5 s.
    constexpr Preset LIST[COUNT] = {
        // name                     effect        hue, speed, fade, mirror, range, amount, colour change
        {"Rainbow (no audio)",      RAINBOW,    {  0,  60,   0,   0,  30,   0,   0}},
        {"Level meter",             LEVEL,      {  0, 128,  60,   1,  30,   0,   0}},
        {"Level from the start",    LEVEL,      {  0, 128,  40,   0,  24,   0,   0}},
        {"Spectrum",                SPECTRUM,   {  0, 128,  90,   1,  30,   0, 170}},
        {"Spectrum punchy",         SPECTRUM,   {  0, 128,  25,   1,  18,   0, 170}},
        {"Spectrum ice",            SPECTRUM,   {130, 128,  50,   1,  24,   0,  60}},
        {"Beat flash",              BEAT_FLASH, {  0, 128,  70,   1,  30,   0, 150}},
        {"Beat flash red",          BEAT_FLASH, {  0, 128,  35,   0,  30,   0,   0}},
        {"Ripples",                 RIPPLES,    {  0, 110, 120,   1,  30, 100, 160}, true},
        {"Ripples fast",            RIPPLES,    {  0, 230,  40,   0,  30, 180, 255}, true},
        {"Flow",                    FLOW,       {  0, 128,   0,   1,  30,   0,   0}, true},
        {"Flow fast",               FLOW,       {  0, 255,   0,   1,  20,   0,   0}, true},
        {"Bass glow",               GLOW,       {  0, 128,  80,   1,  30,   0,   0}},
        {"Strobe white",            STROBE,     {  0,   0,  15,   0,  30, 140,   0}},
        {"Strobe colour",           STROBE,     {  0,   0,  25,   0,  30, 140, 200}},
        {"Strobe kicks only",       STROBE,     {  0,   0,  20,   0,  30,   0,   0}},
        {"Beat cut",                BEAT_CUT,   {  0,   0,  50,   0,  24, 120, 160}},
        {"Beat cut hard",           BEAT_CUT,   {  0,   0,  10,   0,  18, 200, 255}},
        {"Segments",                SEGMENTS,   {  0,   0,  40,   0,  30,  73, 200}},
        {"Ping-pong",               SEGMENTS,   {  0,   0,  30,   0,  30,   0, 128}},
        {"Blocks",                  SEGMENTS,   {  0,   0,  30,   1,  30, 182, 255}},
        {"Band hits",               BAND_HITS,  {  0,   0,  35,   1,  30, 140, 200}},
        {"Band hits sensitive",     BAND_HITS,  {  0,   0,  20,   0,  24, 230, 255}},
        {"Comets",                  COMETS,     {  0, 150,  90,   0,  30, 120, 140}, true},
        {"Comets from the centre",  COMETS,     {  0, 120,  70,   1,  30, 120, 140}, true},
        {"Meteor shower",           COMETS,     {  0, 230,  50,   0,  30, 230, 255}},
        {"Confetti",                CONFETTI,   {  0,   0,  60,   0,  30, 128, 255}, true},
        {"Confetti storm",          CONFETTI,   {  0,   0,  25,   0,  30, 255, 255}, true},
        {"Layers",                  LAYERS,     {  0,  90,  70,   0,  30, 110,  90}},
        {"Layers ocean",            LAYERS,     {140,  60, 110,   0,  30,  70,  40}},
        {"Drums",                   DRUMS,      {  0,   0,  45,   0,  30, 140, 128}},
        {"Shelf split",             SPLIT,      {  0,  90,  70,   0,  30, 110, 140}},
        {"Shelf split warm",        SPLIT,      {240, 60,  90,   0,  30,  80,  50}},
        {"Bass vs treble",          ENDS,       {  0,   0,  80,   0,  30,   0, 140}},
    };

    static_assert(LIST[FIRST].effect == BEAT_CUT, "FIRST should be Beat cut");
}
