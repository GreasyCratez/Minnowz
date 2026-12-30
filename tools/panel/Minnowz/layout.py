"""Minnowz in the Q-Link panel layout: weathered mid-blue metal, near-black print and strip, six mode tabs, black knobs,
the shoal as its live picture. Parameters are named as in build/params.json."""
INK, BLUE, PALE = (8, 12, 18), (108, 196, 238), (232, 242, 248)
THEME = dict(ink=INK, soft=(20, 30, 40), line=(22, 34, 46), field=(168, 186, 196, 46), tabtext=(214, 232, 242),
             colours={"arc": BLUE, "deep": (34, 62, 80)}, badge=["arc", "deep"], wordmark=("italic", 48, 6), strip=(6, 8, 11),
             pale=PALE, dim=(176, 200, 212), warm=(224, 240, 250), read={}, focus=BLUE, pointer=BLUE, back="ff3f7894")
MATERIALS = dict(panel=(112, 166, 192), knob=(20, 23, 29), cap=(30, 34, 41), collar=(112, 120, 128), rim=(12, 16, 22),
                 wood=((8, 11, 16), (14, 19, 26), (26, 34, 44)), glass=(0.004, 0.008, 0.014))
BIPOLAR = {"Filter", "Pitch"}
MENU = {"Mode"}


def key_colours(k, on):
    if k.get("tab"):
        return ((164, 208, 228), INK) if on else ((112, 165, 190), INK)
    return (BLUE, INK) if on else ((26, 31, 39), PALE)


SHOAL = (54, 156, 314, 496)
TABS = ("SHOAL", "GLINT", "TIDE", "WAKE", "EDDY", "SPLASH")
keys = {"Mode %d" % n: dict(pid="Mode", of=(n, 6), box=(44 + 200 * n, 66, 236 + 200 * n, 114), text=t, size=27, kind="italic", tab=True)
        for n, t in enumerate(TABS)}
keys.update({"Dir %d" % n: dict(pid="Direction", of=(n, 4), box=(54 + 66 * n, 544, 116 + 66 * n, 606), text="", icon=n, tab=True)
             for n in range(4)})

PAGES = [
    dict(id="MAIN", key=0, tab=0, sub="a looper that shoals your notes", x=332, w=220, top=122, row0=152, pitch=116, cell_h=112, cols=[
        ("LOOPS", None, [("Voices", "VOICES"), ("Length", "LENGTH"), ("Stagger", "STAGGER"), ("Decay", "DECAY")]),
        ("TEXTURE", None, [("Mode", "MODE"), ("Direction", "PLAYBACK", dict(size=22)), ("Octaves", "OCTAVE"), ("Glide", "GLIDE")]),
        ("MEMORY", None, [("Refresh", "REFRESH"), ("Reverb", "REVERB"), ("Sync", "SYNC", dict(key=dict(size=28))),
                          ("Freeze", "FREEZE", dict(key=dict(size=28)))]),
        ("OUTPUT", None, [("Width", "WIDTH"), ("Clarity", "CLARITY"), ("Mix", "MIX"), ("Level", "OUTPUT")])],
        frames=[((44, 122, 324, 620), "THE SHOAL", None)], glasses=[SHOAL], keys=keys, notes=[(56, 522, ["*PLAYBACK"])]),
    dict(id="LISTEN", key=1, tab=0, sub="what the looper hears", cols=[
        ("EARS", None, [("Sense", "SENS"), ("Depth", "DEPTH"), ("Target", "TARGET"), ("Invert", "INVERT", dict(key=dict(size=28)))]),
        ("PLAY", None, [("Freeze", "FREEZE", dict(key=dict(size=28))), ("Sync", "SYNC", dict(key=dict(size=28))),
                        ("On", "EFFECT ON", dict(key=dict(size=28))), ("Loose", "SPREAD")])],
        frames=[((652, 64, 1236, 620), "HOW IT HEARS", None)],
        notes=[(680, 124, ["*HOW HARD YOU PLAY", "SENS sets what counts as an attack.", "DEPTH and TARGET move one thing", "with your playing. INVERT turns it round.", "",
                           "*HOLD IT", "FREEZE keeps the memory and makes", "loops from the last 4 s.", "",
                           "*IN TIME", "SYNC turns Length and Stagger into", "note values of the MPC tempo."])]),
    dict(id="TONE", key=2, tab=0, sub="colour and movement", cols=[
        ("TONE", None, [("Filter", "FILTER"), ("Rate", "RATE"), ("Pitch", "PITCH"), ("Level", "OUTPUT")]),
        ("MOVEMENT", None, [("Wobble", "WOBBLE"), ("Tremolo", "TREMOLO"), ("Width", "WIDTH")])],
        frames=[((652, 64, 1236, 620), "WHAT THEY DO", None)],
        notes=[(680, 124, ["*COLOUR OF THE LOOPS", "FILTER: left takes the highs,", "right takes the lows.", "RATE changes pitch and length.", "",
                           "*KEEP IT MOVING", "WOBBLE and TREMOLO sway the loops.", "WIDTH spreads them."])]),
]
