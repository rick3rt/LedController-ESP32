#include "story.h"
#include "config.h"
#include "fxmath.h"
#include "layout.h"

// A day and a night in the valley below the volcanoes, one scene per chapter
// of the story in the app (src/story/chapters.ts).
//
// The LEDs sit behind the mat and shine inward, so each one lights the part of
// the painting next to it: the top edge the sky and the palm crowns, the sides
// at mid-height the mountains, the right side lower down the village, the
// bottom right the river. Scenes are written against those zones (see Led).
//
// A scene is a pure function of an LED, the scene's progress and the time, so
// two can be mixed while one fades into the next. The app's mock device has a
// JavaScript copy in tools/mock-device/story.mjs: change both together.

const char *const STORY_SCENES[] = {"Night", "Dawn", "Village", "River", "Wind", "Volcano", "Storm", "Sunset", "Fireflies"};
const char *const STORY_PLAY_MODES[] = {"Whole story", "Stay on this scene"};
static_assert(sizeof(STORY_SCENES) / sizeof(STORY_SCENES[0]) == NUM_STORY_SCENES, "update NUM_STORY_SCENES");

namespace
{
    using namespace fx;

    // --- where each LED shines -----------------------------------------------

    struct Led
    {
        uint16_t i;
        Side side;
        float x, y;    // 0..1, origin top-left
        float u;       // distance along the frame from the bottom-left corner, counter-clockwise, in painting heights
        float sky;     // 1 where the LED lights the sky, 0 below the mountains
        float alt;     // how high in the sky: 1 at the top edge, 0 at the horizon
        float land;    // 1 - sky
        float horizon; // the mountain line on both sides, where the sun rises and sets
        float palms;   // the two palm crowns, top left
        float village; // the huts, right side
        float water;   // the river: bottom right, low on the right, the bend on the left
        float flow;    // along the river, 0 at the bend to 1 where it leaves on the right
        bool star;
    };
    Led leds[NUM_LEDS];
    float aspect = 1; // painting width / height

    void initGeometry()
    {
        aspect = layout::aspect();
        for (uint16_t i = 0; i < NUM_LEDS; i++)
        {
            const LedPos &p = layout::pos(i);
            Led &L = leds[i];
            L.i = i;
            L.side = p.side;
            L.x = p.x / 255.0f;
            L.y = p.y / 255.0f;
            const bool top = p.side == Side::Top, bottom = p.side == Side::Bottom;
            const bool left = p.side == Side::Left, right = p.side == Side::Right;
            const bool upright = left || right;
            L.u = bottom  ? L.x * aspect
                  : right ? aspect + (1 - L.y)
                  : top   ? aspect + 1 + (1 - L.x) * aspect
                          : 2 * aspect + 1 + L.y;
            L.sky = top ? 1 : upright ? 1 - smooth(0.30f, 0.44f, L.y) : 0;
            L.alt = top ? 1 : upright ? clamp01(1 - L.y / 0.44f) : 0;
            L.land = 1 - L.sky;
            L.horizon = upright ? bump(L.y, 0.43f, 0.09f) : 0;
            L.palms = top ? smooth(0.12f, 0.25f, L.x) * (1 - smooth(0.68f, 0.82f, L.x)) : left ? bump(L.y, 0.22f, 0.12f) : 0;
            L.village = right ? bump(L.y, 0.72f, 0.08f) : 0;
            L.water = bottom ? smooth(0.35f, 0.55f, L.x) : right ? smooth(0.76f, 0.84f, L.y) : left ? 0.7f * bump(L.y, 0.81f, 0.04f) : 0;
            L.flow = bottom ? 0.1f + 0.75f * L.x : right ? 0.85f + 0.6f * (1 - L.y) : 0;
            L.star = hash(i + 1) % 3 == 0;
        }
    }

    // --- scenes --------------------------------------------------------------
    // t: progress through the scene, 0..1. sec: seconds since it appeared.

    const Col NIGHT_SKY{2, 5, 26}, NIGHT_LAND{1, 2, 11}, STARLIGHT{150, 170, 255}, WATER{10, 80, 230};

    Col stars(const Led &L, float sec, float amount)
    {
        if (!L.star)
            return {0, 0, 0};
        float tw = noise(sec * 0.8f, 100 + L.i);
        return STARLIGHT * (L.sky * amount * (0.1f + 0.9f * tw * tw * tw) * 0.45f);
    }

    Col daylightWater(const Led &L, float sec, float speed) { return WATER * (0.6f + 0.4f * wave(L.flow * 5 - sec * speed)); }

    // Stars over the mountains, the moon in the empty top-right corner of the
    // sky, moonlight on the river.
    Col night(const Led &L, float, float sec)
    {
        float moon = L.side == Side::Top ? bump(L.x, 0.9f, 0.1f) : L.side == Side::Right ? bump(L.y, 0.06f, 0.1f) : 0;
        Col c = mix(NIGHT_LAND, NIGHT_SKY, L.sky);
        c = c + Col{40, 50, 90} * moon;
        c = c + stars(L, sec, 1);
        c = c + Col{4, 14, 50} * (L.water * noise(sec * 0.6f - L.flow * 5, 7));
        return c;
    }

    // The sky lights up from behind the mountains, violet to rose to gold, the
    // horizon running ahead of the top. Then the palm crowns catch the sun.
    const Col DAWN[] = {{2, 5, 26}, {40, 14, 80}, {200, 50, 80}, {255, 120, 50}, {255, 180, 90}};
    Col dawn(const Led &L, float t, float sec)
    {
        float k = clamp01(t * 1.35f - L.alt * 0.35f);
        Col c = mix(mix(NIGHT_LAND, Col{40, 40, 90}, smooth(0.2f, 1, t)), ramp(DAWN, 5, k), L.sky);
        c = c + Col{255, 150, 40} * (L.horizon * smooth(0.45f, 0.9f, t) * 0.8f);
        c = c + Col{255, 170, 60} * (L.palms * smooth(0.55f, 0.95f, t) * 0.5f);
        c = c + stars(L, sec, 1 - smooth(0, 0.4f, t));
        return c;
    }

    // The valley is still in the mountains' shadow. Cooking fires flicker in
    // the huts; smoke drifts up past the pines.
    Col village(const Led &L, float t, float sec)
    {
        Col c = mix(Col{8, 24, 26}, mix(Col{90, 60, 80}, Col{80, 110, 180}, t), L.sky);
        c = mix(c, daylightWater(L, sec, 0.2f) * 0.4f, L.water);
        float fire = 0.6f + 0.4f * noise(sec * 7, 300 + L.i / 2); // neighbours flicker together
        c = mix(c, Col{255, 110, 20} * fire, L.village);
        if (L.side == Side::Right)
            c = mix(c, Col{110, 110, 120}, bump(L.y, 0.57f, 0.08f) * wave(L.y * 6 + sec * 0.25f) * 0.6f);
        return c;
    }

    // The sun climbs over the peaks. Mist lifts off the fields; the river
    // glitters and runs round the bend and down towards you.
    Col river(const Led &L, float t, float sec)
    {
        Col sky = mix(Col{255, 200, 140}, Col{120, 170, 255}, smooth(0, 0.5f, t));
        Col c = mix(Col{30, 110, 50}, sky, L.sky);
        c = mix(c, Col{170, 180, 200}, L.land * 0.5f * (1 - smooth(0, 0.5f, t)));
        float ripple = wave(L.flow * 5 - sec * 0.35f);
        float glint = powf(noise(sec * 3, 200 + L.i), 6);
        Col water = WATER * (0.55f + 0.45f * ripple) + Col{200, 230, 255} * glint;
        return mix(c, water, L.water);
    }

    // Noon. Gusts make the palms dance, light and leaf shadow racing across
    // the crowns. The wind grows and clouds gather.
    Col wind(const Led &L, float t, float sec)
    {
        float gust = 0.4f + 0.6f * t;
        Col c = mix(Col{40, 130, 40}, Col{255, 230, 180}, L.sky);
        float along = L.side == Side::Top ? L.x : -L.y;
        float sway = noise(along * 7 - sec * (0.8f + 1.8f * gust), 400);
        c = mix(c, Col{140, 210, 60} * (0.25f + 0.75f * sway), L.palms * 0.85f);
        c = mix(c, daylightWater(L, sec, 0.3f + 0.5f * gust), L.water);
        c = mix(c, Col{70, 80, 100}, L.sky * 0.6f * smooth(0.7f, 1, t));
        return c;
    }

    // The air goes heavy. The fire inside the mountain breathes, faster and
    // brighter, until it bursts and sparks fly up. Then it settles.
    Col volcano(const Led &L, float t, float sec)
    {
        float dusk = smooth(0, 0.3f, t);
        Col c = mix(mix(Col{30, 90, 40}, Col{25, 8, 6}, dusk), mix(Col{90, 95, 115}, Col{70, 35, 40}, dusk), L.sky);
        float grow = smooth(0.1f, 0.55f, t) * (1 - 0.6f * smooth(0.8f, 1, t));
        float breath = wave(sec / (3 - 1.5f * grow));
        float erupt = bump(t, 0.65f, 0.07f);
        float flicker = 0.6f + 0.4f * noise(sec * 12, 500 + L.i / 2);
        Col glow = Col{255, 45, 0} * (grow * (0.3f + 0.7f * breath)) + Col{255, 160, 40} * (erupt * flicker);
        c = c + glow * (L.horizon + 0.3f * L.water + 0.5f * erupt * L.sky);
        if (L.side == Side::Left || L.side == Side::Right)
            for (uint8_t j = 0; j < 4; j++) // embers rising up the sides
            {
                float life = frac(hashf(600 + (uint32_t)L.side, j) + sec * (0.25f + 0.1f * j));
                c = c + Col{255, 90, 10} * (bump(L.y, 0.5f - life * 0.55f, 0.025f) * (1 - life) * (0.4f * grow + erupt));
            }
        return c;
    }

    // 0..1 brightness of lightning: now and then a double flash.
    float lightning(float sec)
    {
        const float SLOT = 2.5f;
        int32_t slot = (int32_t)floorf(sec / SLOT);
        uint32_t h = hash((uint32_t)slot * 7919u + 3u);
        if ((h & 0xff) > 90)
            return 0;
        float dt = sec - slot * SLOT - (h >> 8) % 1000 / 1000.0f * 1.5f;
        if (dt < 0 || dt > 0.8f)
            return 0;
        if (dt < 0.05f)
            return 1;
        if (dt < 0.1f)
            return 0.15f;
        if (dt < 0.18f)
            return 0.8f;
        return 0.8f * expf(-(dt - 0.18f) * 10);
    }

    // Lightning over the peaks, rain running down the sides and drumming on
    // the palm leaves, the river swelling. The fire dies; the clouds break.
    Col storm(const Led &L, float t, float sec)
    {
        float rain = smooth(0, 0.15f, t) * (1 - smooth(0.8f, 1, t));
        Col c = mix(Col{6, 12, 22}, Col{18, 22, 40}, L.sky);
        c = c + Col{200, 30, 0} * (L.horizon * 0.5f * (1 - smooth(0, 0.3f, t)));
        if (L.side == Side::Left || L.side == Side::Right)
            for (uint8_t j = 0; j < 5; j++) // drops with a trail above them
            {
                float y = frac(hashf(700 + (uint32_t)L.side, j) + sec * (0.6f + 0.15f * j)) * 1.3f - 0.15f;
                float d = y - L.y;
                c = c + Col{80, 100, 150} * ((d >= 0 ? expf(-d / 0.06f) : bump(d, 0, 0.02f)) * rain);
            }
        if (L.side == Side::Top)
            c = c + Col{70, 90, 140} * (powf(noise(sec * 9, 800 + L.i), 8) * rain * 2);
        c = c + Col{10, 40, 120} * (L.water * rain * (0.6f + 0.4f * wave(L.flow * 8 - sec * 0.9f)));
        c = c + Col{200, 210, 255} * (lightning(sec) * rain * (L.sky + 0.3f * L.land));
        c = c + Col{255, 120, 60} * (L.horizon * 0.6f * smooth(0.75f, 1, t));
        return c;
    }

    // The washed sky burns gold, pink, then violet; the valley goes deep blue
    // and the sun's last light sits on the mountain line.
    const Col SUNSET[] = {{255, 150, 70}, {255, 80, 70}, {200, 40, 110}, {60, 20, 90}};
    Col sunset(const Led &L, float t, float sec)
    {
        Col c = mix(mix(Col{30, 60, 230}, Col{10, 20, 120}, t), ramp(SUNSET, 4, t), L.sky);
        c = c + Col{255, 130, 30} * (L.horizon * (1 - smooth(0.3f, 0.85f, t)) * (0.85f + 0.15f * wave(sec * 0.1f)));
        c = c + Col{60, 90, 255} * (L.water * powf(noise(sec * 2, 900 + L.i), 5) * 0.6f);
        return c;
    }

    // Dusk turns to night. Fireflies drift and blink over the fields and the
    // river bank; the stars come back.
    Col fireflies(const Led &L, float t, float sec)
    {
        Col c = mix(mix(Col{8, 12, 60}, NIGHT_LAND, smooth(0, 0.5f, t)), mix(Col{40, 15, 80}, NIGHT_SKY, smooth(0, 0.6f, t)), L.sky);
        const float around = 2 * aspect + 2;
        for (uint8_t j = 0; j < 8; j++)
        {
            float home = -0.45f + hashf(1000, j) * (aspect + 0.9f); // somewhere along the lower half of the frame
            float pos = home + 0.12f * sinf(sec * (0.15f + 0.05f * j) + j);
            float d = fmodf(L.u - pos + around * 1.5f, around) - around / 2;
            float blink = powf(wave(sec / (3 + j % 4) + hashf(1001, j)), 10);
            c = c + Col{170, 255, 30} * (bump(d, 0, 0.04f) * blink * L.land);
        }
        c = c + stars(L, sec, smooth(0.4f, 1, t));
        return c;
    }

    struct Scene
    {
        float weight; // share of the story's length
        Col (*color)(const Led &, float t, float sec);
    };
    const Scene SCENES[NUM_STORY_SCENES] = {
        {1.0f, night}, {1.3f, dawn}, {1.0f, village}, {1.0f, river}, {1.0f, wind},
        {1.0f, volcano}, {1.1f, storm}, {1.3f, sunset}, {1.0f, fireflies},
    };

    // --- playing -------------------------------------------------------------

    constexpr float FADE = 0.3f;            // part of the shorter scene spent fading into the next
    constexpr uint32_t PICK_FADE_MS = 1500; // when someone picks a scene

    float sceneMs(uint8_t k, uint8_t minutes)
    {
        float total = 0;
        for (const auto &s : SCENES)
            total += s.weight;
        return minutes * 60000.0f * SCENES[k].weight / total;
    }
}

void story(RenderCtx &c)
{
    enum { SCENE, HOLD, MINUTES }; // see STORY_PARAMS
    static bool ready = false;
    static uint8_t scene, shown; // playing, and showing (the next one once it is half faded in)
    static float into;           // how far through `scene`, 0..1
    static uint32_t last, since, nextSince; // when scene / next appeared, for their animations
    static bool fading;
    static uint32_t pickedAt;
    static CRGB from[NUM_LEDS]; // what was showing when a scene was picked

    if (!ready)
    {
        initGeometry();
        ready = true;
    }
    const uint16_t n = min<uint16_t>(c.n, NUM_LEDS);
    const bool hold = c.p[HOLD];
    const uint8_t minutes = c.p[MINUTES];

    if (c.first || c.p[SCENE] != shown || (hold && scene != c.p[SCENE]))
    {
        // Started, or a scene was picked: begin it, crossfading from what was showing.
        scene = shown = min<uint8_t>(c.p[SCENE], NUM_STORY_SCENES - 1);
        into = 0;
        since = c.now;
        fading = false;
        memcpy(from, c.leds, n * sizeof(CRGB));
        pickedAt = c.now;
    }
    else
    {
        into += (c.now - last) / sceneMs(scene, minutes);
        if (into >= 1)
        {
            into = into < 2 ? into - 1 : 0;
            scene = hold ? scene : (scene + 1) % NUM_STORY_SCENES;
            since = fading ? nextSince : c.now;
            fading = false;
        }
    }
    last = c.now;

    // Each scene fades in over the end of the one before, so its progress
    // runs from the start of that fade to the end of its own fade out.
    const uint8_t prev = hold ? scene : (scene + NUM_STORY_SCENES - 1) % NUM_STORY_SCENES;
    const uint8_t next = hold ? scene : (scene + 1) % NUM_STORY_SCENES;
    const float len = sceneMs(scene, minutes), nextLen = sceneMs(next, minutes);
    const float fadeIn = FADE * min(sceneMs(prev, minutes), len);
    const float fadeOut = FADE * min(len, nextLen);
    const float at = into * len;
    const float t = (at + fadeIn) / (len + fadeIn);
    const float toNext = clamp01((at - (len - fadeOut)) / fadeOut);
    if (toNext > 0 && !fading)
    {
        fading = true;
        nextSince = c.now;
    }
    const float tNext = toNext * fadeOut / (nextLen + fadeOut);
    const float sec = (c.now - since) / 1000.0f, secNext = (c.now - nextSince) / 1000.0f;
    const float mixNext = smooth(0, 1, toNext);
    const float pick = clamp01((c.now - pickedAt) / (float)PICK_FADE_MS);

    for (uint16_t i = 0; i < n; i++)
    {
        Col col = SCENES[scene].color(leds[i], t, sec);
        if (mixNext > 0)
            col = mix(col, SCENES[next].color(leds[i], tNext, secNext), mixNext);
        CRGB out = rgb(col);
        c.leds[i] = pick < 1 ? blend(from[i], out, pick * 255) : out;
    }

    // While the whole story plays the scene param follows along, so apps can show where it is.
    if (!hold)
        c.p[SCENE] = shown = toNext < 0.5f ? scene : next;
}
