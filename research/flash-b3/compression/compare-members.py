"""Independent fixed-size gzip members with a separate offset index."""

import gzip, runpy, sys
from pathlib import Path

here = Path(__file__).resolve().parent
corpus = Path(sys.argv[1])
samples = runpy.run_path(str(here / "evaluate-codecs.py"))["Samples"](corpus)
books = [
    (corpus / (name + ".txt")).read_bytes()
    for name in samples
    if (corpus / (name + ".txt")).exists()
]
print("total", sum(map(len, books)))
for kib in [0, 4, 8, 16, 32, 64]:
    total = members = index = 0
    for book in books:
        block = kib * 1024 or len(book)
        blob = bytearray()
        offsets = []
        for pos in range(0, len(book), block):
            offsets.append(len(blob))
            blob += gzip.compress(book[pos : pos + block], compresslevel=6, mtime=0)
        assert gzip.decompress(blob) == book
        total += len(blob)
        members += len(offsets)
        index += 4 * (len(offsets) - 1)
        offsets.append(len(blob))
        for pos in reversed(range(len(offsets) - 1)):
            part = blob[offsets[pos] : offsets[pos + 1]]
            assert gzip.decompress(part) == book[pos * block : (pos + 1) * block]
    if not kib:
        baseline = total
    print(kib, members, total, index, round(100 * ((total + index) / baseline - 1), 2))
