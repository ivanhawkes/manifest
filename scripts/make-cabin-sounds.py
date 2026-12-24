# Writes the sounds of a ship's cabin, with Python alone:
#
#   python3 scripts/make-cabin-sounds.py
#
# A button's two clicks (mods/manifest/animations/cabin-button.clip.yaml): the contact closing at the bottom of its
# travel, a dull one, and its spring letting go, lighter and higher; and the snap of the lamps' switch
# (cabin-switch.clip.yaml), between the two and longer. Each is a few decaying tones over a burst of noise.
# The same script makes the same files.
import math
import os
import random
import struct
import wave

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mods', 'manifest', 'audio')
RATE = 48000
FULL = 32767
PEAK = 0.7
ATTACK = 0.0004  # seconds, short enough for a click and long enough for no spike

# name: seconds, the noise's level and seconds of decay, and (hertz, level, seconds of decay) of each tone.
CLICKS = {
    'cabin-button-down': (0.16, 0.55, 0.0035, ((185, 0.9, 0.022), (940, 0.45, 0.009), (2350, 0.35, 0.005))),
    'cabin-button-up': (0.10, 0.40, 0.0025, ((420, 0.35, 0.010), (1750, 0.40, 0.006), (3900, 0.30, 0.0035))),
    'cabin-switch': (0.20, 0.60, 0.0040, ((260, 0.8, 0.028), (1240, 0.55, 0.012), (3100, 0.40, 0.006))),
}

os.makedirs(OUT, exist_ok=True)
for name, (seconds, hiss, hiss_decay, tones) in CLICKS.items():
	rng = random.Random(name)
	samples = []
	last = 0.0
	for k in range(int(seconds * RATE)):
		t = k / RATE
		last = 0.5 * last + 0.5 * rng.uniform(-1, 1)  # a little of its top taken off
		value = hiss * last * math.exp(-t / hiss_decay)
		value += sum(level * math.sin(2 * math.pi * hertz * t) * math.exp(-t / decay) for hertz, level, decay in tones)
		samples.append(value * min(1.0, t / ATTACK))
	loudest = max(abs(s) for s in samples)
	with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as f:
		f.setnchannels(1)
		f.setsampwidth(2)
		f.setframerate(RATE)
		f.writeframes(b''.join(struct.pack('<h', round(s / loudest * PEAK * FULL)) for s in samples))
