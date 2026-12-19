/* SPDX-License-Identifier: GPL-3.0-only */
/* HELP (SEL + GLO): the screen you're on, in full. PRESETS scrolls; any button, or another knob, closes it. On EDIT and FX
 * the module's whole text and its knobs; on LFO's modulator its own; on ENV the page's. Included by oss_ui.c. */

static uint8_t help_on;
static uint16_t help_at;                                /* the first line shown */
static uint8_t help_eat;                                /* 1 + the button whose release HELP keeps (the one that opened or closed it) */
uint32_t ui_help(void) { return help_on ? 1u + help_at : 0u; }   /* (the tests) 0: closed; else 1 + the first line shown */
#define HELP_W 38u                                      /* characters a line */
#define HELP_ROWS 20u

#ifdef RECESS
static const char *const HELP_HOME[HP_N] = {
    TX("THE GRID: ALL 16 LANES, THEIR STEPS, THE PLAYHEAD. ALGORITHM CHOOSES THE LANE YOU WORK ON; THE KNOBS ARE ITS OWN. "
    "BLACK KEYS 1-8 MUTE LANES 1-8 AT THE NEXT BAR (SEL: 9-16; HELD A SECOND: SOLO). BLACK KEY 9 HELD: FILL; 10: PADS "
    "(THE WHITE KEYS HIT THE LANES); 11: THE SONG. HOME AGAIN: PERFORM, PATTERNS, SCENES, SONG, GENERATE, DICE, MACROS."),
    TX("PERFORM: ENERGY (MORE HITS OR FEWER, EVERY DENSITY KNOB), STEER (WILDER OR CALMER), WEATHER (BOTH DRIFT ON THEIR "
    "OWN), HEARTBEAT (THE TEMPO BREATHES). HOLD A WHITE KEY: STUTTER, REVERSE, HALF, JUMP, RE-ROLL, FREEZE, BURST, "
    "INVERT, FILL. FX HELD + A WHITE KEY: THAT LANE "
    "THROWN TO THE DELAY."),
    TX("PATTERNS: 16 IN A SET. A WHITE KEY QUEUES ONE (IT STARTS AT THE NEXT BAR); SEL + A KEY COPIES, SEL + ANOTHER "
    "PASTES; SEL + OCT- HELD A SECOND CLEARS THE PLAYING ONE. SET (KNOB 1): WHICH OF THE 3 SETS SAVE KEEPS INTO, SEL "
    "LOADS IT. ALL STEPS: EVERY LANE'S LENGTH AT ONCE."),
    TX("SCENES: SEL + A BLACK KEY KEEPS THE KIT IN SCENE 1-4 (SOUNDS, FILTERS, MIX, MUTES, MODULE KNOBS); A BLACK KEY "
    "BRINGS ONE BACK. FADE CROSSFADES FROM SCENE A TO SCENE B. A LOCK STILL WINS OVER A FADED KNOB."),
    TX("SONG: THE PATTERNS IN ORDER, EACH FOR SO MANY BARS; SONG ON PLAYS THEM THROUGH, AND ROUND AGAIN."),
    TX("GENERATE: SEL WRITES THE PLAYING PATTERN'S 16 LANES ANEW IN A STYLE (HOUSE / TECHNO, BREAKS / JUNGLE / DNB, HIP HOP "
    "/ LO-FI, IDM / GLITCH, DUB TECHNO; PRESETS: THE LIST OF THEM); THE SOUNDS, MODULES AND OTHER PATTERNS STAY. DENSITY: HOW MANY OF THE "
    "OPTIONAL HITS; WILD: HOW FAR FROM THE STYLE'S HABITS. SEL + OCT+ UNDOES IT."),
    TX("DICE: A BLACK KEY ROLLS ITS LANE (SEL: 9-16), BY WHAT PLAYS ON IT: A KICK ON THE BEATS, A SNARE ON 2 AND 4... "
    "PRESETS RIGHT ROLLS THE CHOSEN LANE AGAIN, LEFT GOES BACK. THE KNOBS: STEPS, MODULES, FX (WHAT A ROLL CHANGES), "
    "WILD."),
    TX("MACROS: DECAY AND TONE (EVERY LANE'S CUTOFF) -100 TO +100 %, SPACE (THE SENDS) AND CRUSH 0-100 %, ADDED TO EACH "
    "LANE AS IT PLAYS (UNLESS ITS ENV > GROUP > MACROS IS OFF). REC ON, PLAYING: A TURN LOCKS THE MOVE ON THE STEP."),
};
static const char *const HELP_KIT[KP_N] = {
    TX("THE LANE'S STEPS, ON THE 16 WHITE KEYS (OCT- / OCT+: THEIR PAGES, UP TO 64 STEPS). A TAP SELECTS A STEP (AN EMPTY "
    "ONE GETS A HIT); A TAP ON THE SELECTED ONE TURNS IT OFF. THIS PAGE: ITS VELOCITY, LENGTH, ACCENT. HOLD STEPS AND "
    "TURN ANY SOUND KNOB (ENV) TO LOCK IT ON THEM. PRESETS MOVES THE SELECTED STEP; SEL + PRESETS: THE LANE."),
    TX("THE STEP'S CHANCE, HOW LATE, ITS NOTE (BASS AND VOX: THE PITCH)."),
    TX("THE STEP'S CONDITION (FILL, NOT FILL, FIRST, NOT FIRST, PREVIOUS, NEIGHBOUR, A:B) AND RETRIG (COUNT, RATE, FADE)."),
    TX("THE LANE: STEPS (1-64; SEL + STEPS: TWICE AS LONG, THE STEPS COPIED; LEFT: HALF), DIVIDER (1/4 TO 32), OUTPUT, HOLD."),
};
#else
static const char *const HELP_HOME[HP_N] = {
    TX("HOME: EVERY TRACK AT ONCE, WHAT IT PLAYS AND ITS MODULES. THE BLACK KEYS (OR ALGORITHM) CHOOSE A TRACK; "
       "THE KNOBS: ITS MAIN KNOBS. SEL + A BLACK KEY MUTES IT (HELD A SECOND: SOLO). SEL + ALGO COPIES THE WHOLE TRACK "
       "INTO THE NEXT EMPTY ONE. HOME AGAIN: LANES, PERFORM, ORACLE, SCENES, SONG, GENERATE, DICE, MOVING. THE HEADER: "
       "MOVING (SOMETHING CHANGES BY ITSELF), STILL (ALL OF IT HELD), * (NOT SAVED)."),
    TX("LANES: THE LANES TRACK'S 8 LANES AT ONCE, EACH ITS OWN STEPS, LENGTH, DIVIDER, DRIFT AND MODULES, AND HOW THEY PHASE. "
    "THE BLACK KEYS MUTE A LANE AT THE NEXT BAR. THE KNOBS: THE CHOSEN LANE'S STEPS, DIVIDER, LEVEL, DRIFT (A LITTLE "
    "SLOW OR FAST, OFF THE CLOCK, AS TAPE). MAKE LANES: ENV, PRESETS PAST THE LAST SOUND."),
    TX("PERFORM: ENERGY (MORE NOTES OR FEWER, EVERY DENSITY KNOB), STEER (WILDER OR CALMER), WEATHER (BOTH DRIFT ON THEIR "
    "OWN), HEARTBEAT (THE TEMPO BREATHES OVER 8 BARS). HOLD A WHITE KEY: STUTTER, REVERSE, HALF, JUMP, RE-ROLL, FREEZE, "
    "BURST, INVERT, FILL. THE BLACK KEYS MUTE THE TRACKS (HELD A SECOND: SOLO; AGAIN: AS THEY WERE)."),
    TX("ORACLE: EVERY 4-32 BARS A CARD: A KNOB TURNED (GENTLE), A TRACK IN OR OUT (BOLD), A NEW FX (WILD), SHOWN AS IT "
    "HAPPENS. TRANSPOSE MOVES EVERY TRACK; KEYS TRANSPOSE: A KEY SETS IT, FROM C4. THE BLACK KEYS MUTE."),
    TX("SCENES: SEL + A BLACK KEY KEEPS THE SET'S KNOBS IN SCENE 1-4; A BLACK KEY BRINGS ONE BACK. FADE CROSSFADES EVERY "
    "KNOB FROM SCENE A TO SCENE B (THE TRACKS' KEYS SWITCH HALFWAY)."),
    TX("SONG: 16 ENTRIES, EACH A SCENE FOR SO MANY BARS; SONG ON PLAYS THEM IN TURN, AND ROUND AGAIN, THE STRIP "
       "SHOWING WHERE. GENERATE, SONG ON, WRITES ONE: INTRO, A, B, BREAK (THE SCENES BY THOSE NAMES TILL YOU KEEP ONE "
       "YOURSELF)."),
    TX("GENERATE: SEL BUILDS A PIECE IN THE STYLE (PRESETS: THE LIST): ITS OWN PARTS ON THE FIRST TRACKS, 3, A "
       "FOURTH AT COMPLEX 50, A FIFTH AT 80; BEAT: A KICK AND A KIT ON THE LAST TWO (NONE: NO DRUMS). DENSITY: HOW MANY "
       "NOTES. THE BLACK KEYS KEEP A TRACK; NONE KEPT, THE KEY, TEMPO AND SWING COME FROM THE STYLE. A ROW A TRACK: ITS "
       "PART, ITS SOUND, AND (SONG ON) WHERE IT PLAYS. EDIT: THE CHOSEN ROW'S SOUND (ALGORITHM CHOOSES), YOURS: SONG ON, "
       "WHEREVER THE OLD ONE PLAYED; ENDLESS KEEPS IT."),
    TX("DICE: A BLACK KEY ROLLS THAT LANE OF LANES: ITS SOUND AND MODULES, NEAR WHAT IT WAS. AUTO DICE ROLLS ONE EVERY SO "
    "MANY BARS."),
    TX("MOVING: EVERYTHING THAT CHANGES BY ITSELF, A ROW EACH, AS IT'S SET (WHERE: ORACLE, PERFORM, GLO > KEY, "
       "HERE, DICE, LANES, FX). A WHITE KEY HOLDS ITS ROW STILL, ITS SETTINGS KEPT (AGAIN: MOVING); SEL: ALL OF THEM. "
       "MODULES: THE ONES WITH A LOCK UNDER ITS TOP, HELD AS FREEZE. THE KNOBS: THE CHOSEN TRACK'S FREE (BLACK KEYS: THE "
       "TRACK; SKIP: WITHOUT ITS STEPS, A RHYTHM AND NOTES ADDED; WRITE: NEW STEPS EVERY 1-32 BARS, EVERY), ENDLESS: ONE "
       "TRACK BUILT AGAIN EVERY 4-32 BARS, IN TURN."),
};
static const char *const HELP_KIT[KP_N] = {
    TX("THE LANE'S STEPS, ON THE 16 WHITE KEYS. A TAP SELECTS A STEP (AN EMPTY ONE GETS A NOTE); A TAP ON THE SELECTED ONE "
    "TURNS IT OFF. THIS PAGE: ITS NOTE, VELOCITY, LENGTH. PRESETS MOVES THE SELECTED STEP; SEL + PRESETS: THE LANE."),
    TX("THE STEP'S CHANCE, HOW LATE, ITS SLIDE."),
    TX("THE LANE: STEPS (SEL + STEPS: TWICE AS LONG, THE STEPS COPIED; LEFT: HALF), DIVIDER, OUTPUT, HOLD (ITS NOTES HELD "
    "TO THE NEXT: A DRONE)."),
};
#endif
static const char *const HELP_SEQ[SP_N] = {
    TX("SEQ: THE TRACK'S STEPS ON THE 16 WHITE KEYS (OCT- / OCT+: THEIR PAGES). A TAP SELECTS A STEP (AN EMPTY ONE "
       "GETS YOUR LAST NOTE); AGAIN TURNS IT OFF. THIS PAGE: NOTE, VELOCITY, LENGTH, ACCENT. HOLD SEVERAL TO SET THEM "
       "TOGETHER; HELD + OCT- REMOVES THEM. REC: STEP RECORD (EACH KEY A STEP, THEN THE NEXT; SEL TAPPED: A REST). "
       "PRESETS MOVES THE SELECTED STEP."),
    TX("THE STEP: SLIDE (GLIDES INTO IT WITHOUT STARTING AGAIN), CHANCE, LATE (UP TO HALF A STEP)."),
#ifdef RECESS
    TX("THE STEP'S OWN CUTOFF AND DECAY FOR ITS VOICE (0: AS THE SOUND HAS THEM)."),
#else
    TX("TRIG: THE STEP'S CONDITION: FILL (SEL + ARP HELD, OR PERFORM'S FILL), NOT FILL, FIRST (THE FIRST PASS "
       "SINCE PLAY), PREVIOUS (THE TRACK'S LAST CONDITION MET), NEIGHBOUR (THE TRACK ABOVE'S), OR A:B (PASS A OF EVERY "
       "B); ITS RETRIGS: COUNT (2-8), RATE (1/8 TO 1/96), FADE (LOUDER OR SOFTER)."),
    TX("LOCKS: THE STEP'S OWN KNOBS, LISTED. HOLD THE STEP, PRESS ENV STILL HOLDING IT, TURN ANY KNOB (SELECT "
       "TURNS THE PAGES): THAT VALUE ON THIS STEP ONLY; TURNED BACK TO THE TRACK'S, IT LETS GO. SEVERAL HELD: ALL OF "
       "THEM. CUTOFF AND DECAY HERE TOO; CLEAR: ALL THE STEP'S LOCKS. 8 A STEP, 128 A TRACK."),
#endif
    TX("THE TRACK: STEPS (1-128; SEL + STEPS: TWICE AS LONG, THE STEPS COPIED AFTER; LEFT: HALF), DIVIDER (1/4, 1/3, 1/2, 2/3 "
    "PLAY FASTER; 1 TO 32 SLOWER: 32 IS A STEP EVERY TWO BARS), OUTPUT (VOICE, MIDI, BOTH, OFF), MUTE."),
    TX("THE VIEW: LIST, GRID, BARS OR ROLL (SEL + PRESETS); BARS AND ROLL ZOOM OUT TO 32, 64, 128 STEPS. SOLID: PLAYED AS "
    "WRITTEN; DIM AND SOLID: A MODULE CHANGED IT; AN OUTLINE: DROPPED; SMALL: ADDED."),
#ifndef RECESS
    TX("WRITE: PRESETS RIGHT WRITES THE TRACK'S STEPS FROM THESE KNOBS (SEL + SEQ TOO, ANYWHERE IN SEQ); LEFT GOES "
       "BACK, 8 DEEP; SEL + OCT+: THE STEPS BEFORE. A KNOB TURNED AFTER A WRITE REWRITES IT, THE SAME DICE (MORE DENSITY "
       "ADDS NOTES, KEEPS THE REST). RHYTHM: FREE, ON THE BEAT, OFFBEAT, SYNCOPATED, EVEN, BURSTS; LENGTH MIXED: EACH "
       "ITS OWN. THE MODULES STAY AND PLAY ON THEM."),
    TX("WRITE NOTES: SCALE (THE KEY, OR A MOOD OF ITS OWN ON THE KEY'S ROOT), LOW NOTE AND RANGE (WHERE THEY GO), SHAPE: "
    "WALK (STEP BY STEP), LEAPS, RISE, FALL, ARCH (EACH BAR, OR EACH REPEAT), CHORD TONES (1, 3, 5), PEDAL (THE ROOT BY "
    "TURNS), ONE NOTE."),
    TX("WRITE MORE: REPEAT (THE FIRST 2-16 STEPS AGAIN AND AGAIN), VARY (OF THE REPEATS, HOW MANY ARE THEIR OWN), ACCENTS AND "
    "SLIDES (HOW MANY GET ONE)."),
#endif
};
#ifdef RECESS
#define HELP_TRK "LANE"
#else
#define HELP_TRK "TRACK"
#endif
static const char HELP_CHAIN[] =
    TX("THE CHAIN: THE ") HELP_TRK TX("'S TEN SLOTS IN PLAYING ORDER: 3 RHYTHM (WHICH STEPS), 3 PITCH (WHICH NOTE), 4 FX, AND "
    "THE LINKS BETWEEN THEM (OR, AND, XOR, NOT, FLIP; ADD, ALT, PICK, FLIP). SELECT OR A BLACK KEY PICKS A SLOT; PRESETS: "
    "THE MODULES (PICK); THE KNOBS: ITS FIRST FOUR; EDIT: ITS OWN PAGES. SEL + SELECT MOVES IT, SEL + PRESETS COPIES IT "
    "TO AN EMPTY SLOT, SEL + ALGO TO THE NEXT ") HELP_TRK TX(".")
#ifndef RECESS
    TX(" SAVE HELD: THE CHAIN INTO ONE OF YOUR 8 SLOTS; THEY COME BACK LAST IN THIS PAGE'S LIST.")
#endif
    ;
static const char HELP_MOD_RH[] =
    TX("A RHYTHM MODULE SAYS WHICH STEPS PLAY. ITS LINK TO THE ONE BEFORE: OR, AND, XOR, NOT, OR FLIP (IT FLIPS THE ONE "
    "BEFORE'S STEPS FOR GOOD). EDIT: ITS NEXT PAGE (ITS LINK, ITS SHARED FEEL: VELOCITY, LENGTH, SWING...). SEL + PRESETS: "
    "ITS DICE (LEFT: BACK); SEL + OCT+ UNDOES.");
static const char HELP_MOD_PI[] =
    TX("A PITCH MODULE GIVES EACH HIT ITS NOTE. ITS LINK: ADD (IT MOVES THE ONE BEFORE'S NOTES), ALT (THEY TAKE TURNS), PICK "
    "(IT CHOOSES WHICH WRITTEN NOTE), FLIP (IT REWRITES THEM OVER TIME). EDIT: ITS NEXT PAGE (REGISTER, REACH, HOLD...). "
    "SEL + PRESETS: ITS DICE.");
static const char HELP_MOD_FX[] =
    TX("AN FX MODULE CHANGES THE NOTES ON THE WAY OUT, IN THE ORDER OF THE SLOTS; LAST THE TRACK'S KEY (THE FIFTH BLACK KEY). "
    "EDIT: ITS NEXT PAGE: WHEN (ON, SOMETIMES, EVERY NTH PASS, FILL WHILE SEL + ARP IS HELD, ALTERNATE), ON WHICH STEPS, "
    "ITS CHANCE. SEL + PRESETS: ITS DICE.");
static const char HELP_KEY[] =
    TX("THE TRACK'S KEY, ITS LAST STAGE: AFTER THE FX EACH NOTE IS PULLED INTO IT, AS THE KEY WALKS. KEY: FREE, "
       "THE KEY, THE CHORD (THE CHORD NOW), BRIGHTER, DARKER, PARALLEL (A COLOUR OF THE KEY), PENTATONIC (ITS FIVE "
       "SAFEST NOTES). SPICE: OFF THE BEAT, THE CHANCE A NOTE OUTSIDE STAYS OUT. LIVE KEYS: LOCKED (YOURS PLAY INTO IT) "
       "OR FREE. PRESETS: THE KEY.");
static const char HELP_ROSTER[] =
    TX("THE ROSTER: EVERY ROUTE A LINE, BY MODULATOR THEN TARGET, WITH A LIVE BAR. PRESETS CHOOSES ONE; THE KNOBS: "
       "SOURCE, AMOUNT (0 KEEPS IT), VIA (A SECOND ONE SCALES IT), ROUTE. EDIT: WHERE IT GOES; SEL + EDIT REMOVES IT. "
       "THE LAST LINE, + NEW: SOURCE, EDIT, AMOUNT MAKES ONE. SEL + A BLACK KEY: THAT TRACK'S ONLY. OR HOLD LFO, TURN "
       "ANY KNOB: A ROUTE THERE. LFO AGAIN: THE MODULATOR.");
static const char HELP_MODTOR[] =
    TX("A MODULATOR: PRESETS OPENS THE LIST OF TYPES (PICK), THE BLACK KEYS CHOOSE WHICH OF THE 8, THE KNOBS ITS OWN. THE SCOPES SHOW WHAT EACH "
    "PLAYED, THE LAST 7 SECONDS. LFO AGAIN: THE ROSTER.");
#ifdef RECESS
static const char HELP_ENV[] =
    TX("ENV: THE LANE'S SOUND, A SECTION A PAGE (ENV AGAIN: THE NEXT), WITH A PICTURE. PRESETS OPENS THE LIST OF SOUNDS "
    "(PICK), DRUM MACHINE BY DRUM MACHINE. SEL + PRESETS: THE KITS. SAVE HELD: INTO ONE OF YOUR SLOTS.");
#else
static const char HELP_ENV[] =
    TX("ENV: THE TRACK'S SOUND, A SECTION A PAGE (ENV AGAIN: THE NEXT), WITH A PICTURE. PRESETS LISTS THE SOUNDS "
       "(PICK): THE FACTORY ONES BY KIND, YOURS, THE SETS OF 8 FOR LANES. SEL + PRESETS: DICE THIS PAGE (LEFT: BACK). "
       "SAVE HELD: INTO ONE OF YOUR 48 SLOTS. MORPH (THE LAST PAGE): PRESETS PICKS ANOTHER SOUND, ITS KNOB BLENDS TOWARD "
       "IT.");
#endif
static const char HELP_PICK[] =
    TX("PICK: PRESETS MOVES DOWN THE LIST A CLICK AT A TIME, INTO THE NEXT GROUP; WHERE IT RESTS PLAYS (GENERATE'S "
       "STYLE: ONLY CHOSEN, SEL BUILDS). A BLACK KEY: A GROUP; A WHITE KEY: THAT NUMBER IN IT. EDIT, OR THE SAME WHITE "
       "KEY AGAIN: KEEP IT. HOME: THE OLD ONE BACK, KNOBS AND ALL; SO DOES A KNOB OR ANOTHER BUTTON, WHICH THEN DOES ITS "
       "OWN. PLAY, REC AND SEL STAY. A KNOB WITH A LONG LIST (BREAKS, TUNES, MORSE'S WORD, SCALE, THE KEY'S MOOD) OPENS "
       "ITS OWN THE SAME WAY; SEL + IT: TEN AT A TIME, NO LIST. SAVE: A FAVOURITE (AGAIN: NOT), FIRST IN FAVOURITES (A "
       "BLACK KEY), MARKED * IN ITS GROUP, ON THE FM-1 FOR EVERY SET.");
static uint32_t pick_help(const char **seg, char *kb, uint32_t cap, char *title);   /* (oss_pick.inc) 0: PICK is closed */
#ifdef RECESS
static const char *const HELP_GLO[GP_N] = {
    TX("SETTINGS: TEMPO (FOUR TAPS ON A WHITE KEY TAPS IT), CLOCK (INTERNAL OR USB), SWING. PRESETS: START FRESH; SEL LOADS "
    "IT. THE BUILD'S DATE."),
    TX("MIDI: EACH LANE'S CHANNEL (THE DRUMS', BASS AND VOX'S), CLOCK OUT, THE LINK BETWEEN FM-1S."),
    TX("LINK: TWO FM-1S TOGETHER OVER BLUETOOTH: ONE LEADS, ONE FOLLOWS; NUDGE MOVES THE FOLLOWER EARLIER OR LATER."),
    TX("THE DRUM BUS: EVERY LANE TOGETHER, BEFORE THE DELAY AND REVERB COME BACK: COMPRESS, ITS ATTACK, DRIVE, MIX."),
    TX("MIXER: EVERY LANE A STRIP: ITS METER, ITS LEVEL (OR A SEND); THE KNOBS MOVE FOUR AT ONCE: PRESETS PICKS WHAT THEY SET "
    "(LEVEL, PAN, DELAY, REVERB, CHORUS), ALGORITHM WHICH FOUR (PAST THE LAST: THE RETURNS). A WHITE KEY MUTES ITS STRIP; HELD "
    "A SECOND: SOLO, AGAIN: ALL BACK. UNDER THEM: THE RETURNS, THE MIX GOING OUT, AND WHETHER THE GUARD IS TURNING IT DOWN."),
    TX("EFFECTS: WHAT COMES BACK OF THE DELAY, THE REVERB, THE CHORUS; WASH: THE DELAY INTO THE REVERB."),
    TX("DELAY: TIME (IN STEPS), FEEDBACK, TONE, WIDTH (EACH SIDE'S ECHO CROSSING OVER)."),
    TX("REVERB: DECAY (FOREVER AT THE TOP), SIZE, TONE, MOTION."),
    TX("PUMP: THE SOURCE'S HITS (A LANE, OR A STEADY QUARTER) DUCK EVERY OTHER LANE, DEPTH DEEP, BACK OVER RELEASE; EACH LANE "
    "HOW MUCH: ENV > GROUP > PUMP."),
    TX("CHORUS: RATE, DEPTH, FEEDBACK, MIX."),
    TX("THROWS: WHERE FX + A WHITE KEY THROWS A LANE (DELAY, REVERB, BOTH)."),
    TX("THE KEY: THE ROOT AND MOOD BASS AND VOX PLAY IN (THE WHITE KEYS PLAY ITS NOTES)."),
    TX("STUTTER: HOW LONG A SLICE PERFORM'S STUTTER, REVERSE AND HALF REPEAT."),
    TX("SKIN: THE SCREEN'S COLOURS; PULSE: IT BRIGHTENS ON THE BEAT."),
    TX("CONTROLS: WHAT EVERY BUTTON, KNOB AND KEY DOES."),
};
#else
static const char *const HELP_GLO[GP_N] = {
    TX("SETTINGS: TEMPO (FOUR TAPS ON A WHITE KEY TAPS IT), CLOCK (INTERNAL OR USB), TRACKS (1-8 IN USE), SWING. PRESETS: A "
    "PLAIN SET OR THE DEMO; SEL LOADS IT. THE BUILD'S DATE."),
    TX("MIDI: EACH TRACK'S CHANNEL, CLOCK OUT (START, 24 A QUARTER, STOP), THE LINK BETWEEN FM-1S."),
    TX("LINK: TWO FM-1S TOGETHER OVER BLUETOOTH: ONE LEADS, ONE FOLLOWS ITS TEMPO AND STEPS; NUDGE MOVES THE FOLLOWER EARLIER "
    "OR LATER."),
    TX("THE KEY: A ROOT AND A MOOD (22: MAJOR, MINOR, THE MODES, PENTATONICS, BLUES, HUNGARIAN MINOR, HIRAJOSHI, PELOG...) "
    "FOR EVERY TRACK'S KEY, SCALE, HARMONY AND CHORDS. WALK MOVES IT EVERY 1-8 BARS BY DIRECTION: FIFTHS, FOURTHS, STEPS, "
    "RANDOM, RELATIVE, PARALLEL, BRIGHTER, DARKER, MEDIANTS, NEAR HOME."),
    TX("MIXER: A STRIP A TRACK (AND LANE): ITS METER, ITS LEVEL OR A SEND. THE KNOBS SET FOUR AT ONCE: PRESETS "
       "PICKS WHAT (LEVEL, PAN, DELAY, REVERB, CHORUS), ALGORITHM WHICH FOUR (PAST THE LAST: THE RETURNS). A WHITE KEY "
       "MUTES ITS STRIP; HELD A SECOND: SOLO, AGAIN: ALL BACK. BELOW: THE RETURNS, THE MIX OUT, AND WHETHER THE GUARD IS "
       "TURNING IT DOWN."),
    TX("EFFECTS: WHAT COMES BACK OF THE DELAY, THE REVERB, THE CHORUS; WASH: THE DELAY INTO THE REVERB."),
    TX("DELAY: TIME (IN STEPS), FEEDBACK, TONE, WIDTH (EACH SIDE'S ECHO CROSSING OVER)."),
    TX("REVERB: DECAY (FOREVER AT THE TOP), SIZE, TONE, MOTION."),
    TX("SHIMMER: THE REVERB'S TAIL AN OCTAVE (OR A FIFTH) UP, FED BACK INTO IT; HOW MUCH, WHICH, HOW BRIGHT."),
    TX("CHORUS: RATE, DEPTH, FEEDBACK, MIX."),
    TX("STUTTER: HOW LONG A SLICE PERFORM'S STUTTER, REVERSE AND HALF REPEAT."),
    TX("SKIN: THE SCREEN'S COLOURS (32, BY KIND; PRESETS: ALL OF THEM AS A LIST, EACH TRIED ON THE SCREEN); PULSE: IT BRIGHTENS ON THE BEAT, HARDER ON THE BAR."),
    TX("CONTROLS: WHAT EVERY BUTTON, KNOB AND KEY DOES."),
};
#endif
static const char HELP_TAIL[] = TX("SEL HELD: WHAT IT DOES WITH EACH BUTTON, ON THIS SCREEN. SEL + GLO: THIS HELP.");

/* the knobs of a module, by name: "KNOBS: PATTERN (AMEN .. FUNK), VELOCITY 1-127, ..." */
static void help_knobs(const mod_info_t *mi, char *b, uint32_t cap)
{
    uint32_t i;
    char *p = cat(b, "ITS KNOBS: ");
    for (i = 0; i < mi->np && (uint32_t)(p - b) + 40u < cap; i++) {
        const knob_info_t *k = &mi->p[i];
        p = cat(p, k->name);
        if (KI_FMT(k) == F_LIST && k->list) p = cat(cat(cat(cat(cat(p, " ("), k->list[0]), " .. "), k->list[KI_HI(k) - k->lo]), ")");
        else if (KI_FMT(k) == F_NUM || KI_FMT(k) == F_SIGNED || KI_FMT(k) == F_PCT) {
            const char *u = KI_FMT(k) == F_PCT ? "%" : "";
            if (k->lo < 0) p = cat(num(cat(cat(num(cat(p, " -"), (uint32_t)-k->lo, 0), u), " TO +"), (uint32_t)KI_HI(k), 0), u);
            else p = cat(num(cat(num(cat(p, " "), (uint32_t)k->lo, 0), "-"), (uint32_t)KI_HI(k), 0), u);
        }
        p = cat(p, i + 1u < mi->np ? ", " : ".");
    }
}

static void help_name(char *t, const char *s)           /* " > LINK": a page's text up to its colon */
{
    char nm[24];
    txr_t r = tx_of(s);
    uint32_t k = 0;
    char c;
    while ((c = tx_get(&r)) != 0 && c != ':' && k < 20u) nm[k++] = c;
    if (c != ':' || (k == 4u && nm[0] == 'H')) return;  /* (HOME's own page: no more) */
    nm[k] = 0;
    cat(cat(t, " > "), nm);
}

static uint32_t help_text(const char **seg, char *kb, uint32_t cap, char *title)   /* this screen's: up to 4 paragraphs */
{
    uint32_t n = 0;
    kb[0] = 0;
    if ((n = pick_help(seg, kb, cap, title)) != 0u) return n;   /* (PICK open: the highlighted one, in full) */
    switch (sec) {
    case S_HOME: help_name(cat(title, "HOME"), HELP_HOME[page % HP_N]); seg[n++] = HELP_HOME[page % HP_N]; break;
    case S_SEQ:
        cat(title, "SEQ");
        seg[n++] = on_kit() ? HELP_KIT[page % KP_N] : HELP_SEQ[page % SP_N];
        break;
    case S_CHAIN: cat(title, "EDIT > CHAIN"); seg[n++] = HELP_CHAIN; break;
    case S_EDIT: case S_FX: {
        uint32_t kind, idx;
        const slot_t *s;
        if (keystage()) { cat(title, "FX > KEY"); seg[n++] = HELP_KEY; break; }
        chosen(&kind, &idx);
        s = slot_of(ed(), kind, idx);
        if (!s->type) { cat(title, sec == S_FX ? "FX" : "EDIT"); seg[n++] = TX("AN EMPTY SLOT: PRESETS OPENS THE LIST OF MODULES."); }
        else {
            const mod_info_t *mi = slot_info(kind, s->type);
            cat(cat(title, sec == S_FX ? "FX > " : "EDIT > "), mi->name);
            seg[n++] = mi->about;
            if (mi->np) { help_knobs(mi, kb, cap); seg[n++] = kb; }
        }
        seg[n++] = kind == KIND_RH ? HELP_MOD_RH : kind == KIND_PI ? HELP_MOD_PI : HELP_MOD_FX;
#ifndef RECESS
        if (s->type) seg[n++] = TX("SAVE HELD: THIS MODULE, KNOBS AND ALL, INTO ONE OF YOUR 16 MODULE SLOTS; THEY COME BACK AS YOURS, LAST IN THE LIST.");
#endif
        break;
    }
    case S_LFO:
        if (page == 0u) { cat(title, "LFO > ROSTER"); seg[n++] = HELP_ROSTER; }
        else {
            const mod_info_t *mi = &MOD_INFO[mods[mod_sel % NMOD].type < M_NTYPES ? mods[mod_sel % NMOD].type : 0];
            cat(cat(title, "LFO > "), mi->name);
            if (mods[mod_sel % NMOD].type) { seg[n++] = mi->about; if (mi->np) { help_knobs(mi, kb, cap); seg[n++] = kb; } }
            seg[n++] = HELP_MODTOR;
        }
        break;
    case S_ENV: {
        uint32_t np2;
        const spage_t *pg = env_page(&np2);
        cat(cat(title, "ENV > "), pg->name);
        if (pg->about) seg[n++] = pg->about;
        seg[n++] = HELP_ENV;
        break;
    }
    default: help_name(cat(title, "GLO"), HELP_GLO[page % GP_N]); seg[n++] = HELP_GLO[page % GP_N]; break;
    }
    seg[n++] = HELP_TAIL;
    return n;
}

/* wrapped lines of the paragraphs; draw: the ones from help_at on. Returns how many in all */
static uint32_t help_lines(const char *const *seg, uint32_t n, int draw)
{
    uint32_t i, line = 0;
    for (i = 0; i < n; i++) {
        txr_t r = tx_of(seg[i]);
        while (tx_peek(r)) {
            char ln[HELP_W + 1u];
            r = tx_line(r, ln, HELP_W);
            if (draw && line >= help_at && line < help_at + HELP_ROWS) say(6, 16 + (int32_t)(line - help_at) * 10, ln, C0);
            line++;
        }
        line++;                                         /* (a gap between paragraphs) */
    }
    return line ? line - 1u : 0u;
}

static void paint_help(void)
{
    const char *seg[6];
    char kb[400], title[40], b[48];
    uint32_t n, total;
    title[0] = 0;
    n = help_text(seg, kb, sizeof kb, title);
    total = help_lines(seg, n, 0);
    if (help_at + HELP_ROWS > total) help_at = (uint16_t)(total > HELP_ROWS ? total - HELP_ROWS : 0u);
    box(0, 0, 240, 240, C3);
    box(0, 0, 240, 12, C0);
    cat(cat(b, "HELP: "), title);
    say(4, 3, b, C3);
    help_lines(seg, n, 1);
    box(0, 228, 240, 12, C0);
    if (total > HELP_ROWS)                              /* "PRESETS: 1-20 OF 23. A BUTTON CLOSES" */
        cat(num(cat(num(cat(num(cat(b, "PRESETS: "), help_at + 1u, 0), "-"),
                        help_at + HELP_ROWS < total ? help_at + HELP_ROWS : total, 0), " OF "), total, 0), ". A BUTTON CLOSES");
    else cat(b, "A BUTTON CLOSES IT");
    say(4, 231, b, C3);
}

static int help_event(uint32_t kind, uint32_t id, int32_t arg)   /* (before anything else) 1: HELP took it */
{
    if (kind == HB_EV_BTN_UP && help_eat && id + 1u == help_eat) { help_eat = 0; return 1; }
    if (!help_on) {
        if (kind == HB_EV_BTN_DOWN && id == HB_BTN_GLO && sel_held) {
            help_on = 1u; help_at = 0; help_eat = (uint8_t)(id + 1u); sel_used = 1u; dirty = 1u;
            return 1;
        }
        return 0;
    }
    if (kind == HB_EV_ENC && id == HB_ENC_PRESETS) {
        int32_t a = (int32_t)help_at + arg;
        help_at = (uint16_t)(a < 0 ? 0 : a > 400 ? 400 : a);
        dirty = 1u;
        return 1;
    }
    if (kind == HB_EV_ENC || kind == HB_EV_BTN_DOWN) {   /* (another knob or a button: closed, nothing else) */
        help_on = 0; dirty = 1u;
        if (kind == HB_EV_BTN_DOWN && id == HB_BTN_SEL) return 0;   /* (SEL: held as ever) */
        if (kind == HB_EV_BTN_DOWN) help_eat = (uint8_t)(id + 1u);   /* (its release too: FX, LFO act on it) */
        return 1;
    }
    return 0;
}
