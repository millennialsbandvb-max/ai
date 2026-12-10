/* Light Show: an insert effect that turns a track's playing into a light show on DMX lights (the user's RGBW fixtures,
 * 4 channels each from channel 1), through the same Enttec box as thinkin DMX (dmx_out.h's shared bus: every DMX
 * plugin's lights are merged, highest takes precedence; one of them sends).
 * MPC gives insert effects no MIDI, so it works from what it can get:
 *   - Listen: the track's sound. Drums: kick (low band), snare (mids + highs), hats (highs alone), crashes (highs that
 *     ring); Bass: the note (YIN, pitch class) and how loud; Keys: the notes sounding (a 12-note chroma from an FFT) and
 *     how loud; Full Mix: all of them at once;
 *   - MIDI File: a .mid on a drive (an MPC sequence exported, or written in any DAW), played in time with MPC's
 *     transport (the host's beat position); its tracks are sorted into Drums (channel 10 or by name / notes), Bass,
 *     Keys and Lights (channel 16, or a track named lights / dmx / show: notes switch lights directly, see HELP), each
 *     overridable;
 *   - Both.
 * A Show decides what each part does: drum hits flash / step colours / strobe on chosen lights (all, odd, even, outer,
 * inner, left, right, centre, a chase, random, toms swept across), bass and keys hold colours by pitch (a note's pitch
 * class = its hue) or fixed ones, over a background. 34 shows (SHOWS[]); "Same Show Everywhere" keeps every Light Show
 * instance on one show, so a Light Show on the drums, one on the bass and one on the keys make one show together.
 * Audio passes through untouched (cleaned of NaNs). Our own code. */
#include <ctype.h>
#include <pthread.h>

#include "vocal_core.h"
#include "dmx_out.h"

#define MAXL 32          /* lights */
#define MAXFILES 200
#define MAXFT 32         /* a MIDI file's parts (track x channel) */
#define MAXEV 200000

static const char *const SOURCES[] = {"Listen", "MIDI File", "Both"};
static const char *const ROLES[] = {"Full Mix", "Drums", "Bass", "Keys"};
static const char *const LAYOUTS[] = {"RGBW (4 ch)", "RGB (3 ch)"};
static const char *const TROLES[] = {"Auto", "Drums", "Bass", "Keys", "Lights", "Off"};
enum { R_AUTO, R_DRUMS, R_BASS, R_KEYS, R_LIGHTS, R_OFF };
enum {
    kStatus, kShow, kShowPrev, kShowNext, kShowInfo, kSource, kRole, kSens, kHeard,
    kBright, kBg, kSpeed, kHue, kShared, kTest, kBlack,
    kFile, kFilePrev, kFileNext, kFileInfo, kTrk, kTrkPrev, kTrkNext, kTrkRole, kLoop, kHelp1, kHelp2, kHelp3,
    kLights, kLayout, kStart, kPort, kPortPrev, kPortNext, kBox, kSent1, kSent2, kNumParams
};
#define RO(k, n) PRESET(k, n)
static const ParamDef P[kNumParams] = {
    [kStatus] = RO("status", "Status"),
    [kShow] = PRESET("show", "Show"), [kShowPrev] = BUTTON("show_prev", "Show <"), [kShowNext] = BUTTON("show_next", "Show >"),
    [kShowInfo] = RO("show_info", "Show Info"),
    [kSource] = OPT("source", "Source", SOURCES, 0), [kRole] = OPT("role", "Listen To", ROLES, 0),
    [kSens] = PCT("sens", "Sensitivity", 60), [kHeard] = RO("heard", "Heard"),
    [kBright] = PCT("bright", "Brightness", 100), [kBg] = PCT("bg", "Background", 100),
    [kSpeed] = LIN("speed", "Decay", 0.25f, 4, 1, "x"), [kHue] = LIN("hue", "Hue", 0, 360, 0, ""),
    [kShared] = TOGGLE("shared", "Same Show Everywhere", 1), [kTest] = BUTTON("test", "Test Lights"),
    [kBlack] = TOGGLE("black", "Blackout", 0),
    [kFile] = PRESET("file", "MIDI File"), [kFilePrev] = BUTTON("file_prev", "MIDI File <"), [kFileNext] = BUTTON("file_next", "MIDI File >"),
    [kFileInfo] = RO("file_info", "File Info"),
    [kTrk] = PRESET("trk", "Part"), [kTrkPrev] = BUTTON("trk_prev", "Part <"), [kTrkNext] = BUTTON("trk_next", "Part >"),
    [kTrkRole] = OPT("trk_role", "Part Is", TROLES, 0), [kLoop] = TOGGLE("loop", "Loop File", 1),
    [kHelp1] = RO("help1", "Help 1"), [kHelp2] = RO("help2", "Help 2"), [kHelp3] = RO("help3", "Help 3"),
    [kLights] = INTP("lights", "Lights", 1, MAXL, 4, ""), [kLayout] = OPT("layout", "Light Layout", LAYOUTS, 0),
    [kStart] = INTP("start", "Start Channel", 1, 509, 1, ""),
    [kPort] = PRESET("port", "Port"), [kPortPrev] = BUTTON("port_prev", "Port <"), [kPortNext] = BUTTON("port_next", "Port >"),
    [kBox] = OPT("box", "Box", BOXES, 0), [kSent1] = RO("sent1", "Out 1-8"), [kSent2] = RO("sent2", "Out 9-16"),
};
static int is_text(int i) {
    return i == kStatus || i == kShowInfo || i == kHeard || i == kFileInfo || i == kHelp1 || i == kHelp2 || i == kHelp3 || i == kSent1 || i == kSent2;
}

/* ==== the shows ================================================================================================ */
enum { W_NONE, W_ALL, W_ODD, W_EVEN, W_OUTER, W_INNER, W_LEFT, W_RIGHT, W_CENTER, W_CHASE, W_RANDOM, W_SWEEP };
enum { H_FLASH, H_STROBE, H_STEP, H_DIP };      /* flash a colour; a short hard white-ish burst; the next palette colour; dark */
enum { C_OFF, C_PITCH, C_FIXED, C_SPREAD, C_PAL };   /* bass / keys: hue by pitch; a colour; keys' notes one per light; the palette */
typedef struct { unsigned char w, h, c[4]; float decay; } Hit;
typedef struct { unsigned char w, m, c[4]; float level; } Cont;
typedef struct {
    const char *name, *info;
    unsigned char bg[4]; float drift;                /* background, its hue turning (degrees a second) */
    unsigned char pal[6][4]; int npal;
    Hit kick, snare, hat, tom, crash, ride, perc;
    Cont bass, keys;
} Show;
#define RED {255, 0, 0, 0}
#define ORANGE {255, 70, 0, 0}
#define AMBER {255, 130, 0, 0}
#define GOLD {255, 170, 0, 60}
#define YELLOW {255, 220, 0, 0}
#define LIME {140, 255, 0, 0}
#define GREEN {0, 255, 0, 0}
#define TEAL {0, 255, 130, 0}
#define CYAN {0, 220, 255, 0}
#define SKY {0, 110, 255, 0}
#define BLUE {0, 0, 255, 0}
#define PURPLE {130, 0, 255, 0}
#define MAGENTA {255, 0, 200, 0}
#define PINK {255, 30, 110, 0}
#define WHITE {0, 0, 0, 255}
#define WARM {255, 110, 10, 160}
#define COOL {0, 70, 255, 180}
#define FULL {255, 255, 255, 255}
#define NOC {0, 0, 0, 0}
#define HX {W_NONE, H_FLASH, NOC, 0}
#define CX {W_NONE, C_OFF, NOC, 0}
static const Show SHOWS[] = {
    {"Full Band", "Kick red, snare white, hats cyan chase, toms amber across, crash wash; bass and keys hold colours by pitch",
     {0, 0, 30, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, RED, 0.25f}, {W_ALL, H_FLASH, WHITE, 0.2f}, {W_CHASE, H_FLASH, CYAN, 0.12f}, {W_SWEEP, H_FLASH, AMBER, 0.3f},
     {W_ALL, H_FLASH, FULL, 1.4f}, {W_CENTER, H_FLASH, SKY, 0.4f}, {W_RANDOM, H_FLASH, MAGENTA, 0.2f},
     {W_INNER, C_PITCH, NOC, 0.7f}, {W_ALL, C_PITCH, NOC, 0.45f}},
    {"Drums Classic", "Drums only: kick red + white all, snare white, hats cyan on the outer lights, toms amber across, crash wash, ride blue",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, {255, 0, 0, 120}, 0.22f}, {W_ALL, H_FLASH, WHITE, 0.18f}, {W_OUTER, H_FLASH, CYAN, 0.1f}, {W_SWEEP, H_FLASH, AMBER, 0.3f},
     {W_ALL, H_FLASH, FULL, 1.6f}, {W_CENTER, H_FLASH, BLUE, 0.4f}, {W_CHASE, H_FLASH, LIME, 0.2f}, CX, CX},
    {"Drums + Bass", "Drums on the outer lights, bass colour by pitch on the inner ones",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_OUTER, H_FLASH, RED, 0.25f}, {W_OUTER, H_FLASH, WHITE, 0.2f}, {W_OUTER, H_FLASH, CYAN, 0.1f}, {W_OUTER, H_FLASH, AMBER, 0.3f},
     {W_ALL, H_FLASH, FULL, 1.2f}, {W_OUTER, H_FLASH, SKY, 0.4f}, {W_OUTER, H_FLASH, MAGENTA, 0.2f},
     {W_INNER, C_PITCH, NOC, 1}, CX},
    {"Drums + Keys", "Drums on the outer lights, keys' notes (one colour per light) on the inner ones",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_OUTER, H_FLASH, RED, 0.25f}, {W_OUTER, H_FLASH, WHITE, 0.2f}, {W_OUTER, H_FLASH, CYAN, 0.1f}, {W_OUTER, H_FLASH, AMBER, 0.3f},
     {W_ALL, H_FLASH, FULL, 1.2f}, {W_OUTER, H_FLASH, SKY, 0.4f}, {W_OUTER, H_FLASH, MAGENTA, 0.2f},
     CX, {W_INNER, C_SPREAD, NOC, 1}},
    {"Bass + Keys", "Bass by pitch on the left half, keys by pitch on the right half",
     {0, 0, 0, 0}, 0, {{0}}, 0, HX, HX, HX, HX, HX, HX, HX,
     {W_LEFT, C_PITCH, NOC, 1}, {W_RIGHT, C_PITCH, NOC, 1}},
    {"Split Three", "Drums flash everything, bass holds the left half, keys the right half",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, WHITE, 0.15f}, {W_ALL, H_FLASH, {255, 255, 255, 0}, 0.15f}, {W_RANDOM, H_FLASH, WHITE, 0.08f}, {W_SWEEP, H_FLASH, WHITE, 0.2f},
     {W_ALL, H_FLASH, FULL, 1.0f}, {W_CENTER, H_FLASH, WHITE, 0.3f}, HX,
     {W_LEFT, C_PITCH, NOC, 0.9f}, {W_RIGHT, C_PITCH, NOC, 0.9f}},
    {"Rock Stage", "Amber kick, white snare hits, red toms across, white crash; bass red, keys warm",
     {25, 0, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, AMBER, 0.3f}, {W_ALL, H_FLASH, WHITE, 0.22f}, HX, {W_SWEEP, H_FLASH, RED, 0.35f},
     {W_ALL, H_STROBE, FULL, 0.6f}, {W_CENTER, H_FLASH, AMBER, 0.4f}, {W_RANDOM, H_FLASH, ORANGE, 0.2f},
     {W_INNER, C_FIXED, RED, 0.6f}, {W_OUTER, C_FIXED, WARM, 0.5f}},
    {"Metal Fire", "Red and orange, white strobe on the snare and crash",
     {30, 4, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, RED, 0.15f}, {W_ALL, H_STROBE, FULL, 0.08f}, {W_CHASE, H_FLASH, ORANGE, 0.08f}, {W_SWEEP, H_FLASH, ORANGE, 0.25f},
     {W_ALL, H_STROBE, FULL, 0.4f}, {W_CENTER, H_FLASH, AMBER, 0.2f}, HX,
     {W_ALL, C_FIXED, {255, 20, 0, 0}, 0.5f}, {W_OUTER, C_FIXED, ORANGE, 0.4f}},
    {"Punk Chaos", "Every hit a random light in the next colour",
     {0, 0, 0, 0}, 0, {RED, YELLOW, GREEN, MAGENTA, CYAN, WHITE}, 6,
     {W_ALL, H_STEP, NOC, 0.2f}, {W_RANDOM, H_STEP, NOC, 0.2f}, {W_RANDOM, H_STEP, NOC, 0.1f}, {W_RANDOM, H_STEP, NOC, 0.2f},
     {W_ALL, H_STROBE, FULL, 0.5f}, {W_RANDOM, H_STEP, NOC, 0.2f}, {W_RANDOM, H_STEP, NOC, 0.2f},
     {W_INNER, C_PAL, NOC, 0.5f}, {W_OUTER, C_PAL, NOC, 0.4f}},
    {"Club Pulse", "Kick steps through magenta, cyan, purple, blue; snare strobes; hats chase white",
     {12, 0, 25, 0}, 12, {MAGENTA, CYAN, PURPLE, BLUE}, 4,
     {W_ALL, H_STEP, NOC, 0.3f}, {W_ALL, H_STROBE, FULL, 0.07f}, {W_CHASE, H_FLASH, WHITE, 0.08f}, {W_SWEEP, H_STEP, NOC, 0.25f},
     {W_ALL, H_FLASH, FULL, 1.0f}, {W_CENTER, H_FLASH, CYAN, 0.3f}, {W_RANDOM, H_FLASH, PINK, 0.15f},
     {W_INNER, C_PITCH, NOC, 0.6f}, CX},
    {"House Four", "Four on the floor: warm colours step on the kick, claps magenta on the even lights, hats cyan on the odd",
     {10, 4, 0, 0}, 0, {ORANGE, PINK, AMBER, MAGENTA}, 4,
     {W_ALL, H_STEP, NOC, 0.35f}, {W_EVEN, H_FLASH, MAGENTA, 0.2f}, {W_ODD, H_FLASH, CYAN, 0.1f}, {W_SWEEP, H_FLASH, AMBER, 0.25f},
     {W_ALL, H_FLASH, FULL, 1.2f}, {W_ODD, H_FLASH, SKY, 0.25f}, {W_RANDOM, H_FLASH, LIME, 0.15f},
     {W_INNER, C_PITCH, NOC, 0.5f}, {W_ALL, C_SPREAD, NOC, 0.5f}},
    {"EDM Strobe", "Hard white kicks, snare steps colours, a long white crash; bass blue, keys the palette",
     {0, 0, 0, 0}, 0, {CYAN, MAGENTA, LIME, PURPLE}, 4,
     {W_ALL, H_STROBE, FULL, 0.09f}, {W_ALL, H_STEP, NOC, 0.25f}, {W_CHASE, H_FLASH, WHITE, 0.06f}, {W_SWEEP, H_STEP, NOC, 0.2f},
     {W_ALL, H_FLASH, FULL, 2.0f}, {W_CENTER, H_FLASH, WHITE, 0.2f}, {W_RANDOM, H_STEP, NOC, 0.15f},
     {W_ALL, C_FIXED, BLUE, 0.5f}, {W_ALL, C_PAL, NOC, 0.4f}},
    {"Hip Hop", "Deep purple kicks, gold snares, soft white hats; bass purple",
     {10, 0, 20, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, PURPLE, 0.4f}, {W_ALL, H_FLASH, GOLD, 0.3f}, {W_CHASE, H_FLASH, {0, 0, 0, 120}, 0.1f}, {W_SWEEP, H_FLASH, MAGENTA, 0.3f},
     {W_ALL, H_FLASH, GOLD, 1.0f}, {W_CENTER, H_FLASH, PURPLE, 0.3f}, {W_RANDOM, H_FLASH, GOLD, 0.2f},
     {W_ALL, C_FIXED, {120, 0, 255, 0}, 0.6f}, {W_OUTER, C_PITCH, NOC, 0.4f}},
    {"Funk Party", "Orange kick, magenta snare, lime hats chasing; bass colours everything, keys one colour per light",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, ORANGE, 0.25f}, {W_ALL, H_FLASH, MAGENTA, 0.22f}, {W_CHASE, H_FLASH, LIME, 0.1f}, {W_SWEEP, H_FLASH, YELLOW, 0.25f},
     {W_ALL, H_FLASH, FULL, 1.0f}, {W_RANDOM, H_FLASH, CYAN, 0.25f}, {W_RANDOM, H_FLASH, PINK, 0.2f},
     {W_ALL, C_PITCH, NOC, 0.6f}, {W_ALL, C_SPREAD, NOC, 0.5f}},
    {"Disco", "The palette chases on every hit; keys sparkle one note per light",
     {0, 0, 0, 0}, 0, {RED, ORANGE, YELLOW, GREEN, BLUE, MAGENTA}, 6,
     {W_ALL, H_STEP, NOC, 0.3f}, {W_CHASE, H_STEP, NOC, 0.25f}, {W_CHASE, H_FLASH, WHITE, 0.08f}, {W_SWEEP, H_STEP, NOC, 0.25f},
     {W_ALL, H_FLASH, FULL, 1.0f}, {W_RANDOM, H_STEP, NOC, 0.3f}, {W_RANDOM, H_STEP, NOC, 0.2f},
     {W_INNER, C_PITCH, NOC, 0.6f}, {W_ALL, C_SPREAD, NOC, 0.5f}},
    {"Synthwave", "Magenta kicks, cyan snares, purple hats; a slowly turning purple background; keys the palette",
     {20, 0, 30, 0}, 8, {MAGENTA, CYAN, PURPLE, PINK}, 4,
     {W_ALL, H_FLASH, MAGENTA, 0.3f}, {W_ALL, H_FLASH, CYAN, 0.25f}, {W_CHASE, H_FLASH, PURPLE, 0.12f}, {W_SWEEP, H_FLASH, PINK, 0.3f},
     {W_ALL, H_FLASH, {255, 0, 255, 120}, 1.5f}, {W_CENTER, H_FLASH, CYAN, 0.4f}, HX,
     {W_INNER, C_PITCH, NOC, 0.6f}, {W_ALL, C_PAL, NOC, 0.4f}},
    {"Reggae", "Green kick, yellow snare, red hats; bass by pitch",
     {0, 15, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, GREEN, 0.3f}, {W_ALL, H_FLASH, YELLOW, 0.3f}, {W_CHASE, H_FLASH, RED, 0.12f}, {W_SWEEP, H_FLASH, YELLOW, 0.3f},
     {W_ALL, H_FLASH, GOLD, 1.2f}, {W_CENTER, H_FLASH, GREEN, 0.3f}, {W_RANDOM, H_FLASH, RED, 0.2f},
     {W_ALL, C_PITCH, NOC, 0.6f}, {W_OUTER, C_FIXED, YELLOW, 0.35f}},
    {"Latin Heat", "Percussion chases colours round the lights; red kick, orange snare, yellow hats",
     {20, 6, 0, 0}, 0, {RED, ORANGE, YELLOW, MAGENTA, GREEN}, 5,
     {W_ALL, H_FLASH, RED, 0.25f}, {W_ALL, H_FLASH, ORANGE, 0.2f}, {W_CHASE, H_FLASH, YELLOW, 0.1f}, {W_SWEEP, H_FLASH, AMBER, 0.25f},
     {W_ALL, H_FLASH, GOLD, 1.0f}, {W_CENTER, H_FLASH, YELLOW, 0.3f}, {W_CHASE, H_STEP, NOC, 0.2f},
     {W_INNER, C_PITCH, NOC, 0.6f}, {W_ALL, C_SPREAD, NOC, 0.45f}},
    {"Jazz Lounge", "Slow and warm: brushes and ride glow softly, bass and keys by pitch",
     {30, 12, 0, 10}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, {120, 50, 0, 40}, 0.6f}, {W_RANDOM, H_FLASH, AMBER, 0.7f}, {W_RANDOM, H_FLASH, {80, 40, 0, 60}, 0.5f}, {W_SWEEP, H_FLASH, AMBER, 0.6f},
     {W_ALL, H_FLASH, WARM, 2.0f}, {W_RANDOM, H_FLASH, {0, 40, 160, 40}, 0.8f}, HX,
     {W_INNER, C_PITCH, NOC, 0.5f}, {W_ALL, C_SPREAD, NOC, 0.6f}},
    {"Ballad Warm", "Soft amber kicks, a long warm crash; bass and keys warm",
     {30, 10, 0, 20}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, {200, 80, 0, 60}, 0.6f}, {W_ALL, H_FLASH, {120, 60, 0, 160}, 0.5f}, HX, {W_SWEEP, H_FLASH, AMBER, 0.6f},
     {W_ALL, H_FLASH, WARM, 2.5f}, {W_CENTER, H_FLASH, GOLD, 0.6f}, HX,
     {W_ALL, C_FIXED, {255, 90, 0, 40}, 0.5f}, {W_ALL, C_FIXED, WARM, 0.6f}},
    {"Gospel Glory", "White and gold: big white snares and crashes, keys gold",
     {20, 14, 0, 20}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, GOLD, 0.3f}, {W_ALL, H_FLASH, WHITE, 0.3f}, {W_CHASE, H_FLASH, {0, 0, 0, 120}, 0.1f}, {W_SWEEP, H_FLASH, GOLD, 0.3f},
     {W_ALL, H_FLASH, FULL, 2.0f}, {W_CENTER, H_FLASH, WHITE, 0.4f}, HX,
     {W_INNER, C_FIXED, GOLD, 0.5f}, {W_ALL, C_FIXED, {255, 160, 0, 120}, 0.6f}},
    {"Ambient Wash", "No flashes: keys and bass colour the room slowly over a turning teal",
     {0, 40, 30, 0}, 6, {{0}}, 0,
     HX, HX, HX, HX, {W_ALL, H_FLASH, {0, 60, 120, 80}, 3.0f}, HX, HX,
     {W_ALL, C_PITCH, NOC, 0.5f}, {W_ALL, C_PITCH, NOC, 0.8f}},
    {"Ocean", "Blues and teals, slow; hits are soft waves",
     {0, 20, 60, 0}, 4, {{0}}, 0,
     {W_ALL, H_FLASH, SKY, 0.6f}, {W_SWEEP, H_FLASH, TEAL, 0.6f}, {W_CHASE, H_FLASH, {0, 120, 160, 0}, 0.4f}, {W_SWEEP, H_FLASH, CYAN, 0.6f},
     {W_ALL, H_FLASH, COOL, 2.5f}, {W_RANDOM, H_FLASH, BLUE, 0.6f}, HX,
     {W_INNER, C_FIXED, BLUE, 0.6f}, {W_ALL, C_FIXED, TEAL, 0.5f}},
    {"Sunset", "Orange, pink and purple, gentle",
     {40, 6, 10, 0}, 3, {ORANGE, PINK, PURPLE}, 3,
     {W_ALL, H_STEP, NOC, 0.5f}, {W_ALL, H_FLASH, PINK, 0.4f}, {W_CHASE, H_FLASH, AMBER, 0.2f}, {W_SWEEP, H_FLASH, MAGENTA, 0.4f},
     {W_ALL, H_FLASH, {255, 80, 40, 120}, 2.0f}, {W_CENTER, H_FLASH, PURPLE, 0.5f}, HX,
     {W_INNER, C_FIXED, ORANGE, 0.5f}, {W_OUTER, C_PAL, NOC, 0.5f}},
    {"Rainbow Chase", "Every hit moves along the lights in the next rainbow colour",
     {0, 0, 0, 0}, 0, {RED, ORANGE, YELLOW, GREEN, BLUE, PURPLE}, 6,
     {W_CHASE, H_STEP, NOC, 0.4f}, {W_CHASE, H_STEP, NOC, 0.35f}, {W_CHASE, H_STEP, NOC, 0.15f}, {W_SWEEP, H_STEP, NOC, 0.3f},
     {W_ALL, H_STEP, NOC, 1.2f}, {W_CHASE, H_STEP, NOC, 0.3f}, {W_CHASE, H_STEP, NOC, 0.2f},
     {W_ALL, C_PITCH, NOC, 0.4f}, {W_ALL, C_SPREAD, NOC, 0.4f}},
    {"Fire & Ice", "Kick red on the left, snare blue on the right, crashes white",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_LEFT, H_FLASH, RED, 0.3f}, {W_RIGHT, H_FLASH, SKY, 0.3f}, {W_CHASE, H_FLASH, WHITE, 0.08f}, {W_SWEEP, H_FLASH, ORANGE, 0.3f},
     {W_ALL, H_FLASH, FULL, 1.2f}, {W_RIGHT, H_FLASH, CYAN, 0.3f}, HX,
     {W_LEFT, C_FIXED, ORANGE, 0.5f}, {W_RIGHT, C_FIXED, CYAN, 0.5f}},
    {"Bass Pulse", "The bass colours every light by its note and how loud it is; the kick dips them",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_DIP, NOC, 0.15f}, {W_ALL, H_FLASH, WHITE, 0.12f}, HX, HX, {W_ALL, H_FLASH, FULL, 0.8f}, HX, HX,
     {W_ALL, C_PITCH, NOC, 1}, CX},
    {"Keys Glow", "Keys only: each note sounding gets a light in its own colour",
     {0, 0, 0, 0}, 0, {{0}}, 0, HX, HX, HX, HX, HX, HX, HX,
     CX, {W_ALL, C_SPREAD, NOC, 1}},
    {"Keys Rainbow", "Keys only: every light the colour of the chord",
     {0, 0, 0, 0}, 0, {{0}}, 0, HX, HX, HX, HX, HX, HX, HX,
     CX, {W_ALL, C_PITCH, NOC, 1}},
    {"Mono White", "Everything in white: kicks full, snares on the outer lights, hats chasing dim",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, WHITE, 0.25f}, {W_OUTER, H_FLASH, WHITE, 0.2f}, {W_CHASE, H_FLASH, {0, 0, 0, 90}, 0.1f}, {W_SWEEP, H_FLASH, WHITE, 0.25f},
     {W_ALL, H_STROBE, FULL, 0.5f}, {W_CENTER, H_FLASH, {0, 0, 0, 140}, 0.3f}, {W_RANDOM, H_FLASH, {0, 0, 0, 120}, 0.15f},
     {W_INNER, C_FIXED, {0, 0, 0, 120}, 0.6f}, {W_ALL, C_FIXED, {0, 0, 0, 90}, 0.6f}},
    {"Candlelight", "Warm flicker that breathes with the playing",
     {60, 20, 0, 30}, 0, {{0}}, 0,
     {W_RANDOM, H_FLASH, AMBER, 0.5f}, {W_RANDOM, H_FLASH, WARM, 0.4f}, {W_RANDOM, H_DIP, NOC, 0.15f}, {W_SWEEP, H_FLASH, AMBER, 0.5f},
     {W_ALL, H_FLASH, WARM, 1.5f}, {W_RANDOM, H_FLASH, GOLD, 0.5f}, {W_RANDOM, H_DIP, NOC, 0.1f},
     {W_ALL, C_FIXED, {255, 80, 0, 0}, 0.4f}, {W_ALL, C_FIXED, {255, 120, 0, 60}, 0.5f}},
    {"Halloween", "Orange, purple and green",
     {12, 0, 18, 0}, 0, {ORANGE, PURPLE, GREEN}, 3,
     {W_ALL, H_STEP, NOC, 0.35f}, {W_ALL, H_FLASH, GREEN, 0.25f}, {W_CHASE, H_FLASH, PURPLE, 0.12f}, {W_SWEEP, H_FLASH, ORANGE, 0.3f},
     {W_ALL, H_STROBE, FULL, 0.4f}, {W_RANDOM, H_FLASH, GREEN, 0.3f}, {W_RANDOM, H_FLASH, ORANGE, 0.2f},
     {W_INNER, C_FIXED, ORANGE, 0.5f}, {W_OUTER, C_FIXED, PURPLE, 0.5f}},
    {"Christmas", "Red, green and white",
     {0, 0, 0, 10}, 0, {RED, GREEN, WHITE}, 3,
     {W_ALL, H_STEP, NOC, 0.35f}, {W_ALL, H_FLASH, WHITE, 0.25f}, {W_CHASE, H_FLASH, RED, 0.12f}, {W_SWEEP, H_FLASH, GREEN, 0.3f},
     {W_ALL, H_FLASH, FULL, 1.5f}, {W_RANDOM, H_FLASH, GREEN, 0.3f}, {W_RANDOM, H_FLASH, RED, 0.2f},
     {W_ODD, C_FIXED, RED, 0.5f}, {W_EVEN, C_FIXED, GREEN, 0.5f}},
    {"Kick Only", "Just the kick, white on every light; everything else dark",
     {0, 0, 0, 0}, 0, {{0}}, 0,
     {W_ALL, H_FLASH, WHITE, 0.25f}, HX, HX, HX, HX, HX, HX, CX, CX},
};
#define NSHOWS ((int)(sizeof SHOWS / sizeof *SHOWS))

/* ==== events from the audio thread to the light thread ========================================================= */
enum { EV_HIT, EV_ON, EV_OFF, EV_ALLOFF };
enum { D_KICK, D_SNARE, D_HAT, D_TOM, D_CRASH, D_RIDE, D_PERC };
typedef struct { unsigned char type, role, n, v; } Ev;   /* EV_HIT: n = D_*, v = velocity; EV_ON / OFF: role R_*, n note (+128 x channel 15 for lights) */
#define EVN 2048

typedef struct { uint32_t tick; unsigned char st, d1, d2, part; } FEv;
typedef struct { char name[48]; int ch, role_auto, notes, poly; double dur; int lo, hi, drumish; } FPart;

typedef struct { float fast, slow, peak, pmax; int cool, pend; long at; } Onset;

#define KN 4096   /* the keys' FFT (on a half-rate copy) */
typedef struct {
    AEffect fx;
    audioMasterCallback master;
    float norm[kNumParams];
    volatile unsigned char automate[kNumParams], repaint[kNumParams];
    volatile int update_display;
    pthread_mutex_t mu;
    pthread_t th;
    volatile int run, started;
    DmxOut o;
    char status[200], sent[2][96], heard[160], finfo[160];
    int show;
    uint32_t seen_seq;
    float fs;
    /* events */
    Ev ev[EVN];
    volatile unsigned ev_w, ev_r;
    /* listening (audio thread) */
    Bq blo[2], bmid, bhi[2], bb[2], bk;
    BqCo clo, cmid, chi, cb, ck;
    float co_fs;
    Onset olo, omid, ohi, ocr;
    long nsamp;
    float hat_avg, crash_lvl; long crash_at;
    int m_has, h_has; float m_v, h_v, m_pk, h_pk; long dec_at;   /* (snare or hats) */
    Tracker tr;
    float benv, bpeak, kenv, kpeak;
    volatile int ls_bass_pc; volatile float ls_bass_lvl, ls_keys_lvl;
    float kring[KN]; volatile unsigned kw; float kacc; int kdec;
    volatile unsigned counts[8];   /* hits heard (the Heard text) */
    /* the MIDI file */
    char files[MAXFILES][256];
    int nfiles, cur_file;
    double files_at;
    FEv *fev; int nfev; int division; double flen;   /* (beats) */
    FPart part[MAXFT]; int nparts, cur_part;
    unsigned char prole[MAXFT];                     /* overrides (R_AUTO: its own guess) */
    volatile int file_ok;
    double fpos; int fplaying;                      /* (audio thread) */
    volatile double fbeat;
    /* the lights (light thread) */
    float fl[MAXL][4], dip[MAXL], ldecay[MAXL];   /* flashes, dips, the decay of the flash that lit each light */
    float cb_[MAXL][4], ck_[MAXL][4];               /* bass / keys colours, eased */
    unsigned char held[3][128];                     /* MIDI held: bass, keys (velocity) */
    unsigned char prog[2][128];                     /* lights programmed by notes (channel 16, 15) */
    int chase[8], pal;
    float chroma[12], bgturn;
    double test_at;
    unsigned char layer[NCH];
} Plugin;

static double now_s(void) { return dmx_now(); }
static void text_changed(Plugin *s, int i) { s->repaint[i] = 2; s->update_display = 1; }
static void set_stepper(Plugin *s, int i, int idx, int n) {
    s->norm[i] = n > 1 ? (float)idx / (float)(n - 1) : 0;
    s->automate[i] = 1;
    s->update_display = 1;
}
static void push(Plugin *s, int type, int role, int n, int v) {   /* (audio thread; one writer) */
    const unsigned w = s->ev_w;
    if (w - s->ev_r >= EVN) return;
    s->ev[w % EVN] = (Ev){(unsigned char)type, (unsigned char)role, (unsigned char)n, (unsigned char)v};
    __sync_synchronize();
    s->ev_w = w + 1;
}
static const char *const PCN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* ==== colour =================================================================================================== */
static void hsv(float h, float sat, float val, float *rgb) {
    h -= floorf(h);
    const float h6 = h * 6, f = h6 - floorf(h6), p = val * (1 - sat), q = val * (1 - sat * f), t = val * (1 - sat * (1 - f));
    switch ((int)h6 % 6) {
    case 0: rgb[0] = val; rgb[1] = t; rgb[2] = p; break;
    case 1: rgb[0] = q; rgb[1] = val; rgb[2] = p; break;
    case 2: rgb[0] = p; rgb[1] = val; rgb[2] = t; break;
    case 3: rgb[0] = p; rgb[1] = q; rgb[2] = val; break;
    case 4: rgb[0] = t; rgb[1] = p; rgb[2] = val; break;
    default: rgb[0] = val; rgb[1] = p; rgb[2] = q; break;
    }
}
static void hue_turn(float *c, float turn) {   /* c[0..2] round the colour wheel by turn (0..1) */
    const float r = c[0], g = c[1], b = c[2], mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn;
    if (d <= 1e-6f) return;
    float h = mx == r ? (g - b) / d : mx == g ? 2 + (b - r) / d : 4 + (r - g) / d;
    hsv(h / 6 + turn, d / mx, mx, c);
}
static void pc_colour(int pc, float *c) { hsv((float)pc / 12.0f, 1, 1, c); c[3] = 0; }   /* C red, E green, G# blue ... */

/* ==== listening (audio thread) ================================================================================= */
static void filters(Plugin *s) {
    s->clo = bq_co(BQ_LP, 110, 0.7f, 0, s->fs);
    s->cmid = bq_co(BQ_BP, 2200, 0.7f, 0, s->fs);
    s->chi = bq_co(BQ_HP, 7000, 0.7f, 0, s->fs);
    s->cb = bq_co(BQ_LP, 300, 0.7f, 0, s->fs);
    s->ck = bq_co(BQ_LP, 4000, 0.7f, 0, s->fs);
    s->co_fs = s->fs;
}
/* an onset: a fast envelope jumping over a slow one; reported 10 ms later with the loudest it got (its velocity) */
static int onset(Onset *o, float x, float fs, float thr, float gate, float refr_s, long n, float *vel) {
    const float a = fabsf(x);
    o->fast += (a > o->fast ? 0.3f : 1 - expf(-1 / (0.03f * fs))) * (a - o->fast);
    o->slow += (1 - expf(-1 / (0.15f * fs))) * (o->fast - o->slow);
    o->peak = fmaxf(o->peak * (1 - 1 / (3 * fs)), o->fast);
    if (o->pend > 0) {
        o->pmax = fmaxf(o->pmax, o->fast);
        if (--o->pend == 0) { *vel = clampf(o->pmax / (o->peak + 1e-9f), 0.15f, 1); return 1; }
        return 0;
    }
    if (o->cool > 0) { o->cool--; return 0; }
    if (o->fast > gate && o->fast > thr * o->slow) {
        o->cool = (int)(refr_s * fs); o->pend = (int)(0.01f * fs); o->pmax = o->fast; o->at = n;
        if (o->pend < 1) o->pend = 1;
    }
    return 0;
}
static void listen(Plugin *s, const float *l, const float *r, int n) {
    if (s->co_fs != s->fs) filters(s);
    const int role = option_of(s->norm[kRole], 4);
    const float sens = s->norm[kSens];
    const float thr = 1.35f + 2.4f * (1 - sens), gate = db(-62 + 34 * (1 - sens));
    const int drums = role == 0 || role == 1, bass = role == 0 || role == 2, keys = role == 0 || role == 3;
    const long near = (long)(0.02f * s->fs);
    const float ea = 1 - expf(-1 / (0.01f * s->fs)), er = 1 - expf(-1 / (0.2f * s->fs)), pk = 1 - 1 / (4 * s->fs);
    for (int i = 0; i < n; i++, s->nsamp++) {
        float x = 0.5f * (l[i] + (r ? r[i] : l[i]));
        if (!finite_bits(x)) x = 0;
        x = clampf(x, -4, 4);
        if (drums) {
            const float lo = bq(&s->blo[1], &s->clo, bq(&s->blo[0], &s->clo, x)), mi = bq(&s->bmid, &s->cmid, x);
            const float hi = bq(&s->bhi[1], &s->chi, bq(&s->bhi[0], &s->chi, x));
            float v;
            /* a kick: the low band jumping, and louder than the mids (a snare's body doesn't count) */
            if (onset(&s->olo, lo, s->fs, thr, gate, 0.12f, s->nsamp, &v) && s->olo.pmax > 0.4f * fmaxf(s->omid.fast, labs(s->omid.at - s->olo.at) < near ? s->omid.pmax : 0)) {
                push(s, EV_HIT, 0, D_KICK, (int)(v * 127)); s->counts[D_KICK]++;
            }
            /* snare or hats: whichever of the mid / high bands answers first waits 12 ms for the other; mids as loud as
             * a quarter of the highs = a snare (or a clap), highs alone = hats; mids alone right on a kick = its click */
            if (onset(&s->omid, mi, s->fs, thr, gate * 0.5f, 0.1f, s->nsamp, &v)) { s->m_has = 1; s->m_v = v; s->m_pk = s->omid.pmax; if (!s->dec_at) s->dec_at = s->nsamp + (long)(0.012f * s->fs); }
            if (onset(&s->ohi, hi, s->fs, thr, gate * 0.25f, 0.05f, s->nsamp, &v)) {
                s->h_has = 1; s->h_v = v; s->h_pk = s->ohi.pmax;
                if (!s->dec_at) s->dec_at = s->nsamp + (long)(0.012f * s->fs);
                /* a crash: much louder than the hats, still ringing 150 ms later */
                const float lvl = s->ohi.pmax;
                if (s->hat_avg > 0 && lvl > 2.2f * s->hat_avg && s->nsamp - s->crash_at > (long)(0.6f * s->fs)) { s->crash_lvl = lvl; s->crash_at = s->nsamp; }
                s->hat_avg = s->hat_avg <= 0 ? lvl : s->hat_avg + 0.1f * (fminf(lvl, 3 * s->hat_avg) - s->hat_avg);
            }
            if (s->dec_at && s->nsamp >= s->dec_at) {
                const int lo_near = labs(s->olo.at - s->omid.at) < near;
                const int hi_real = s->h_has && s->h_pk > 0.1f * s->m_pk;   /* (not just a kick's edge) */
                if (s->m_has && (hi_real ? s->m_pk > 0.25f * s->h_pk : !lo_near)) { push(s, EV_HIT, 0, D_SNARE, (int)(s->m_v * 127)); s->counts[D_SNARE]++; }
                else if (hi_real) { push(s, EV_HIT, 0, D_HAT, (int)(s->h_v * 127)); s->counts[D_HAT]++; }
                s->m_has = s->h_has = 0; s->m_pk = s->h_pk = 0; s->dec_at = 0;
            }
            if (s->crash_lvl > 0 && s->nsamp - s->crash_at == (long)(0.15f * s->fs)) {
                if (s->ohi.fast > 0.4f * s->crash_lvl) { push(s, EV_HIT, 0, D_CRASH, 127); s->counts[D_CRASH]++; }
                s->crash_lvl = 0;
            }
        }
        if (bass) {
            const float b = bq(&s->bb[1], &s->cb, bq(&s->bb[0], &s->cb, x));
            track(&s->tr, b, s->fs);
            const float a = fabsf(b);
            s->benv += (a > s->benv ? ea : er) * (a - s->benv);
            s->bpeak = fmaxf(s->bpeak * pk, s->benv);
        }
        if (keys) {
            const float k = bq(&s->bk, &s->ck, x);
            const float a = fabsf(k);
            s->kenv += (a > s->kenv ? ea : er) * (a - s->kenv);
            s->kpeak = fmaxf(s->kpeak * pk, s->kenv);
            s->kacc += k;
            if (++s->kdec >= 2) { s->kring[s->kw % KN] = s->kacc * 0.5f; s->kw++; s->kacc = 0; s->kdec = 0; }
        }
    }
    if (bass) {
        const float lvl = s->benv > gate * 0.7f ? clampf(s->benv / (s->bpeak + 1e-9f), 0, 1) : 0;
        if (lvl > 0.05f && s->tr.conf > 0.6f && s->tr.hz > 20) s->ls_bass_pc = ((int)lrintf(midi_of(s->tr.hz)) % 12 + 12) % 12;
        s->ls_bass_lvl = lvl;
    } else s->ls_bass_lvl = 0;
    s->ls_keys_lvl = keys && s->kenv > gate * 0.7f ? clampf(s->kenv / (s->kpeak + 1e-9f), 0, 1) : 0;
}

/* ==== the MIDI file =========================================================================================== */
static void find_files(Plugin *s, const char *dir, int depth) {
    if (depth > 4 || s->nfiles >= MAXFILES) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && s->nfiles < MAXFILES) {
        if (e->d_name[0] == '.') continue;
        char p[256];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
        struct stat st;
        if (stat(p, &st) != 0) continue;
        const size_t l = strlen(e->d_name);
        if (S_ISDIR(st.st_mode)) find_files(s, p, depth + 1);
        else if ((l > 4 && !strcasecmp(e->d_name + l - 4, ".mid")) || (l > 5 && !strcasecmp(e->d_name + l - 5, ".midi"))) memcpy(s->files[s->nfiles++], p, 256);
    }
    closedir(d);
}
static const char *base_name(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static void scan_files(Plugin *s) {   /* (mu held) */
    if (s->files_at > 0 && now_s() - s->files_at < 3) return;
    char cur[256] = "";
    if (s->cur_file >= 0 && s->cur_file < s->nfiles) memcpy(cur, s->files[s->cur_file], 256);
    s->nfiles = 0;
    const char *root = getenv("LS_MIDI");   /* (tests) */
    if (root) find_files(s, root, 0);
    else { find_files(s, "/media", 0); find_files(s, "/sdcard", 1); }
    for (int a = 0; a < s->nfiles; a++) for (int b = a + 1; b < s->nfiles; b++)
        if (strcasecmp(base_name(s->files[b]), base_name(s->files[a])) < 0) { char t[256]; memcpy(t, s->files[a], 256); memcpy(s->files[a], s->files[b], 256); memcpy(s->files[b], t, 256); }
    s->cur_file = -1;
    for (int i = 0; i < s->nfiles; i++) if (cur[0] && !strcmp(cur, s->files[i])) s->cur_file = i;
    s->files_at = now_s();
}
static int has_word(const char *name, const char *const *w) {
    char l[64]; int k = 0;
    for (; name[k] && k < 63; k++) l[k] = (char)tolower((unsigned char)name[k]);
    l[k] = 0;
    for (; *w; w++) if (strstr(l, *w)) return 1;
    return 0;
}
static int guess_role(const FPart *p, int division) {
    static const char *const LIGHTW[] = {"light", "dmx", "show", NULL}, *const DRUMW[] = {"drum", "kit", "perc", "beat", "kick", "snare", "hat", NULL};
    static const char *const BASSW[] = {"bass", "sub", "808", NULL};
    if (p->ch == 15 || has_word(p->name, LIGHTW)) return R_LIGHTS;
    if (p->ch == 9 || has_word(p->name, DRUMW)) return R_DRUMS;
    if (has_word(p->name, BASSW)) return R_BASS;
    if (p->notes > 0 && p->drumish * 10 >= p->notes * 7 && p->dur / p->notes < division / 3.0 && p->hi - p->lo < 50) return R_DRUMS;
    if (p->notes > 0 && p->hi < 60 && p->poly <= 2) return R_BASS;
    return R_KEYS;
}
static uint32_t rd_var(const unsigned char *b, int len, int *at) {
    uint32_t v = 0;
    for (int k = 0; k < 4 && *at < len; k++) { const unsigned char c = b[(*at)++]; v = (v << 7) | (c & 0x7f); if (!(c & 0x80)) break; }
    return v;
}
static int cmp_fev(const void *a, const void *b) {
    const FEv *x = a, *y = b;
    if (x->tick != y->tick) return x->tick < y->tick ? -1 : 1;
    const int xo = (x->st & 0xf0) == 0x90 && x->d2, yo = (y->st & 0xf0) == 0x90 && y->d2;   /* (offs first) */
    return xo - yo;
}
static void load_file(Plugin *s, int idx, int keep_roles) {   /* (mu held) */
    if (idx < 0 || idx >= s->nfiles) return;
    s->file_ok = 0;
    __sync_synchronize();
    free(s->fev); s->fev = NULL; s->nfev = 0; s->nparts = 0; s->cur_part = 0; s->flen = 0;
    if (!keep_roles) memset(s->prole, 0, sizeof s->prole);
    s->cur_file = idx;
    set_stepper(s, kFile, idx, s->nfiles);
    FILE *f = fopen(s->files[idx], "rb");
    unsigned char *b = NULL; long len = 0;
    if (f && fseek(f, 0, SEEK_END) == 0 && (len = ftell(f)) > 14 && len < (8L << 20) && fseek(f, 0, SEEK_SET) == 0) {
        b = malloc((size_t)len);
        if (b && fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
    }
    if (f) fclose(f);
    const char *why = NULL;
    if (!b) why = "could not read it";
    else if (memcmp(b, "MThd", 4)) why = "not a MIDI file";
    else if (b[12] & 0x80) why = "SMPTE timing isn't supported";
    if (why) { snprintf(s->finfo, sizeof s->finfo, "%s: %s", base_name(s->files[idx]), why); free(b); text_changed(s, kFileInfo); return; }
    s->division = (b[12] << 8) | b[13];
    if (s->division <= 0) s->division = 480;
    const int hlen = (int)((b[4] << 24) | (b[5] << 16) | (b[6] << 8) | b[7]);
    int at = 8 + hlen, trk = 0;
    s->fev = malloc(sizeof(FEv) * MAXEV);
    uint32_t ontick[MAXFT][128]; unsigned char onn[MAXFT][128]; int heldc[MAXFT];
    memset(onn, 0, sizeof onn); memset(heldc, 0, sizeof heldc);
    uint32_t last = 0;
    while (s->fev && at + 8 <= len) {
        const int clen = (int)((b[at + 4] << 24) | (b[at + 5] << 16) | (b[at + 6] << 8) | b[at + 7]);
        const int isTrk = !memcmp(b + at, "MTrk", 4);
        int p = at + 8;
        const int end = clen < 0 || p + clen > len ? (int)len : p + clen;
        at = end;
        if (!isTrk) continue;
        char tname[48] = "";
        int part_of[16]; for (int c = 0; c < 16; c++) part_of[c] = -1;
        uint32_t tick = 0; unsigned char run = 0;
        while (p < end) {
            tick += rd_var(b, end, &p);
            if (p >= end) break;
            unsigned char st = b[p];
            if (st == 0xFF) {   /* meta */
                if (p + 2 > end) break;
                const int type = b[p + 1]; p += 2;
                const int ml = (int)rd_var(b, end, &p);
                if (type == 0x03 && !tname[0] && ml > 0) { int k = ml < 47 ? ml : 47; memcpy(tname, b + p, (size_t)k); tname[k] = 0; }
                p += ml; continue;
            }
            if (st == 0xF0 || st == 0xF7) { p++; p += (int)rd_var(b, end, &p); continue; }
            if (st & 0x80) { run = st; p++; } else st = run;
            if (!(st & 0x80)) break;
            const int hi = st & 0xf0, nd = hi == 0xC0 || hi == 0xD0 ? 1 : 2;
            if (p + nd > end) break;
            const unsigned char d1 = b[p] & 0x7f, d2 = nd > 1 ? b[p + 1] & 0x7f : 0;
            p += nd;
            if (hi != 0x80 && hi != 0x90 && !(hi == 0xB0 && (d1 == 120 || d1 == 123))) continue;
            const int ch = st & 15;
            if (part_of[ch] < 0) {
                if (s->nparts >= MAXFT) continue;
                FPart *q = &s->part[s->nparts];
                memset(q, 0, sizeof *q);
                q->ch = ch; q->lo = 127; q->hi = 0;
                if (tname[0]) snprintf(q->name, sizeof q->name, "%s", tname); else snprintf(q->name, sizeof q->name, "Track %d", trk + 1);
                for (int c = 0; c < 16; c++) if (c != ch && part_of[c] >= 0) { size_t L = strlen(q->name); snprintf(q->name + L, sizeof q->name - L, " ch%d", ch + 1); break; }
                part_of[ch] = s->nparts++;
            }
            const int pi = part_of[ch];
            FPart *q = &s->part[pi];
            if (hi == 0x90 && d2) {
                q->notes++; if (d1 < q->lo) q->lo = d1; if (d1 > q->hi) q->hi = d1;
                if (d1 >= 35 && d1 <= 81) q->drumish++;
                if (!onn[pi][d1]) { onn[pi][d1] = 1; ontick[pi][d1] = tick; if (++heldc[pi] > q->poly) q->poly = heldc[pi]; }
            } else if (hi == 0x80 || hi == 0x90) {
                if (onn[pi][d1]) { onn[pi][d1] = 0; heldc[pi]--; q->dur += tick - ontick[pi][d1]; }
            }
            if (s->nfev < MAXEV) s->fev[s->nfev++] = (FEv){tick, st, d1, d2, (unsigned char)pi};
            if (tick > last) last = tick;
        }
        trk++;
    }
    free(b);
    if (!s->fev || !s->nfev) { snprintf(s->finfo, sizeof s->finfo, "%s: no notes", base_name(s->files[idx])); free(s->fev); s->fev = NULL; s->nfev = 0; text_changed(s, kFileInfo); return; }
    qsort(s->fev, (size_t)s->nfev, sizeof *s->fev, cmp_fev);
    for (int k = 0; k < s->nparts; k++) s->part[k].role_auto = guess_role(&s->part[k], s->division);
    s->flen = ceil((double)last / s->division / 4.0 - 1e-9) * 4;   /* (whole 4/4 bars) */
    if (s->flen < 4) s->flen = 4;
    s->fpos = -1;
    __sync_synchronize();
    s->file_ok = 1;
    set_stepper(s, kTrk, 0, s->nparts);
}
static int part_role(const Plugin *s, int k) { return k < 0 || k >= s->nparts ? R_OFF : s->prole[k] ? s->prole[k] : s->part[k].role_auto; }
static void file_info(Plugin *s, char *t, int max) {   /* (mu held) */
    if (s->cur_file < 0 || !s->file_ok) { snprintf(t, (size_t)max, "%s", s->finfo[0] ? s->finfo : "Pick a .mid file on a drive (an MPC sequence exported as MIDI)"); return; }
    int cnt[6] = {0};
    for (int k = 0; k < s->nparts; k++) cnt[part_role(s, k)]++;
    snprintf(t, (size_t)max, "%d bars: %d drums, %d bass, %d keys, %d lights", (int)(s->flen / 4), cnt[R_DRUMS], cnt[R_BASS], cnt[R_KEYS], cnt[R_LIGHTS]);
}
/* (audio thread) the file's events between two beat positions, sent to the light thread */
static void file_fire(Plugin *s, double b0, double b1) {
    const double d = s->division;
    const uint32_t t0 = (uint32_t)(b0 * d < 0 ? 0 : ceil(b0 * d - 1e-6)), t1 = (uint32_t)(b1 * d < 0 ? 0 : ceil(b1 * d - 1e-6));
    if (t1 <= t0) return;
    int lo = 0, hi = s->nfev;
    while (lo < hi) { const int m = (lo + hi) / 2; if (s->fev[m].tick < t0) lo = m + 1; else hi = m; }
    for (int k = lo; k < s->nfev && s->fev[k].tick < t1; k++) {
        const FEv *e = &s->fev[k];
        const int role = part_role(s, e->part), h = e->st & 0xf0, ch = e->st & 15;
        if (role == R_OFF) continue;
        if (h == 0xB0) { push(s, EV_ALLOFF, 0, 0, 0); continue; }
        const int on = h == 0x90 && e->d2;
        if (role == R_DRUMS) { if (on) push(s, EV_ON, R_DRUMS, e->d1, e->d2); continue; }
        push(s, on ? EV_ON : EV_OFF, role, e->d1, role == R_LIGHTS ? (ch == 14 ? 1 : 0) << 7 | e->d2 : e->d2);
    }
}
typedef struct { double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos;
                 int32_t timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags; } VstTimeInfo;
enum { audioMasterGetTime = 7, kVstTransportPlaying = 1 << 1, kVstPpqPosValid = 1 << 9, kVstTempoValid = 1 << 10 };
static void file_play(Plugin *s, AEffect *e, int n) {
    if (!s->file_ok || !s->master) return;
    const VstTimeInfo *ti = (const VstTimeInfo *)s->master(e, audioMasterGetTime, 0, kVstPpqPosValid | kVstTempoValid, NULL, 0);
    const int playing = ti && (ti->flags & kVstTransportPlaying) && (ti->flags & kVstPpqPosValid);
    if (!playing) { if (s->fplaying) { push(s, EV_ALLOFF, 0, 0, 0); s->fplaying = 0; } return; }
    const double tempo = ti->flags & kVstTempoValid && ti->tempo > 1 ? ti->tempo : 120;
    const double sr = ti->sampleRate > 1000 ? ti->sampleRate : s->fs;
    double b0 = ti->ppqPos, b1 = b0 + n * tempo / 60.0 / sr;
    const int loop = s->norm[kLoop] > 0.5f;
    if (!s->fplaying || fabs(b0 - s->fpos) > 0.25) {   /* started, or moved (MPC's loop, a locate): from here */
        if (s->fplaying) push(s, EV_ALLOFF, 0, 0, 0);
        s->fplaying = 1;
    } else b0 = s->fpos;   /* (seamless from the last block) */
    s->fpos = b1;
    double p0 = b0, p1 = b1;
    if (loop && s->flen > 0) {
        p0 = fmod(b0, s->flen); if (p0 < 0) p0 += s->flen;
        p1 = p0 + (b1 - b0);
        if (p1 > s->flen) { file_fire(s, p0, s->flen); push(s, EV_ALLOFF, 0, 0, 0); file_fire(s, 0, p1 - s->flen); s->fbeat = p1 - s->flen; return; }
    }
    file_fire(s, p0, p1);
    s->fbeat = p1;
}

/* ==== the lights (light thread) ================================================================================ */
static int nlights(const Plugin *s) { return (int)pv(&P[kLights], s->norm[kLights]); }
static void where(Plugin *s, int w, int n, int ci, float pos, unsigned char *m) {   /* which lights */
    memset(m, 0, MAXL);
    for (int l = 0; l < n; l++) {
        int on = 0;
        switch (w) {
        case W_ALL: on = 1; break;
        case W_ODD: on = n == 1 || l % 2 == 0; break;
        case W_EVEN: on = n == 1 || l % 2 == 1; break;
        case W_OUTER: on = l == 0 || l == n - 1; break;
        case W_INNER: on = n <= 2 || (l > 0 && l < n - 1); break;
        case W_LEFT: on = l < (n + 1) / 2; break;
        case W_RIGHT: on = l >= n / 2; break;
        case W_CENTER: on = n % 2 ? l == n / 2 : (l == n / 2 - 1 || l == n / 2); break;
        default: break;
        }
        m[l] = (unsigned char)on;
    }
    if (w == W_CHASE) m[s->chase[ci]++ % n] = 1;
    else if (w == W_RANDOM) m[(int)(rnd() * (float)n) % n] = 1;
    else if (w == W_SWEEP) m[(int)lrintf(clampf(pos, 0, 1) * (float)(n - 1))] = 1;
}
static void hit(Plugin *s, const Show *sh, int d, float vel, float pos) {
    const Hit *h = d == D_KICK ? &sh->kick : d == D_SNARE ? &sh->snare : d == D_HAT ? &sh->hat : d == D_TOM ? &sh->tom
                 : d == D_CRASH ? &sh->crash : d == D_RIDE ? &sh->ride : &sh->perc;
    if (h->w == W_NONE) return;
    const int n = nlights(s);
    unsigned char m[MAXL];
    where(s, h->w, n, d, pos, m);
    float c[4];
    if (h->h == H_STEP && sh->npal > 0) { s->pal = (s->pal + 1) % sh->npal; for (int k = 0; k < 4; k++) c[k] = sh->pal[s->pal][k] / 255.0f; }
    else for (int k = 0; k < 4; k++) c[k] = h->c[k] / 255.0f;
    const float g = h->h == H_STROBE ? 1 : 0.35f + 0.65f * vel;
    for (int l = 0; l < n; l++) {
        if (!m[l]) continue;
        if (h->h == H_DIP) { s->dip[l] = fmaxf(s->dip[l], 0.85f * vel); continue; }
        for (int k = 0; k < 4; k++) s->fl[l][k] = h->h == H_STROBE ? c[k] * g : fmaxf(s->fl[l][k], c[k] * g);
        s->ldecay[l] = fmaxf(0.04f, h->decay > 0 ? h->decay : 0.25f);
    }
}
static void gm_hit(Plugin *s, const Show *sh, int note, float vel) {   /* General MIDI drums -> the show's parts */
    static const signed char TOMPOS[128] = {[41] = 1, [43] = 2, [45] = 3, [47] = 4, [48] = 5, [50] = 6};
    int d = D_PERC; float pos = 0.5f;
    if (note == 35 || note == 36) d = D_KICK;
    else if (note == 37 || note == 38 || note == 39 || note == 40) d = D_SNARE;
    else if (note == 42 || note == 44 || note == 46) d = D_HAT;
    else if (TOMPOS[note]) { d = D_TOM; pos = (TOMPOS[note] - 1) / 5.0f; }
    else if (note == 49 || note == 52 || note == 55 || note == 57) d = D_CRASH;
    else if (note == 51 || note == 53 || note == 59) d = D_RIDE;
    s->counts[d]++;
    hit(s, sh, d, vel, pos);
}
static void lights_frame(Plugin *s, double t, float dt) {   /* (mu held) */
    const Show *sh = &SHOWS[s->show];
    const int n = nlights(s), stride = option_of(s->norm[kLayout], 2) ? 3 : 4, start = (int)pv(&P[kStart], s->norm[kStart]) - 1;
    const float speed = pv(&P[kSpeed], s->norm[kSpeed]);
    /* the events */
    while (s->ev_r != s->ev_w) {
        __sync_synchronize();
        const Ev e = s->ev[s->ev_r % EVN];
        s->ev_r++;
        if (e.type == EV_HIT) hit(s, sh, e.n, e.v / 127.0f, 0.5f); else if (e.type == EV_ALLOFF) { memset(s->held, 0, sizeof s->held); memset(s->prog, 0, sizeof s->prog); }
        else if (e.type == EV_ON && e.role == R_DRUMS) gm_hit(s, sh, e.n, e.v / 127.0f); else if (e.role == R_BASS) s->held[0][e.n] = e.type == EV_ON ? (unsigned char)(e.v ? e.v : 1) : 0;
        else if (e.role == R_KEYS) s->held[1][e.n] = e.type == EV_ON ? (unsigned char)(e.v ? e.v : 1) : 0;
        else if (e.role == R_LIGHTS) s->prog[e.v >> 7][e.n] = e.type == EV_ON ? (unsigned char)((e.v & 127) ? (e.v & 127) : 1) : 0;
    }
    /* bass: the lowest held note (the file), else what's heard */
    float blvl = 0; int bpc = -1;
    for (int k = 0; k < 128; k++) if (s->held[0][k]) { bpc = k % 12; blvl = s->held[0][k] / 127.0f; break; }
    if (bpc < 0 && s->ls_bass_lvl > 0.05f) { bpc = s->ls_bass_pc; blvl = s->ls_bass_lvl; }
    /* keys: the notes held (the file), else the chroma heard */
    float chroma[12] = {0}, klvl = 0;
    for (int k = 0; k < 128; k++) if (s->held[1][k]) { const float v = s->held[1][k] / 127.0f; if (v > chroma[k % 12]) chroma[k % 12] = v; if (v > klvl) klvl = v; }
    if (klvl <= 0 && s->ls_keys_lvl > 0.05f) { for (int k = 0; k < 12; k++) chroma[k] = s->chroma[k] * s->ls_keys_lvl; klvl = s->ls_keys_lvl; }
    /* the colours */
    const float ease_on = 1 - expf(-dt / 0.03f), ease_off = 1 - expf(-dt / (0.25f * speed));
    for (int part = 0; part < 2; part++) {
        const Cont *c = part ? &sh->keys : &sh->bass;
        float (*cur)[4] = part ? s->ck_ : s->cb_;
        unsigned char m[MAXL];
        where(s, c->w, n, 7, 0.5f, m);
        int order[12], no = 0;
        if (part && c->m == C_SPREAD) {   /* the notes sounding, strongest first */
            for (int k = 0; k < 12; k++) if (chroma[k] > 0.2f * klvl && chroma[k] > 0.02f) order[no++] = k;
            for (int a = 0; a < no; a++) for (int b = a + 1; b < no; b++) if (chroma[order[b]] > chroma[order[a]]) { int x = order[a]; order[a] = order[b]; order[b] = x; }
        }
        float hue_c[4] = {0};
        if (part && c->m == C_PITCH && klvl > 0) {   /* the chord's colour: its notes' hues averaged round the wheel */
            float x = 0, y = 0;
            for (int k = 0; k < 12; k++) { x += chroma[k] * cosf(2 * PI * k / 12); y += chroma[k] * sinf(2 * PI * k / 12); }
            int best = 0; for (int k = 1; k < 12; k++) if (chroma[k] > chroma[best]) best = k;
            const float h = x * x + y * y > 1e-6f ? atan2f(y, x) / (2 * PI) : best / 12.0f;
            hsv(h, 1, 1, hue_c); hue_c[3] = 0;
        }
        for (int l = 0, j = 0; l < n; l++) {
            float want[4] = {0};
            const float lvl = part ? klvl : blvl;
            if (m[l] && c->m != C_OFF && lvl > 0) {
                float col[4] = {0};
                if (c->m == C_FIXED) for (int k = 0; k < 4; k++) col[k] = c->c[k] / 255.0f;
                else if (c->m == C_PAL && sh->npal) for (int k = 0; k < 4; k++) col[k] = sh->pal[s->pal][k] / 255.0f;
                else if (c->m == C_SPREAD && part) { if (no) { const int pc = order[j++ % no]; pc_colour(pc, col); for (int k = 0; k < 4; k++) col[k] *= chroma[pc] / klvl; } }
                else if (part) memcpy(col, hue_c, sizeof col);
                else if (bpc >= 0) pc_colour(bpc, col);
                for (int k = 0; k < 4; k++) want[k] = col[k] * lvl * c->level;
            }
            for (int k = 0; k < 4; k++) cur[l][k] += (want[k] > cur[l][k] ? ease_on : ease_off) * (want[k] - cur[l][k]);
        }
    }
    /* the background */
    float bg[4];
    for (int k = 0; k < 4; k++) bg[k] = sh->bg[k] / 255.0f * s->norm[kBg] * 1.0f;
    s->bgturn += sh->drift / 360.0f * dt;
    s->bgturn -= floorf(s->bgturn);
    if (sh->drift > 0) hue_turn(bg, s->bgturn);
    /* programmed lights (channel 16: C0 octave all lights, C1 light 1, C2 light 2 ...; channel 15 the same from light 9) */
    float prog[MAXL][4]; memset(prog, 0, sizeof prog);
    int strobe = 0, black = 0;
    for (int b = 0; b < 2; b++) for (int k = 0; k < 128; k++) {
        if (!s->prog[b][k]) continue;
        const float v = s->prog[b][k] / 127.0f;
        if (k < 12) { if (k == 0) strobe = 1; else if (k == 1) black = 1; else if (k == 2) for (int l = 0; l < n; l++) prog[l][3] = fmaxf(prog[l][3], v); continue; }
        float col[4];
        static const unsigned char PROGC[12][4] = {RED, ORANGE, YELLOW, LIME, GREEN, TEAL, CYAN, SKY, BLUE, PURPLE, MAGENTA, WHITE};
        for (int q = 0; q < 4; q++) col[q] = PROGC[k % 12][q] / 255.0f * v;
        const int oct = k / 12 - 1;   /* C0 = octave 0 (notes 12..23) */
        for (int l = 0; l < n; l++)
            if (oct == 0 || (oct >= 1 && l == b * 8 + oct - 1)) for (int q = 0; q < 4; q++) prog[l][q] = fmaxf(prog[l][q], col[q]);
    }
    /* the frame */
    memset(s->layer, 0, NCH);
    const float bright = s->norm[kBright], turn = pv(&P[kHue], s->norm[kHue]) / 360.0f;
    const int blackout = s->norm[kBlack] > 0.5f || black, test = t - s->test_at < 4;
    for (int l = 0; l < n; l++) {
        const float k_fl = expf(-3 * dt / (fmaxf(0.04f, s->ldecay[l] > 0 ? s->ldecay[l] : 0.25f) * speed));
        float c[4];
        for (int k = 0; k < 4; k++) {
            c[k] = fmaxf(fmaxf(bg[k], s->fl[l][k]), fmaxf(fmaxf(s->cb_[l][k], s->ck_[l][k]), prog[l][k]));
            s->fl[l][k] *= k_fl;
        }
        for (int k = 0; k < 4; k++) c[k] *= 1 - s->dip[l];
        s->dip[l] *= expf(-3 * dt / (0.2f * speed));
        if (strobe) { const int on = ((int)(t * 20)) % 2 == 0; for (int k = 0; k < 4; k++) c[k] = on ? 1 : 0; }
        if (test) {   /* each light red, green, blue, white in turn, one second each */
            const int ph = (int)((t - s->test_at)); memset(c, 0, sizeof c); c[ph & 3] = 1;
        }
        if (turn > 0.0014f && turn < 0.9986f) hue_turn(c, turn);
        if (stride == 3) for (int k = 0; k < 3; k++) c[k] = fminf(1, c[k] + c[3]);
        for (int k = 0; k < stride; k++) {
            const int ch = start + l * stride + k;
            if (ch < NCH) s->layer[ch] = blackout ? 0 : (unsigned char)lrintf(clampf(c[k] * bright, 0, 1) * 255);
        }
    }
}
/* the keys' chroma from the half-rate copy (an FFT of the newest 4096) */
static float fft_re[KN], fft_im[KN], fft_win[KN];
static void fft(float *re, float *im, int n) {
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const float a = -2 * PI / (float)len, wr = cosf(a), wi = sinf(a);
        for (int i = 0; i < n; i += len) {
            float cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                const float ur = re[i + k], ui = im[i + k];
                const float vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci, vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k] = ur + vr; im[i + k] = ui + vi; re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
                const float nr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nr;
            }
        }
    }
}
static void chroma(Plugin *s) {
    if (s->ls_keys_lvl <= 0.02f) { for (int k = 0; k < 12; k++) s->chroma[k] *= 0.8f; return; }
    const unsigned w = s->kw;
    if (!fft_win[1]) for (int i = 0; i < KN; i++) fft_win[i] = 0.5f - 0.5f * cosf(2 * PI * (float)i / KN);
    for (int i = 0; i < KN; i++) { fft_re[i] = s->kring[(w + (unsigned)i) % KN] * fft_win[i]; fft_im[i] = 0; }
    fft(fft_re, fft_im, KN);
    const float fsd = s->fs / 2, bin = fsd / KN;
    float c[12] = {0}, mx = 0;
    for (int k = (int)(110 / bin); k < (int)(2100 / bin) && k < KN / 2; k++) {
        const float m = fft_re[k] * fft_re[k] + fft_im[k] * fft_im[k];
        const float midi = 69 + 12 * log2f((float)k * bin / 440);
        const float off = midi - roundf(midi);
        if (fabsf(off) > 0.35f) continue;
        c[((int)lrintf(midi) % 12 + 12) % 12] += sqrtf(m);
    }
    for (int k = 0; k < 12; k++) mx = fmaxf(mx, c[k]);
    for (int k = 0; k < 12; k++) { const float v = mx > 0 ? c[k] / mx : 0; s->chroma[k] += 0.5f * (v * v * v - s->chroma[k]); }
}
static void *light_thread(void *arg) {
    Plugin *s = (Plugin *)arg;
    double last = now_s(), texts = 0;
    unsigned notes_logged = 0, snap[20][8] = {{0}};   /* the counts every 0.25 s: Heard = the last 5 s */
    int snap_at = 0;
    dmx_log(&s->o, "Light Show started");
    while (s->run) {
        const double t = now_s();
        const float dt = (float)fmin(0.2, t - last);
        last = t;
        chroma(s);
        unsigned char frame[NCH], sent[NCH];
        pthread_mutex_lock(&s->mu);
        /* same show everywhere: another Light Show picked one */
        if (s->o.bus && s->norm[kShared] > 0.5f && s->o.bus->show_seq != s->seen_seq) {
            s->seen_seq = s->o.bus->show_seq;
            const int sh = s->o.bus->show;
            if (sh >= 0 && sh < NSHOWS && sh != s->show) { s->show = sh; s->pal = 0; set_stepper(s, kShow, sh, NSHOWS); text_changed(s, kShowInfo); }
        }
        lights_frame(s, t, dt);
        memcpy(frame, s->layer, NCH);
        char want[128], ports[600];
        dmx_want(&s->o, want, ports, sizeof ports);
        const int box = option_of(s->norm[kBox], 3);
        pthread_mutex_unlock(&s->mu);
        char st[200];
        unsigned total = 0;
        for (int k = 0; k < 8; k++) total += s->counts[k];
        dmx_io(&s->o, "Light Show", want, box, ports, frame, sent, st, sizeof st, total, &notes_logged);
        if (t - texts >= 0.25) {
            texts = t;
            char a[96], b[96], h[160];
            int n = snprintf(a, sizeof a, "1-8:");
            for (int c = 0; c < 8; c++) n += snprintf(a + n, sizeof a - (size_t)n, " %d", sent[c]);
            n = snprintf(b, sizeof b, "9-16:");
            for (int c = 8; c < 16; c++) n += snprintf(b + n, sizeof b - (size_t)n, " %d", sent[c]);
            /* what it heard (or played from the file) in the last five seconds */
            static const char *const DN[7] = {"kick", "snare", "hat", "tom", "crash", "ride", "perc"};
            const unsigned *old = snap[snap_at];   /* (5 s ago) */
            n = 0; h[0] = 0;
            for (int k = 0; k < 7; k++) {
                const unsigned c = s->counts[k] - old[k];
                if (c) n += snprintf(h + n, sizeof h - (size_t)n, "%s%s %u", n ? ", " : "", DN[k], c);
            }
            for (int k = 0; k < 8; k++) snap[snap_at][k] = s->counts[k];
            snap_at = (snap_at + 1) % 20;
            if (s->ls_bass_lvl > 0.05f) n += snprintf(h + n, sizeof h - (size_t)n, "%sbass %s", n ? ", " : "", PCN[s->ls_bass_pc]);
            if (s->ls_keys_lvl > 0.05f) {
                n += snprintf(h + n, sizeof h - (size_t)n, "%skeys", n ? ", " : "");
                for (int k = 0; k < 12; k++) if (s->chroma[k] > 0.4f) n += snprintf(h + n, sizeof h - (size_t)n, " %s", PCN[k]);
            }
            if (s->file_ok && s->fplaying) n += snprintf(h + n, sizeof h - (size_t)n, "%sfile beat %.0f of %.0f", n ? ", " : "", floor(s->fbeat) + 1, s->flen);
            if (!n) snprintf(h, sizeof h, "Nothing heard in the last 5 s");
            pthread_mutex_lock(&s->mu);
            if (strcmp(st, s->status)) { snprintf(s->status, sizeof s->status, "%s", st); text_changed(s, kStatus); }
            if (strcmp(a, s->sent[0])) { snprintf(s->sent[0], sizeof s->sent[0], "%s", a); text_changed(s, kSent1); }
            if (strcmp(b, s->sent[1])) { snprintf(s->sent[1], sizeof s->sent[1], "%s", b); text_changed(s, kSent2); }
            if (strcmp(h, s->heard)) { snprintf(s->heard, sizeof s->heard, "%s", h); text_changed(s, kHeard); }
            pthread_mutex_unlock(&s->mu);
        }
        usleep(25000);
    }
    bus_detach(&s->o);
    return NULL;
}

/* ==== the host side ============================================================================================ */
static void process(AEffect *e, float **in, float **out, int32_t n) {
    Plugin *s = (Plugin *)e->object;
    if (s->master) {
        for (int i = 0; i < kNumParams; i++)
            if (s->repaint[i] == 2) { s->repaint[i] = 1; s->master(e, audioMasterAutomate, i, 0, NULL, s->norm[i] > 0.5f ? 0.999f : 0.001f); }
            else if (s->repaint[i] == 1 || s->automate[i]) { s->repaint[i] = s->automate[i] = 0; s->master(e, audioMasterAutomate, i, 0, NULL, s->norm[i]); s->update_display = 1; }
        if (s->update_display) { s->update_display = 0; s->master(e, audioMasterUpdateDisplay, 0, 0, NULL, 0); }
    }
    const int src = option_of(s->norm[kSource], 3);
    if (in && in[0] && (src == 0 || src == 2)) listen(s, in[0], in[1], n);
    if (src >= 1) file_play(s, e, n);
    else if (s->fplaying) { push(s, EV_ALLOFF, 0, 0, 0); s->fplaying = 0; }
    for (int c = 0; c < 2; c++) {   /* (the sound passes through, cleaned) */
        if (!out || !out[c]) continue;
        const float *x = in && in[c] ? in[c] : in && in[0] ? in[0] : NULL;
        for (int i = 0; i < n; i++) { float v = x ? x[i] : 0; out[c][i] = finite_bits(v) ? clampf(v, -4, 4) : 0; }
    }
}
static void pick_show(Plugin *s, int sh, int broadcast) {   /* (mu held) */
    s->show = (sh % NSHOWS + NSHOWS) % NSHOWS;
    s->pal = 0;
    set_stepper(s, kShow, s->show, NSHOWS);
    text_changed(s, kShowInfo);
    if (broadcast && s->o.bus && s->norm[kShared] > 0.5f) {
        s->o.bus->show = s->show;
        __sync_synchronize();
        s->seen_seq = __sync_add_and_fetch(&s->o.bus->show_seq, 1);
    }
}
static void part_show(Plugin *s) { set_stepper(s, kTrk, s->cur_part, s->nparts); s->norm[kTrkRole] = (float)s->prole[s->cur_part] / 5; s->automate[kTrkRole] = 1; text_changed(s, kFileInfo); }
static void step_list(Plugin *s, int which, int dir) {   /* (mu held) */
    if (which == kShow) pick_show(s, s->show + dir, 1);
    else if (which == kFile) { scan_files(s); if (s->nfiles) load_file(s, s->cur_file < 0 ? (dir > 0 ? 0 : s->nfiles - 1) : (s->cur_file + dir + s->nfiles) % s->nfiles, 0); text_changed(s, kFileInfo); part_show(s); }
    else if (which == kTrk && s->nparts) { s->cur_part = (s->cur_part + dir + s->nparts) % s->nparts; part_show(s); }
    else if (which == kPort) {
        scan_ports(&s->o);
        s->o.port = (s->o.port + dir + s->o.nports) % s->o.nports;
        memcpy(s->o.port_name, s->o.ports[s->o.port], 128);
        set_stepper(s, kPort, s->o.port, s->o.nports);
    }
}
static int count_of(Plugin *s, int w) { return w == kShow ? NSHOWS : w == kFile ? s->nfiles : w == kTrk ? s->nparts : s->o.nports; }
static int current_of(Plugin *s, int w) { return w == kShow ? s->show : w == kFile ? s->cur_file : w == kTrk ? s->cur_part : s->o.port; }
static void setParameter(AEffect *e, int32_t i, float v) {
    Plugin *s = (Plugin *)e->object;
    if (i < 0 || i >= kNumParams || is_text(i)) return;
    v = clampf(v, 0, 1);
    pthread_mutex_lock(&s->mu);
    static const int STEPPERS[] = {kShow, kFile, kTrk, kPort};
    for (int k = 0; k < 4; k++) {
        const int st = STEPPERS[k];
        if (i == st + 1 || i == st + 2) { if (v > 0.5f) step_list(s, st, i == st + 1 ? -1 : 1); s->norm[i] = 0; goto out; }
        if (i == st) {   /* exact: a project restoring (the chunk has it); a Q-Link nudge steps one */
            const int n = count_of(s, st);
            const float pos = v * (float)(n > 1 ? n - 1 : 1), cur = (float)current_of(s, st);
            if (st == kShow && fabsf(pos - roundf(pos)) <= 0.001f && (int)roundf(pos) != s->show && n > 1) pick_show(s, (int)roundf(pos), 1);   /* (automation) */
            else if (fabsf(pos - roundf(pos)) > 0.001f && fabsf(pos - cur) < 1.5f) step_list(s, st, pos > cur ? 1 : -1);
            else s->automate[i] = 1;
            goto out;
        }
    }
    switch (i) {
    case kTest: if (v > 0.5f) s->test_at = now_s(); s->norm[i] = 0; break;
    case kTrkRole:
        s->norm[i] = snap(&P[i], v, s->norm[i]);
        if (s->cur_part < s->nparts) s->prole[s->cur_part] = (unsigned char)option_of(s->norm[i], 6);
        text_changed(s, kFileInfo); break;
    case kShared:
        s->norm[i] = v > 0.5f ? 1.0f : 0.0f;
        if (s->norm[i] > 0.5f && s->o.bus) s->seen_seq = s->o.bus->show_seq - 1;   /* (joins the others' show) */
        s->update_display = 1; break;
    default: s->norm[i] = snap(&P[i], v, s->norm[i]); s->update_display = 1;
    }
out:
    pthread_mutex_unlock(&s->mu);
}
static float getParameter(AEffect *e, int32_t i) { Plugin *s = (Plugin *)e->object; return i >= 0 && i < kNumParams ? s->norm[i] : 0; }

static void display(Plugin *s, int i, char *t, int max) {
    pthread_mutex_lock(&s->mu);
    switch (i) {
    case kStatus: snprintf(t, (size_t)max, "%s", s->status); break;
    case kShow: snprintf(t, (size_t)max, "%d %s", s->show + 1, SHOWS[s->show].name); break;
    case kShowInfo: snprintf(t, (size_t)max, "%s", SHOWS[s->show].info); break;
    case kHeard: snprintf(t, (size_t)max, "%s", s->heard); break;
    case kFile: snprintf(t, (size_t)max, "%s", s->cur_file >= 0 && s->cur_file < s->nfiles ? base_name(s->files[s->cur_file]) : "Pick a MIDI file"); break;
    case kFileInfo: file_info(s, t, max); break;
    case kTrk:
        if (s->cur_part < s->nparts) { const FPart *q = &s->part[s->cur_part]; snprintf(t, (size_t)max, "%s (ch %d): %s%s", q->name, q->ch + 1, TROLES[part_role(s, s->cur_part)], s->prole[s->cur_part] ? "" : " (auto)"); }
        else snprintf(t, (size_t)max, "-");
        break;
    case kHelp1: snprintf(t, (size_t)max, "Lights track (ch 16): C0-B0 every light, C1 light 1, C2 light 2 ... C8 light 8"); break;
    case kHelp2: snprintf(t, (size_t)max, "The note picks the colour: C red, D yellow, E green, F# cyan, G# blue, A# magenta, B white"); break;
    case kHelp3: snprintf(t, (size_t)max, "C-1 strobe, C#-1 blackout, D-1 all white. Ch 15: lights 9-16. Velocity = brightness"); break;
    case kPort: snprintf(t, (size_t)max, "%s", s->o.port_name); break;
    case kSent1: snprintf(t, (size_t)max, "%s", s->sent[0]); break;
    case kSent2: snprintf(t, (size_t)max, "%s", s->sent[1]); break;
    case kLights: { const int n = (int)pv(&P[i], s->norm[i]), st = option_of(s->norm[kLayout], 2) ? 3 : 4, c0 = (int)pv(&P[kStart], s->norm[kStart]);
                    snprintf(t, (size_t)max, "%d (ch %d-%d)", n, c0, c0 + n * st - 1); break; }
    case kHue: { const float h = pv(&P[i], s->norm[i]); if (h < 0.5f || h > 359.5f) snprintf(t, (size_t)max, "Off"); else snprintf(t, (size_t)max, "%.0f deg", h); break; }
    case kSpeed: snprintf(t, (size_t)max, "x%.2f", pv(&P[i], s->norm[i])); break;
    case kShowPrev: case kFilePrev: case kTrkPrev: case kPortPrev: snprintf(t, (size_t)max, "<"); break;
    case kShowNext: case kFileNext: case kTrkNext: case kPortNext: snprintf(t, (size_t)max, ">"); break;
    default: pdisplay(&P[i], s->norm[i], t);
    }
    pthread_mutex_unlock(&s->mu);
}

/* the chunk: "LSHW1", the port, the show, the file and its part roles, then every parameter */
static char chunk_buf[8192];
static int get_chunk(Plugin *s, void **out) {
    pthread_mutex_lock(&s->mu);
    int n = snprintf(chunk_buf, sizeof chunk_buf, "LSHW1\nport %s\nshow %d\nfile %s\nroles", s->o.port_name, s->show,
                     s->cur_file >= 0 && s->cur_file < s->nfiles ? s->files[s->cur_file] : "");
    for (int k = 0; k < MAXFT; k++) n += snprintf(chunk_buf + n, sizeof chunk_buf - (size_t)n, " %d", s->prole[k]);
    n += snprintf(chunk_buf + n, sizeof chunk_buf - (size_t)n, "\n");
    for (int i = 0; i < kNumParams; i++)
        if (!is_text(i) && P[i].kind != K_PRESET && P[i].kind != K_BUTTON && i != kTrkRole) n += snprintf(chunk_buf + n, sizeof chunk_buf - (size_t)n, "p %s %.5f\n", P[i].key, s->norm[i]);
    pthread_mutex_unlock(&s->mu);
    *out = chunk_buf;
    return n;
}
static void set_chunk(Plugin *s, const char *p, int len) {
    if (!p || len < 6 || memcmp(p, "LSHW1\n", 6)) return;
    char *t = malloc((size_t)len + 1);
    if (!t) return;
    memcpy(t, p, (size_t)len); t[len] = 0;
    pthread_mutex_lock(&s->mu);
    char file[256] = "";
    unsigned char roles[MAXFT] = {0};
    for (char *line = strtok(t + 6, "\n"); line; line = strtok(NULL, "\n")) {
        int a;
        if (!strncmp(line, "port ", 5)) snprintf(s->o.port_name, sizeof s->o.port_name, "%s", line + 5);
        else if (sscanf(line, "show %d", &a) == 1 && a >= 0 && a < NSHOWS) pick_show(s, a, 0);
        else if (!strncmp(line, "file ", 5)) snprintf(file, sizeof file, "%s", line + 5);
        else if (!strncmp(line, "roles", 5)) { char *q = line + 5; for (int k = 0; k < MAXFT; k++) { long r = strtol(q, &q, 10); roles[k] = (unsigned char)(r >= 0 && r <= 5 ? r : 0); } }
        else if (!strncmp(line, "p ", 2)) {
            char key[40]; float v;
            if (sscanf(line + 2, "%39s %f", key, &v) == 2)
                for (int i = 0; i < kNumParams; i++) if (!strcmp(P[i].key, key)) { s->norm[i] = clampf(v, 0, 1); s->automate[i] = 1; }
        }
    }
    scan_ports(&s->o);
    set_stepper(s, kPort, s->o.port, s->o.nports);
    if (file[0]) {
        s->files_at = 0; scan_files(s);
        for (int i = 0; i < s->nfiles; i++) if (!strcmp(s->files[i], file)) { memcpy(s->prole, roles, sizeof roles); load_file(s, i, 1); }
        part_show(s);
    }
    text_changed(s, kFileInfo);
    pthread_mutex_unlock(&s->mu);
    free(t);
}

static intptr_t dispatcher(AEffect *e, int32_t op, int32_t idx, intptr_t val, void *p, float opt) {
    Plugin *s = (Plugin *)e->object;
    switch (op) {
    case effOpen: return 1;
    case effClose:
        if (s->started) { s->run = 0; pthread_join(s->th, NULL); } else bus_detach(&s->o);
        free(s->fev);
        pthread_mutex_destroy(&s->mu);
        free(s);
        return 1;
    case effGetParamName: if (idx >= 0 && idx < kNumParams) copy_str(p, P[idx].name, 32); return 1;
    case effGetParamLabel: copy_str(p, "", 8); return 1;
    case effGetParamDisplay: if (idx >= 0 && idx < kNumParams) { char t[100] = {0}; display(s, idx, t, 73); copy_str(p, t, 73); } return 1;
    case effCanBeAutomated: return idx >= 0 && idx < kNumParams && !is_text(idx);
    case effGetPlugCategory: return kPlugCategEffect;
    case effGetEffectName: case effGetProductString: copy_str(p, "Light Show", 32); return 1;
    case effGetVendorString: copy_str(p, VC_VENDOR, 32); return 1;
    case effGetVendorVersion: return 1000;
    case effGetVstVersion: return 2400;
    case effSetSampleRate: if (opt > 1000) s->fs = opt; return 1;
    case effSetBlockSize: case effMainsChanged: return 1;
    case effGetChunk: return p ? get_chunk(s, (void **)p) : 0;
    case effSetChunk: set_chunk(s, (const char *)p, (int)val); return 1;
    case 25: {   /* effProcessEvents: the MPC's MIDI inputs (picklist.h): Program Change = show, CC 21 blackout, 120/123 all off */
        const VstEvents *ev = (const VstEvents *)p;
        for (int k = 0; ev && k < ev->numEvents; k++) {
            if (!ev->events[k] || ev->events[k]->type != 1) continue;
            const unsigned char *m = ev->events[k]->midiData;
            const int st = m[0] & 0xf0;
            pthread_mutex_lock(&s->mu);
            if (st == 0xC0) pick_show(s, (m[1] & 127) % NSHOWS, 1);
            else if (st == 0xB0 && m[1] == 21) { s->norm[kBlack] = m[2] >= 64 ? 1.0f : 0.0f; s->automate[kBlack] = 1; }
            else if (st == 0xB0 && (m[1] == 120 || m[1] == 123)) { memset(s->fl, 0, sizeof s->fl); }
            pthread_mutex_unlock(&s->mu);
        }
        return 1;
    }
    case effCanDo: return p && (!strcmp((const char *)p, "receiveVstEvents") || !strcmp((const char *)p, "receiveVstMidiEvent")) ? 1 : -1;
    default: return 0;
    }
}

/* full-page lists: Shows, MIDI Files, Parts, Ports */
static const int LIST_PARAM[] = {kShow, kFile, kTrk, kPort};
static int ls_pick(AEffect *e, int list, int op, int i, char *out, int max) {
    Plugin *s = (Plugin *)e->object;
    const int w = LIST_PARAM[list];
    pthread_mutex_lock(&s->mu);
    if (op == PL_COUNT && w == kFile) scan_files(s);
    if (op == PL_COUNT && w == kPort && now_s() - s->o.ports_at > 1) scan_ports(&s->o);
    int r = 0;
    if (op == PL_COUNT) r = count_of(s, w);
    else if (op == PL_CURRENT) r = current_of(s, w);
    else if (op == PL_NAME && i >= 0 && i < count_of(s, w)) {
        if (w == kShow) snprintf(out, (size_t)max, "%d %s", i + 1, SHOWS[i].name);
        else if (w == kFile) snprintf(out, (size_t)max, "%s", base_name(s->files[i]));
        else if (w == kTrk) snprintf(out, (size_t)max, "%s: %s", s->part[i].name, TROLES[part_role(s, i)]);
        else snprintf(out, (size_t)max, "%s%s%s", s->o.ports[i], s->o.pinfo[i][0] ? "  " : "", s->o.pinfo[i]);
    } else if (op == PL_CHOOSE && i >= 0 && i < count_of(s, w)) {
        if (w == kShow) pick_show(s, i, 1);
        else if (w == kFile) { load_file(s, i, 0); part_show(s); }
        else if (w == kTrk) { s->cur_part = i; part_show(s); }
        else { s->o.port = i; memcpy(s->o.port_name, s->o.ports[i], 128); set_stepper(s, kPort, i, s->o.nports); }
    }
    pthread_mutex_unlock(&s->mu);
    return r;
}
static const char *const LIST_KEYS[] = {"show", "file", "trk", "port"};
static const char *const LIST_TITLES[] = {"Shows", "MIDI Files", "Parts", "DMX Ports"};
static const PickLists LISTS = {4, LIST_KEYS, LIST_TITLES, ls_pick, 1};

static AEffect *make(audioMasterCallback master) {
    Plugin *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->master = master;
    s->fs = 44100;
    pthread_mutex_init(&s->mu, NULL);
    for (int i = 0; i < kNumParams; i++) s->norm[i] = pn(&P[i], P[i].def);
    s->cur_file = -1;
    snprintf(s->o.port_name, sizeof s->o.port_name, "Auto");
    snprintf(s->status, sizeof s->status, "Starting");
    snprintf(s->heard, sizeof s->heard, "Nothing yet: play the track");
    snprintf(s->sent[0], sizeof s->sent[0], "1-8:");
    snprintf(s->sent[1], sizeof s->sent[1], "9-16:");
    s->olo.at = s->omid.at = s->ohi.at = -100000;
    dmx_out_init(&s->o);
    if (s->o.bus && s->o.bus->show_seq) { const int sh = s->o.bus->show; s->seen_seq = s->o.bus->show_seq; if (sh >= 0 && sh < NSHOWS) s->show = sh; }   /* (joins the show playing) */
    s->norm[kShow] = (float)s->show / (NSHOWS - 1);
    memset((void *)s->automate, 0, sizeof s->automate);
    memset((void *)s->repaint, 0, sizeof s->repaint);
    filters(s);
    s->run = 1;
    s->started = pthread_create(&s->th, NULL, light_thread, s) == 0;
    AEffect *e = &s->fx;
    e->magic = VST_MAGIC;
    e->dispatcher = dispatcher;
    e->process = process;
    e->processReplacing = process;
    e->setParameter = setParameter;
    e->getParameter = getParameter;
    e->numPrograms = 1;
    e->numParams = kNumParams;
    e->numInputs = 2;
    e->numOutputs = 2;
    e->flags = effFlagsCanReplacing | effFlagsProgramChunks;
    e->object = s;
    e->uniqueID = 0x4c534857;   /* 'LSHW' */
    e->version = 1000;
    return e;
}
#ifndef LS_PARAMS
__attribute__((visibility("default"))) AEffect *VSTPluginMain(audioMasterCallback master) { return pl_wrap(master, make, &LISTS); }
#else
int main(void) { write_params_json("Light Show", P, kNumParams, &LISTS); return 0; }
#endif
