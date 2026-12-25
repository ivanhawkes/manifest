# Writes what a pilot hears of their own ship (docs/client.md, "The ship's sounds"), from synthesis alone:
#
#   python3 scripts/make-ship-sounds.py
#
# It needs numpy, which the devenv shell has. The same script makes the same files. The cabin's buttons are
# make-cabin-sounds.py's.
#
# A loop is made as its spectrum, of whole turns in its length, so it has no seam, no DC and nothing under FLOOR. What
# comes through the hull is dulled by the client (ShipSounds.cpp), not here.
import os
import wave
import zlib

import numpy as np

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mods', 'manifest', 'audio')
RATE = 48000
FULL = 32767
PEAK = 0.9
FLOOR = 20.0  # hertz: under it a subwoofer moves and nothing is heard
HUSHED = 0.002  # the most of a sound's power that may be under FLOOR
ATTACK = 0.0008  # seconds: a blow's edge, short enough to be one and long enough for no spike


def rng(name):
	return np.random.Generator(np.random.PCG64(zlib.crc32(name.encode())))


def rise(f, low, high):
	"""0 up to low, 1 from high, a half cosine between."""
	return 0.5 - 0.5 * np.cos(np.pi * np.clip((f - low) / (high - low), 0, 1))


def band(f, low, full, last, high):
	return rise(f, low, full) * (1 - rise(f, last, high))


def rings(f, modes):
	"""What a hull rings at: hertz, level and width in hertz of each."""
	return sum(level / (1 + ((f - hertz) / width) ** 2) for hertz, level, width in modes)


def loop(name, seconds, shape):
	"""Noise of that spectrum, its mean power 1, that goes round without a seam."""
	count = round(seconds * RATE)
	f = np.fft.rfftfreq(count, 1 / RATE)
	turned = np.exp(2j * np.pi * rng(name).random(len(f)))
	made = np.fft.irfft(shape(f) * turned, count)
	return made / np.sqrt(np.mean(made**2))


def blow(name, seconds, modes, hiss, hiss_decay, at=0.0):
	"""Something struck, at a time in seconds: hertz, level and seconds of decay of each tone, over a burst of noise."""
	t = np.arange(round(seconds * RATE)) / RATE - at
	made = sum(level * np.sin(2 * np.pi * hertz * t) * np.exp(-np.maximum(t, 0) / decay) for hertz, level, decay in modes)
	made += hiss * rng(name).uniform(-1, 1, len(t)) * np.exp(-np.maximum(t, 0) / hiss_decay)
	return made * np.clip(t / ATTACK, 0, 1)


def once(samples, corner=26.0):
	"""A sound that ends: what is under the corner, in hertz, cut by a fourth-order high-pass that rings on and not
	ahead, so the blow keeps its edge; and quiet by its last sample."""
	count = len(samples)
	s = 1j * np.fft.rfftfreq(2 * count, 1 / RATE) / corner
	passed = s**4 / ((s**2 + 0.7654 * s + 1) * (s**2 + 1.8478 * s + 1))  # Butterworth's
	made = np.fft.irfft(np.fft.rfft(samples, 2 * count) * passed, 2 * count)[:count]
	t = np.arange(count) / RATE
	return made * (1 - rise(t, 0.7 * t[-1], t[-1]))


def write(name, samples):
	spectrum = np.abs(np.fft.rfft(samples)) ** 2
	low = spectrum[np.fft.rfftfreq(len(samples), 1 / RATE) < FLOOR].sum() / spectrum.sum()
	assert low < HUSHED, f'{name}: {low:.4f} of its power is under {FLOOR} Hz'
	step = np.abs(np.diff(samples)).max()
	assert abs(samples[0] - samples[-1]) <= step, f'{name}: a step of {abs(samples[0] - samples[-1])} at its seam'
	whole = np.round(samples / np.abs(samples).max() * PEAK * FULL).astype('<i2')
	with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as f:
		f.setnchannels(1)
		f.setsampwidth(2)
		f.setframerate(RATE)
		f.writeframes(whole.tobytes())


# The drive. Its two layers' lengths have no short common multiple, so together they do not come round for minutes.
write('hull-drive-deep', loop('deep', 17, lambda f: band(f, 21, 26, 30, 40)))
HULL = ((47, 1.0, 5), (71, 0.7, 7), (113, 0.45, 9), (171, 0.3, 12), (233, 0.2, 15), (347, 0.12, 25))
write(
	'hull-drive-rumble',
	loop('rumble', 13, lambda f: band(f, 32, 42, 300, 1200) * (0.35 * (60 / np.maximum(f, 1)) ** 1.1 + rings(f, HULL))),
)

# A hard burn over it: the deep end pushed, and a roughness that swells some ten times a second.
swell = loop('swell', 11, lambda f: band(f, 3, 6, 11, 16))
rough = loop('rough', 11, lambda f: band(f, 70, 100, 260, 900) * (150 / np.maximum(f, 1)) ** 0.8)
heavy = loop('heavy', 11, lambda f: band(f, 22, 28, 48, 75))
write('hull-burn', heavy + 0.45 * rough * (1 + 0.35 * swell))

# A thruster's gas in its pipe and past the hull, and the valve that opens it.
write(
	'hull-thrusters',
	loop('hiss', 7, lambda f: band(f, 250, 700, 2500, 8000) * (700 / np.maximum(f, 1)) ** 0.4 + 1.5 * band(f, 90, 120, 160, 240)),
)
write(
	'hull-thruster-valve',
	once(blow('valve', 0.35, ((74, 1.0, 0.05), (121, 0.6, 0.035), (310, 0.25, 0.015)), 0.25, 0.012), 50),
)

# Four jaws home on the hull, not quite together, and the latch behind them; and let go, with the pressure's sigh.
JAW = ((58, 1.0, 0.16), (97, 0.8, 0.12), (163, 0.5, 0.09), (281, 0.35, 0.06), (447, 0.2, 0.04), (733, 0.12, 0.025))
LATCH = ((210, 0.4, 0.04), (640, 0.3, 0.02), (1130, 0.2, 0.012))
jaws = sum(level * blow(f'jaw {at}', 1.3, JAW, 0.3, 0.008, at) for at, level in ((0, 1), (0.034, 0.7), (0.081, 0.85), (0.112, 0.6)))
write('hull-clamps-close', once(jaws + blow('latch', 1.3, LATCH, 0.2, 0.006, 0.42)))
sigh = blow('sigh', 1.1, (), 1.0, 0.22, 0.05)
f = np.fft.rfftfreq(len(sigh), 1 / RATE)
sigh = np.fft.irfft(np.fft.rfft(sigh) * band(f, 200, 500, 1200, 4000), len(sigh))
write('hull-clamps-open', once(blow('unlatch', 1.1, LATCH, 0.2, 0.006) + 0.6 * blow('jaws off', 1.1, JAW, 0.2, 0.008, 0.06) + 1.2 * sigh))

# The hull met by something: a pad's deck, a pier, another ship.
write(
	'hull-knock',
	once(
		blow(
			'knock',
			1.6,
			((33, 1.0, 0.30), (52, 0.9, 0.24), (83, 0.6, 0.18), (137, 0.4, 0.12), (211, 0.25, 0.08), (346, 0.15, 0.05)),
			0.5,
			0.012,
		)
	),
)

# The landing gear: its jacks' motors as they run, with the wash of the fluid they push; and a leg home against its stop,
# with the lock behind it.
JACKS = ((92, 1.0, 3), (184, 0.7, 4), (276, 0.35, 6), (552, 0.2, 9), (828, 0.08, 14))
write('hull-gear', loop('jacks', 5, lambda f: 0.1 * band(f, 60, 140, 900, 2600) * (300 / np.maximum(f, 1)) ** 0.5 + rings(f, JACKS)))
STOP = ((44, 1.0, 0.18), (76, 0.8, 0.12), (131, 0.5, 0.08), (305, 0.2, 0.04))
write('hull-gear-home', once(blow('stop', 1.0, STOP, 0.3, 0.008) + 0.5 * blow('lock', 1.0, LATCH, 0.2, 0.006, 0.13)))

# The cabin's air: its fans' note, well over the drive's, and what they move.
FANS = ((118, 14, 0.06), (236, 9, 0.06), (354, 4, 0.08))
write(
	'cabin-hum',
	loop('hum', 19, lambda f: band(f, 100, 112, 900, 3500) * ((250 / np.maximum(f, 1)) ** 0.9 + rings(f, FANS))),
)

# A warning: two notes, the second higher.
NOTES = ((0.0, 587.3), (0.17, 784.0))
write(
	'cabin-warning',
	once(sum(blow('note', 0.8, ((hertz, 1.0, 0.14), (2 * hertz, 0.25, 0.09), (3 * hertz, 0.08, 0.05)), 0, 1, at) for at, hertz in NOTES)),
)
