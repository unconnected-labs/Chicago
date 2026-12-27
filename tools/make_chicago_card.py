"""makes our splash cards out of the "MADE WITH" one, draws CHICAGO under it
and does the fmod credit in the same style

usage: make_chicago_card.py <splash2.png> <out.png> <fmod_out.png>
"""
import sys

from PIL import Image, ImageDraw

SCALE = 1  # the original is drawn at 960x540 with hard edges
# strokes per letter in a 12x22 box, deliberately a little uneven
LETTERS = {
    "C": [[(11, 3), (8, 1), (4, 2), (1, 7), (0, 13), (2, 19), (6, 21), (11, 18)]],
    "H": [[(1, 1), (0, 21)], [(11, 0), (10, 21)], [(1, 11), (10, 10)]],
    "I": [[(6, 1), (5, 21)]],
    "A": [[(0, 21), (5, 1), (7, 1), (11, 21)], [(2, 14), (9, 13)]],
    "G": [[(11, 3), (8, 1), (4, 2), (1, 7), (0, 13), (2, 19), (6, 21), (10, 18), (11, 12), (6, 12)]],
    "O": [[(6, 1), (2, 4), (0, 11), (2, 19), (6, 21), (10, 18), (11, 10), (9, 3), (6, 1)]],
    "B": [[(1, 1), (0, 21)], [(1, 1), (8, 2), (10, 6), (7, 10), (1, 11)], [(1, 11), (9, 12), (11, 16), (8, 20), (0, 21)]],
    "D": [[(1, 1), (0, 21)], [(1, 1), (7, 2), (11, 8), (10, 15), (6, 20), (0, 21)]],
    "E": [[(10, 1), (1, 2), (0, 21), (10, 20)], [(1, 11), (8, 10)]],
    "F": [[(11, 1), (1, 2), (0, 21)], [(1, 11), (8, 10)]],
    "L": [[(1, 0), (0, 20), (10, 21)]],
    "M": [[(0, 21), (1, 1), (6, 11), (11, 2), (11, 21)]],
    "N": [[(0, 21), (1, 1), (10, 20), (11, 0)]],
    "P": [[(1, 1), (0, 21)], [(1, 1), (8, 2), (11, 6), (8, 11), (1, 12)]],
    "R": [[(1, 1), (0, 21)], [(1, 1), (8, 2), (11, 6), (8, 11), (1, 12)], [(4, 12), (11, 21)]],
    "S": [[(10, 3), (7, 1), (2, 3), (2, 8), (9, 13), (10, 18), (6, 21), (0, 19)]],
    "T": [[(0, 2), (11, 1)], [(6, 2), (5, 21)]],
    "U": [[(1, 1), (0, 14), (3, 20), (8, 20), (11, 14), (10, 0)]],
    "Y": [[(0, 1), (6, 11), (11, 0)], [(6, 11), (5, 21)]],
    ".": [[(1, 20), (2, 21)]],
}
WIDTHS = {"I": 6, ".": 3, " ": 6}

card = Image.open(sys.argv[1]).convert("RGBA")
top = 261  # "MADE WITH" ends above this row, "GODOT" starts below it
colour = max(card.getcolors(card.width * card.height), key=lambda c: c[0] if c[1][3] == 255 else 0)[1]
card.paste((colour[0], colour[1], colour[2], 0), (0, top, card.width, card.height))

def write(draw, word, y, scale=1.0, gap=3, pen=3):
    """A line centred under "MADE WITH", letters bobbing a pixel either way."""
    width = sum(WIDTHS.get(ch, 12) * scale for ch in word) + gap * (len(word) - 1)
    x = 481 - width / 2
    for n, ch in enumerate(word):
        bob = (1, 0, 1, 0, -1, 0, 0)[n % 7]
        for stroke in LETTERS.get(ch, []):
            draw.line([(round(x + px * scale), round(y + bob + py * scale)) for px, py in stroke],
                      fill=colour, width=pen, joint="curve")
        x += WIDTHS.get(ch, 12) * scale + gap


write(ImageDraw.Draw(card), "CHICAGO", 265)
card.save(sys.argv[2])

# Clause 3 of FMOD's licence: a credit naming FMOD and Firelight Technologies.
fmod = Image.new("RGBA", card.size, (colour[0], colour[1], colour[2], 0))
draw = ImageDraw.Draw(fmod)
write(draw, "SOUND BY", 243, 0.6, 2, 2)
write(draw, "FMOD", 262, 1.2, 5, 3)
write(draw, "FIRELIGHT TECHNOLOGIES PTY LTD.", 296, 0.65, 3, 2)
fmod.save(sys.argv[3])
