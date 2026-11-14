"""Summarize unique draw/texture combinations in an existing text capture."""
import re
import sys
from pathlib import Path

seen = set()
current = None
pass_index = -1
def emit():
    if not current:
        return
    key = (current['vs'], current['ps'], current['indices'], tuple(current['textures']))
    if key in seen:
        return
    seen.add(key)
    print(f"pass={current['pass']} idx={current['indices']} vs={current['vs']} ps={current['ps']} "
          + ' | '.join(current['textures']))

for line in Path(sys.argv[1]).read_text().splitlines():
    match = re.match(r'#(\d+) PASS', line)
    if match:
        emit()
        current = None
        pass_index = int(match[1])
    match = re.match(r'  DRAW \d+ vs (\w+) ps (\w+) indices (\d+)', line)
    if match:
        emit()
        current = dict(vs=match[1], ps=match[2], indices=int(match[3]),
                       textures=[], **{'pass': pass_index})
    elif current and line.startswith('    texture '):
        current['textures'].append(line.strip())
emit()
