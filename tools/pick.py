"""Contact sheet of chosen dumps at 640x480: pick.py DIR OUT.png N [N ...]"""
import sys, glob
from PIL import Image
files = sorted(glob.glob(sys.argv[1] + '/*.bmp'))
pics = [Image.open(files[int(n)]).convert('RGB').resize((640, 480)) for n in sys.argv[3:]]
sheet = Image.new('RGB', (1280, 480 * ((len(pics) + 1) // 2)))
for i, p in enumerate(pics):
    sheet.paste(p, (i % 2 * 640, i // 2 * 480))
sheet.save(sys.argv[2])
