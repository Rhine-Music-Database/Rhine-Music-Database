"""Generate an original short, quiet arpeggio only for offline builds."""
import math
import struct
import sys
import wave

with wave.open(sys.argv[1], "wb") as output:
    output.setparams((1, 2, 16000, 0, "NONE", ""))
    for frequency in (330, 392, 494, 659, 494, 392, 330, 294):
        output.writeframes(b"".join(struct.pack("<h", round(3500 * math.sin(math.tau * frequency * i / 16000)
            * math.sin(math.pi * i / 4000) ** 2)) for i in range(4000)))
