"""What the shared make_skin.py needs to know about Synthz."""
NAME = "Synthz"
PARAMS = ["Level", "Dry", "Synth", "Ctrl 1", "Ctrl 2", "Voice", "Engage", "Tone", "Reso", "Drive", "Attack", "Chorus", "Space", "Spread",
          "Slip", "Bleed", "Drift", "Clock", "Hum", "Cross", "Rails", "Bend"]
SELECT, TWO_MODELS = "Voice", False
VOICES = ["Fat Poly", "Fifths", "Vibe Synth", "Glide Lead", "Mini Sweep", "Fuzz Solo", "Moon Bass", "Strings", "Six Voice"]
KEY_TEXT = [[v.upper() for v in VOICES]]
CHOICES = {"Voice": VOICES, "Rails": ["Stock", "Sag", "Hot"], "Engage": ["Bypassed", "Engaged"], "Bend": ["Off", "On"]}
BOOLS = ["Engage", "Bend"]
TITLES = ["PEDAL", "VOICE", "OURS: TONE", "OURS: AIR"]
NAMES = {"Dry": "DRY VOL", "Synth": "SYNTH VOL", "Voice": "VOICE", "Level": "LEVEL", "Tone": "TONE", "Reso": "RESO", "Drive": "DRIVE",
         "Attack": "ATTACK", "Chorus": "CHORUS", "Space": "SPACE", "Spread": "SPREAD"}
CAPTIONS = {"Ctrl 1": ["1: TONE", "1: SWEEP", "1: FILTER", "1: LEAD VOL", "1: SWEEP", "1: TONE", "1: SWEEP", "1: TONE", "1: TONE"],
            "Ctrl 2": ["2: OCTAVE", "2: INTERVAL", "2: VIBRATO", "2: GLIDE", "2: OCTAVE", "2: OCTAVE", "2: OCTAVE", "2: ATTACK", "2: ENSEMBLE"]}
CAPTIONS = {k: ["CTRL " + t for t in v] for k, v in CAPTIONS.items()}
LAYOUT = [["Dry", "Synth", "Ctrl 1", "Ctrl 2"], ["Voice"], ["Level", "Tone", "Reso", "Drive"], ["Attack", "Chorus", "Space", "Spread"]]
QCOLS = [LAYOUT[0], ["Voice", "Engage"], LAYOUT[2], LAYOUT[3]]
PROGRAM_COLS = [LAYOUT[0], ["Voice", "Tone", "Reso", "Drive"], ["Level", "Attack", "Chorus", "Space"]]
DECK_HI, DECK_LO = (52, 34, 86), (22, 13, 42)
LINE, TEXT, SOFT, ACCENT = (226, 62, 56), (246, 243, 250), (190, 172, 214), (244, 62, 44)
LED_GLOW, LED_CORE, LED_HOT = (255, 60, 30), (250, 44, 20), (255, 196, 150)
DECK_KNOB = "black"
DEMO = {"Dry": 25, "Synth": 85, "Ctrl 1": 50, "Ctrl 2": 50, "Voice": 0, "Engage": 1, "Tone": 50, "Reso": 30, "Drive": 10, "Attack": 0,
        "Chorus": 0, "Space": 12, "Spread": 60}
DEMO_TEXT = {"Level": "+0.0 dB", "Dry": "25 %", "Synth": "85 %", "Ctrl 1": "50 %", "Ctrl 2": "Unison", "Voice": "Fat Poly", "Engage": "Engaged",
             "Tone": "Flat", "Reso": "30 %", "Drive": "10 %", "Attack": "3 ms", "Chorus": "Off", "Space": "12 %", "Spread": "60 %"}
