"""Check retained bindings through native Neo 3.15 Manager transactions.

Uses the existing packet transport fixture and disposable flash/RAM. Current
MAME accepts the native byte commands, so command normalization is disabled.
No physical USB controller or Windows Manager process is exercised.
"""
from pathlib import Path
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def ReplaceOnce(text, original, replacement):
    assert text.count(original) == 1, original
    return text.replace(original, replacement)


def Run(output):
    source = HERE / "run.py"
    text = source.read_text()
    # Permit native FileSetFolder to select an initially empty fixture folder.
    text = ReplaceOnce(text, "0xff000000, (0xFF40", "0xff000040, (0xFF40")
    lua = (HERE / "probe.lua").read_text()
    helper = '''local function BindFiles()
    local selectFolder = 0x43a778
    local createFile = 0x43ad2e
    local bindState = 0x43a81c
    local compactFiles = 0x43c0ca
    local folders = 0xfd2
    local secondA5 = 0x3566
    local name = 0x26400
    call(selectFolder, {1, 0})
    assert(call(selectFolder, {1, 0}) == 1, 'selected ordinary folder')
    if m:read_u8(folders + 12) == 0 then
        m:write_u32(name, 0x42696e64)
        m:write_u8(name + 4, 0)
        assert(call(createFile, {0, name, 512, 512}) == 1, 'create bound file')
    end
    local base = m:read_u32(secondA5) + 64
    assert(call(bindState, {1, base, base + 4, base + 8, base + 12}) ~= 0)
    assert(call(bindState, {0xcb, base + 16, base + 20, base + 24, base + 28}) ~= 0)
    local payload = 0x26500
    for index = 0, 383 do
        m:write_u8(payload + index, (index * 13 + 7) & 255)
    end
    assert(call(0x43a876, {1, 1}) == 1, 'open ordinary')
    assert(call(0x439ef4, {1, payload, 384, 3}) == 384, 'write ordinary')
    assert(call(0x43a640, {256}) == 256, 'shrink ordinary')
    assert(call(0x439e30, {1, 53, 0}) == 53, 'seek ordinary')
    assert(call(0x4398e4, {payload, 128, 1}) == 128, 'set clipboard')
    m:write_u32(name + 32, 0x73656372)
    m:write_u32(name + 36, 0x65740000)
    assert(call(0x43b884, {1, name + 32, 0}) == 1, 'set password')
    assert(call(0x43b61c, {1, 0x1234, 0}) == 0, 'set tag')
    -- Release the last file's surplus capacity before Manager lowers the floor.
    call(compactFiles, {0, 0})
    assert(call(0x43a876, {1, 0}) == 1, 'leave cached file open')
end

'''
    lua = ReplaceOnce(lua, "local function message(code)", helper + "local function message(code)")
    assert lua.count("snapshot(data);save(data") == 2
    lua = lua.replace("snapshot(data);save(data", "BindFiles();snapshot(data);save(data")
    lua = ReplaceOnce(
        lua, "label=data;armed=",
        "local previousInit=m:read_u32(0x26314);label=data;armed=",
    )
    # Bound variables can be refreshed during startup. Observe executed INIT
    # and the completed marker instead of requiring the entire A5 arena zero.
    lua = ReplaceOnce(
        lua, "and not armed and warm_done",
        "and (warm_done or m:read_u32(0x26314)>previousInit)",
    )
    lua = ReplaceOnce(
        lua, "save('failure.txt',tostring(err));snapshot('failure')",
        "snapshot('failure');save('failure.txt',tostring(err))",
    )
    text = ReplaceOnce(text, "(HERE / 'probe.lua').read_text()", repr(lua))
    beginning = text.index("    for label, floor in [('install'")
    ending = text.index("    dev.rpc('Q')", beginning)
    text = text[:beginning] + text[ending:]
    upgrade = '''    dev.label = 'upgrade'
    install_applet(dev, applets[2], force=True)
    dev.dialogue_start()
    restart(dev)
    dev.dialogue_end()
    dev.rpc('S', b'after-upgrade')
    for label in ('before-control', 'after-control', 'install-finalized',
                  'after-install', 'after-upgrade'):
        image = (out / (label + '.ram')).read_bytes()
        def Word(address):
            return int.from_bytes(image[address:address + 4], 'big')
        record = Word(0xfd2 + 8)
        clipboard = Word(0x34da)
        assert record == 0x111a and clipboard == 0x10d2
        for address, expected in ((record, 0x7c840), (clipboard, 0x7c850)):
            assert [Word(address + offset) for offset in (36, 40, 44, 48)] == [
                expected + index * 4 for index in range(4)
            ], (label, address)
        if label in ('after-install', 'after-upgrade'):
            # INIT has run and never rebound the files, but native startup
            # has repopulated the old A5 variables through retained bindings.
            assert Word(0x7c840) == Word(record)
            assert Word(0x7c848) == Word(record + 12)
            assert Word(0x7c850) == Word(clipboard)
        installed = label in ('install-finalized', 'after-install', 'after-upgrade')
        savedLength = 256 if installed else 384
        clipboardLength = 0 if installed else 128
        assert [Word(record + offset) for offset in (4, 8, 16, 20, 32)] == [
            256, savedLength, 512, 53, 2
        ]
        assert [Word(clipboard + offset) for offset in (4, 8, 16, 20)] == [
            clipboardLength, clipboardLength, 512, 0
        ]
        assert image[0x3dfb] == 1
        assert image[record + 52:record + 57] == b'Bind\\0'
        assert Word(record) + Word(record + 12) <= Word(0x35de)
        if installed:
            assert Word(record + 12) == 512
        if label == 'before-control':
            assert Word(0x34d2) == record and Word(0x35ec) == 1
            assert image[0xfdf:0xfe2] == b'\\0\\0\\1'
        else:
            assert Word(0x34d2) == 0 and Word(0x35ec) == 0xffffffff
            assert image[0xfdf:0xfe2] == b'\\xff\\0\\0'
        assert image[record + 24:record + 31] == b'secret\\0'
        assert image[record + 70:record + 72] == b'\\x12\\x34'
        ordinaryData = Word(record)
        assert image[ordinaryData:ordinaryData + 384] == bytes(
            (index * 13 + 7) & 255 for index in range(384)
        )
        print('PASS file reset, preserved metadata, retained bindings', label, flush=True)
'''
    anchor = "    downloaded = fetch_applet(dev, 0xFF42)"
    text = ReplaceOnce(text, anchor, upgrade + anchor)
    sys.argv = [str(source), str(output)]
    exec(compile(text, str(source), "exec"), {"__file__": str(source), "__name__": "__main__"})


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="manager-bindings-") as temporary:
        Run(Path(temporary) / "native")
