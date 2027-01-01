"""Synthz face geometry, shared by face_paint.py, render_pedal.py and make_skin.py (u right, v down, in face units)."""
FW, FH = 492, 616
PED_W = 4.0
PED_L = PED_W * FH / FW
PED_H = 1.45
UNIT = PED_W / FW


def model_xy(u, v):
    return (u - FW / 2.0) * UNIT, (FH / 2.0 - v) * UNIT


ENAMEL = (236, 236, 232)
PALE = (238, 238, 233)
LED_COL = (190, 40, 20)
FACES = [("face.png", "pedal.png")]
KNOBS = {"Dry": (69, 98, 41, 0.46, "black"), "Synth": (187, 98, 41, 0.46, "black"), "Ctrl 1": (305, 98, 41, 0.46, "black"),
         "Ctrl 2": (423, 98, 41, 0.46, "black"), "Voice": (364, 262, 40, 0.48, "pale")}
NUM_R, SWEEP = 60.0, 240.0
LED, LED_R = (255.0, 262.0), 11.0
STOMPS = {"Engage": (226.0, 478.0)}
LIST_U, LIST_V, LIST_PITCH, LIST_W = 306.0, 342.0, 21.6, 142.0
PIPS = [(LIST_U + LIST_W - 7.0, LIST_V + k * LIST_PITCH + 9.5) for k in range(9)]
JACKS_LEFT, JACKS_RIGHT = (300.0, 440.0), (420.0,)
