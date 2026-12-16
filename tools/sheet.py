"""Contact sheet of frame dumps: python sheet.py DIR -> DIR/sheet.png"""
import glob
import sys
from PIL import Image

ims = [Image.open(p).convert("RGB") for p in sorted(glob.glob(sys.argv[1] + "/*.bmp"))]
sheet = Image.new("RGB", (1280, 480 * ((len(ims) + 1) // 2)))
for k, im in enumerate(ims):
    print(k, im.size, im.getextrema())
    sheet.paste(im.resize((640, 480)), (640 * (k % 2), 480 * (k // 2)))
sheet.save(sys.argv[1] + "/sheet.png")
