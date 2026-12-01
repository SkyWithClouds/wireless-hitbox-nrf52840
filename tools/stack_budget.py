"""Check GCC static frames and direct-call chains in a linked Cortex-M image."""
from collections import defaultdict
from functools import lru_cache
from pathlib import Path
import re
import subprocess
import sys

elf, objects, limit = Path(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3])
subprocess.run(["arm-none-eabi-size", str(elf)], check=True)
su = list(objects.rglob("*.su"))
if not su:
    sys.exit(f"No -fstack-usage output under {objects}")
frames = {}
unbounded = set()
for file in su:
    for line in file.read_text().splitlines():
        m = re.search(r":\d+:\d+:([^\t]+)\t(\d+)\t(.+)$", line)
        if m:
            name, size, kind = m.groups()
            frames[name] = max(frames.get(name, 0), int(size))
            if "dynamic" in kind and "bounded" not in kind:
                unbounded.add(name)

asm = subprocess.check_output(["arm-none-eabi-objdump", "-d", str(elf)], text=True)
edges = defaultdict(set)
indirect = set()
fn = None
for line in asm.splitlines():
    symbol = re.match(r"^[0-9a-f]+ <([^>]+)>:$", line)
    if symbol:
        fn = symbol[1]
        edges[fn]
    elif fn:
        direct = re.search(r"\s(?:blx?|b(?:\.w|\.n)?)\s+[0-9a-f]+ <([^>+]+)>", line)
        if direct:
            edges[fn].add(direct[1])
        elif re.search(r"\b(?:blx|bx)\s+r\d+\b", line):
            indirect.add(fn)

def frame_name(name):
    return name if name in frames else re.split(r"\.(?:isra|constprop|part|cold)\b", name)[0]

known = {fn: frames[frame_name(fn)] for fn in edges if frame_name(fn) in frames}
if not known or any(frame_name(fn) in unbounded for fn in edges):
    sys.exit("Missing stack data or linked C function has unbounded dynamic stack")

# Condense cycles; count each frame in a component once. Recursion beyond
# the first traversal is explicitly listed for review in the report.
index = {}
low = {}
active = []
on_stack = set()
components = []
def visit(v):
    index[v] = low[v] = len(index)
    active.append(v)
    on_stack.add(v)
    for w in edges[v]:
        if w not in edges:
            continue
        if w not in index:
            visit(w)
            low[v] = min(low[v], low[w])
        elif w in on_stack:
            low[v] = min(low[v], index[w])
    if low[v] == index[v]:
        group = []
        while True:
            w = active.pop()
            on_stack.remove(w)
            group.append(w)
            if w == v:
                break
        components.append(group)

for name in edges:
    if name not in index:
        visit(name)
component = {fn: i for i, group in enumerate(components) for fn in group}
@lru_cache(None)
def chain(i):
    group = components[i]
    children = {component[w] for v in group for w in edges[v] if w in component and component[w] != i}
    size, path = max((chain(k) for k in children), default=(0, ()))
    return size + sum(known.get(fn, 0) for fn in group), (i,) + path

depth, path = max(chain(i) for i in range(len(components)))
print("Largest linked C frame:", max((n, f) for f, n in known.items()))
print("Longest static direct chain:", depth, "bytes;", " -> ".join("/".join(components[i]) for i in path))
print("Indirect call sites:", sorted(indirect))
print("Linked symbols without GCC frame data:", sorted(set(edges) - known.keys()))
print("Recursive components:", [g for g in components if len(g)>1 or g[0] in edges[g[0]]])
print(f"Budget: {limit} bytes, including 384 bytes reserved for exception frames")
if depth + 384 > limit:
    sys.exit("Static call chain exceeds stack budget")
