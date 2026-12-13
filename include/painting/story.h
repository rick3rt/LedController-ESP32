#pragma once

#include "effects.h"

// The painting's story told in light: a day and a night in the valley below
// the volcanoes (src/painting/story.cpp). The story text lives in the app.

constexpr uint8_t NUM_STORY_SCENES = 9;
extern const char *const STORY_SCENES[];
extern const char *const STORY_PLAY_MODES[];

// In this order: the scene showing (moves along as the story plays; set it to
// jump there), whether to play on or stay on that scene, and how long the
// whole story takes.
#define STORY_PARAMS                                                              \
    {"scene", "Scene", 0, NUM_STORY_SCENES - 1, 0, STORY_SCENES, NUM_STORY_SCENES}, \
        {"hold", "Play", 0, 1, 0, STORY_PLAY_MODES, 2},                           \
        {"minutes", "Story length (minutes)", 2, 60, 12, nullptr, 0}

void story(RenderCtx &c);
