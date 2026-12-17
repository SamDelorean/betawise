"""Independent 10-column sidebar and 29-column play-field expectations."""
from reference import TOPICS, wave_rows

ORIGIN = 11


def put(rows, row, column, text, end=40):
    if not 0 <= row < 4:
        return
    for character in str(text):
        if column >= end:
            break
        rows[row][column] = character
        column += 1


def sidebar(game, wave, label, value):
    rows = [[' '] * 40 for _ in range(4)]
    for row in rows:
        row[10] = '|'
    for index, text in enumerate((f"HP:{game['lives']} W{wave}", f"P:{game['score']}", label, value)):
        put(rows, index, 0, text, 10)
    return rows


def actor(rows, row, column, text, active, remaining, beam, math_expression=False):
    if not active:
        return
    if active == 2 and remaining <= 240:
        phase = (320 - remaining) // 80
        put(rows, row, column + min(len(text), max(0, 40-column)) // 2, '*' if phase == 1 else '+' if phase == 2 else '.')
    else:
        put(rows, row, column, text.replace('*','x').replace('/', '÷') if math_expression else text)
    if beam:
        for x in range(12, min(column, 40)):
            rows[row][x] = '-'


def overlay(rows, mode):
    if mode not in (2, 3):
        return
    for row in rows:
        row[11:40] = [' '] * 29
    put(rows, 0, 11, 'Game over' if mode == 3 else 'Paused')
    put(rows, 1, 11, 'Enter: retry' if mode == 3 else 'Space: resume')
    put(rows, 2, 11, 'Esc: practice menu')


def finish(rows):
    return '\n'.join(''.join(row) for row in rows)


def math_rows(game, hunt=None, cells=None):
    if game['mode'] == 0:
        rows = [[' '] * 40 for _ in range(4)]
        values = [(['Math Defender', 'Number Hunter', 'Word Defense', 'Word Hunter'][game['activity']], 'Game', 7),
                  ((['', 'Thesaurus', 'Home row', 'Letters', 'Numbers', 'Symbols', 'Mixed keys'][game['topic']] if game['activity'] >= 2 else TOPICS[game['topic']]), 'Words' if game['activity'] >= 2 else 'Practice', 11),
                  (['Starter', 'Standard', 'Challenge'][game['difficulty']], 'Level', 8)]
        for row, (value, title, column) in enumerate(values):
            put(rows, row + 1, 0, ('>' if game['menu_row'] == row else ' ') + title + ': ')
            put(rows, row + 1, column, value)
        rows[0] = list('\xff' * 14 + ' BrainWise ' + '\xff' * 15)
        return finish(rows)
    if game['boss'] == 4:
        return wave_rows(game['round'], TOPICS[game['topic']], game['mode'] == 2)
    is_hunt = game['activity'] == 1
    rows = sidebar(game, hunt['round'] if is_hunt else game['round'], 'Find:' if is_hunt else 'Answer:',
                   str(hunt['target']) if is_hunt else 'WAIT' if game['lock'] else game['input'] or '_')
    if is_hunt:
        for index, text in enumerate(cells):
            row, column = index // 3, 11 + index % 3 * 10
            if index == hunt['cursor']:
                rows[row][column] = '['
                rows[row][min(column+9,39)] = ']'
            if not hunt['eaten'] >> index & 1:
                put(rows, row, column + 1, text.replace('*','x').replace('/', '÷'))
            if hunt['chomp_ms'] and hunt['chomp_cell'] == index and hunt['eaten'] >> index & 1:
                rows[row][column + 4] = 'C' if (240 - hunt['chomp_ms']) // 60 % 2 else 'o'
    elif game['boss']:
        put(rows, 0, 12, {1: 'SHIELDS', 2: 'BONUS', 3: 'REWARD'}[game['boss']])
        put(rows, 0, 32, '[o_o]')
        if game['boss'] == 3:
            put(rows, 3, 13, 100 * (game['difficulty'] + 1) * (min(game['wave'], 8) + 1))
        else:
            put(rows, 3, 13, (game['boss_ms'] + 999) // 1000)
            put(rows, 3, 16, 'seconds')
            if game['boss'] == 2: put(rows, 3, 28, 'Enter: skip')
        for lane, enemy in enumerate(game['enemies'][:game['lanes']]):
            rows[lane + 1][11] = '>'
            actor(rows, lane + 1, 14, enemy['expression'], enemy['active'], enemy['explosion_ms'], game['beam_ms'] and game['beam_lane'] == lane, True)
    else:
        for lane, enemy in enumerate(game['enemies'][:game['lanes']]):
            text = enemy['expression']
            column = 13 + max(0, enemy['x'] - 60) * 26 // 198
            rows[lane][11] = '>'
            actor(rows, lane, column, text, enemy['active'], enemy['explosion_ms'], game['beam_ms'] and game['beam_lane'] == lane, True)
    overlay(rows, game['mode'])
    return finish(rows)


def word_rows(words, game):
    if words['source'] == 2:
        message = 'English Thesaurus required' if words['error'] == 1 else 'No usable Thesaurus words'
        return '\n'.join(line.ljust(40) for line in ('Word games unavailable', message, '', 'Esc: menu  Enter: retry'))
    if game['boss'] == 4:
        return wave_rows(words['round'], words['group_name'], game['mode'] == 2)
    hunter = game['activity'] == 3
    progress = f"{words['boss_words_total'] - words['boss_words_left'] + 1}/{words['boss_words_total']}" if game['boss'] else f"{words['length']}/{game['difficulty'] + 1}" if words['source'] == 3 and words['length'] else ''
    label = 'Like:' if hunter else 'Boss:' if game['boss'] else 'Keys' if words['source'] == 3 else 'Thesaurus'
    rows = sidebar(game, words['round'], label, words['pool'][0] if hunter else progress)
    if hunter:
        for index in range(8):
            row, column = index // 2, 11 + index % 2 * 15
            if index == words['cursor']:
                rows[row][column] = '!' if words['error'] else '['
                rows[row][min(column+14,39)] = ']'
            if not words['eaten'] >> index & 1:
                put(rows, row, column + 1, words['pool'][words['cells'][index]])
    else:
        def prefix(text):
            count = 0
            for expected, actual in zip(text, words['input']):
                if expected != actual:
                    break
                count += 1
            return count
        best = max([prefix(words['pool'][enemy['word']]) for enemy in words['enemies'] if enemy['active'] == 1] + [0])
        if game['boss']:
            put(rows, 0, 12, 'BOSS');put(rows, 0, 18, progress)
            put(rows, 0, 23, (game['boss_ms'] + 999) // 1000);put(rows, 0, 26, 's')
            put(rows, 0, 32, '[o_o]');put(rows, 2, 12, 'Type each word')
        for lane, enemy in enumerate(words['enemies']):
            row = 1 if game['boss'] else lane
            if not game['boss'] or enemy['active']:
                rows[row][11] = '>'
            if not enemy['active']:
                continue
            text = words['pool'][enemy['word']]
            column = 11 + (29 - len(text)) // 2 if game['boss'] else 13 + enemy['column']
            actor(rows, row, column, text, enemy['active'], words['explosion_ms'][lane], game['beam_ms'] and game['beam_lane'] == lane)
            if enemy['active'] == 1:
                count = prefix(text)
                if count == best:
                    put(rows, row, column, ''.join(ch.upper() if 'a' <= ch <= 'z' else ch for ch in text[:count]))
                if game['lock'] and words['error'] >> lane & 1 and (360 - game['lock']) // 60 % 2 == 0:
                    rows[row][column - 1] = '['
                    if column + len(text) < 40:
                        rows[row][column + len(text)] = ']'
    overlay(rows, game['mode'])
    return finish(rows)
