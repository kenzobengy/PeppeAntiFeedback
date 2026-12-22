# crea Resources/icona.icns con tutte le misure (16-1024) partendo da icona.png
import io, struct, os
from PIL import Image
base = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Resources')
im = Image.open(os.path.join(base, 'icona.png')).convert('RGBA')
out = b''
for kind, size in ((b'icp4', 16), (b'icp5', 32), (b'icp6', 64), (b'ic07', 128), (b'ic08', 256), (b'ic09', 512), (b'ic10', 1024),
                   (b'ic11', 32), (b'ic12', 64), (b'ic13', 256), (b'ic14', 512)):
    b = io.BytesIO()
    im.resize((size, size), Image.LANCZOS).save(b, 'PNG')
    d = b.getvalue()
    out += kind + struct.pack('>I', len(d) + 8) + d
open(os.path.join(base, 'icona.icns'), 'wb').write(b'icns' + struct.pack('>I', len(out) + 8) + out)
