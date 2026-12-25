import re, subprocess, sys
x = open('u.xml', encoding='utf8').read()
m = None
for t in re.findall(r'<node[^>]*>', x):
    if f'text="{sys.argv[1]}"' in t or f'content-desc="{sys.argv[1]}"' in t: m = re.search(r'bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', t)
if not m: print('non trovato', sys.argv[1]); sys.exit(1)
a = list(map(int, m.groups()))
sys.exit(subprocess.call(['adb', 'shell', 'input', 'tap', str((a[0] + a[2]) // 2), str((a[1] + a[3]) // 2)]))
