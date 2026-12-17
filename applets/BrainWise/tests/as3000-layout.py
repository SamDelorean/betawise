#!/usr/bin/env python3
"""AS3000 question fit, independent arithmetic and bounded four-row effects."""
import ast
import ctypes as C
from fractions import Fraction
from pathlib import Path
import subprocess
import sys
import tempfile

sys.argv.append('--dialog')
import check as base
from as3000_reference import actor, finish, sidebar


def exact(node):
    if isinstance(node, ast.Constant):
        return Fraction(node.value)
    if isinstance(node, ast.UnaryOp):
        return -exact(node.operand)
    left, right = exact(node.left), exact(node.right)
    operations = {ast.Add: lambda: left + right, ast.Sub: lambda: left - right,
                  ast.Mult: lambda: left * right, ast.Div: lambda: left / right,
                  ast.Pow: lambda: left ** int(right)}
    return operations[type(node.op)]()


def run(library):
    count = 0
    for topic in range(7):
        for difficulty in range(3):
            game = base.Game()
            library.bw_game_init(C.byref(game), 12345)
            game.topic, game.difficulty = topic, difficulty
            library.bw_game_start(C.byref(game))
            assert game.lanes == 4
            accepted = 0
            for _ in range(4800):
                enemy = base.Enemy()
                if not library.bw_generate(C.byref(game), C.byref(enemy)):
                    continue
                expression = enemy.expression.decode()
                assert len(expression) <= 27, expression
                assert exact(ast.parse(expression.replace('^', '**'), mode='eval').body) == int(enemy.answer)
                accepted += 1
                if accepted == 300:
                    break
            assert accepted == 300, (topic, difficulty, accepted)
            count += accepted
    library.bw_as_sidebar.argtypes = [C.c_void_p, C.c_uint, C.c_uint32, C.c_uint, C.c_char_p, C.c_char_p]
    library.bw_as_actor.argtypes = [C.c_void_p, C.c_uint, C.c_uint, C.c_char_p, C.c_uint, C.c_uint, C.c_bool]
    for remaining in (320, 240, 160, 80):
        arena = (C.c_uint8 * 176)(*([0xa5] * 176))
        rows = C.cast(C.byref(arena, 8), C.c_void_p)
        C.memset(rows, ord(' '), 160)
        library.bw_as_sidebar(rows, 3, 42, 7, b'Answer:', b'_')
        expected = sidebar(dict(lives=3, score=42), 7, 'Answer:', '_')
        for lane in range(4):
            library.bw_as_actor(rows, lane, 20 + lane, b'12+9', 2, remaining, remaining > 160)
            actor(expected, lane, 20 + lane, '12+9', 2, remaining, remaining > 160)
        actual = '\n'.join(bytes(arena[8 + row * 40:48 + row * 40]).decode() for row in range(4))
        assert actual == finish(expected)
        assert bytes(arena[:8]) == bytes([0xa5] * 8) and bytes(arena[168:]) == bytes([0xa5] * 8)
    library.bw_as_math_text.argtypes = [C.c_void_p, C.c_uint, C.c_uint, C.c_char_p]
    rows = (C.c_uint8 * 160)(*([32] * 160))
    library.bw_as_math_text(rows, 0, 0, b'4*4/2')
    assert bytes(rows[:5]) == b'4x4\x9d2'
    # Independent ROM/controller proof: the selected display bytes really are
    # a centered multiplication cross and division sign, not an ASCII asterisk.
    firmware = (base.APP.parents[1] / 'tests/mame/asma3k/OS3KROM.OS3KOS').read_bytes()
    translation = firmware[0x2a62c:0x2a72c]
    assert translation[ord('x')] == 0x78 and translation[0x9d] == 0xfd
    glyphs = (base.APP.parents[2] / 'mame/roms/ks0066/ks0066_f00.bin').read_bytes()
    assert list(glyphs[0x78*16:0x78*16+8]) == [0, 0, 17, 10, 4, 10, 17, 0]
    assert list(glyphs[0xfd*16:0xfd*16+8]) == [0, 0, 4, 0, 31, 0, 4, 0]
    print('PASS AS3000 math symbols: independent firmware translation and exact multiply/divide glyph rows')
    print(f'PASS AS3000: {count} independently evaluated four-lane questions fit; all four burst phases, beams and row guards')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='brainwise-as-layout-') as directory:
        library = Path(directory) / 'layout.so'
        sources = ['MathDefense.c', 'MathExpression.c', 'Pixels.c', 'MathDefenseDisplay.c',
                   'PracticeMenu.c', 'AS3000Layout.c', 'tests/LCD.c']
        subprocess.run(['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', '-fPIC', '-shared', '-O2',
                        '-I' + str(base.APP), '-I' + str(base.APP.parents[1] / 'os3k'),
                        '-DBW_AS3000=1', '-DBW_DIALOG_CACHE=1', '-DBW_CACHE_BITMAPS=0',
                        *[str(base.APP / source) for source in sources], '-o', str(library)], check=True)
        run(base.library(library))
