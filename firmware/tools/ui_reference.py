#!/usr/bin/env python3
"""Reference renderer for the 96x16 OLED screens (docs/firmware_draft.md §7).

Draws the screens with the canonical font (tools/fonts_5x7.py) and writes golden files into test/golden/.
The firmware test (test/test_ui.c) renders the same screens with the C UI and must match pixel for pixel.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from fonts_5x7 import G, ICONS  # noqa: E402

class Canvas:
    def __init__(self, w=96, h=16):
        self.w, self.h = w, h
        self.px = [[0] * w for _ in range(h)]

    def set(self, x, y, v=1):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = v

    def rect(self, x, y, w, h, fill=1, v=1):
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                self.set(xx, yy, v if fill else 0)

    def frame(self, x, y, w, h):
        for xx in range(x, x + w):
            self.set(xx, y)
            self.set(xx, y + h - 1)
        for yy in range(y, y + h):
            self.set(x, yy)
            self.set(x + w - 1, yy)

    def glyph(self, ch, x, y, scale=1, v=1):
        rows = G.get(ch, G['?'])
        for ry, row in enumerate(rows):
            for rx, c in enumerate(row):
                if c == '#':
                    for sy in range(scale):
                        for sx in range(scale):
                            self.set(x + rx * scale + sx, y + ry * scale + sy, v)

    def text(self, x, y, s, scale=1, inv=False, pad=0):
        adv = 6 * scale
        if inv:
            self.rect(x - pad, y - pad, adv * len(s) + 2 * pad, 8 * scale + 2 * pad, 1)
        for i, ch in enumerate(s):
            self.glyph(ch, x + i * adv, y, scale, 0 if inv else 1)
        return x + adv * len(s)

    def big(self, x, y, s, inv=False):
        return self.text(x, y, s, scale=2, inv=inv)

    def icon(self, x, y, name, v=1):
        for ry, row in enumerate(ICONS[name]):
            for rx, c in enumerate(row):
                if c == '#':
                    self.set(x + rx, y + ry, v)

    def hbar(self, x, y, w, h, frac):
        self.frame(x, y, w, h)
        inner = w - 4
        n = int(inner * max(0.0, min(1.0, frac)) + 0.5)
        self.rect(x + 2, y + 2, n, h - 4)

    def vbar(self, x, y, w, h, frac):
        self.frame(x, y, w, h)
        inner = h - 2
        n = int(inner * max(0.0, min(1.0, frac)) + 0.5)
        self.rect(x + 1, y + h - 1 - n, w - 2, n)

    def render(self, border=True, ruler=False):
        out = []
        if ruler:
            r = ''
            for x in range(self.w):
                r += str((x // 10) % 10) if x % 10 == 0 else ('·' if x % 5 == 0 else ' ')
            out.append(' ' + r)
        if border:
            out.append('┌' + '─' * self.w + '┐')
        for y in range(0, self.h, 2):
            s = ''
            for x in range(self.w):
                t = self.px[y][x]
                b = self.px[y + 1][x] if y + 1 < self.h else 0
                s += '█' if t and b else '▀' if t else '▄' if b else ' '
            out.append(('│' + s + '│') if border else s)
        if border:
            out.append('└' + '─' * self.w + '┘')
        return '\n'.join(out)




def num3(v):
    return ('%3d' % v) if v is not None else '---'


def main_screen(temp, setpoint, label, trend=None, duty=0.0, unit='C'):
    c = Canvas()
    c.big(0, 1, num3(temp))
    c.text(37, 0, '\u00b0' + unit)
    if trend:
        c.icon(38, 10, trend)
    c.text(50, 0, 'SET ' + ('%3d' % setpoint))
    c.text(50, 8, label)
    c.vbar(92, 0, 4, 16, duty)
    return c


MENU_NAMES = ['SETPOINT', 'STANDBY DELAY', 'STANDBY TEMP', 'AUTO OFF', 'BOOST', 'BOOST TIME', 'MAX TEMP', 'UNIT',
              'TIP', 'HEATER R', 'POWER LIMIT', 'DUTY CAP', 'SOURCE MAX', 'PD VOLTAGE', 'AUTO HEAT', 'CALIBRATION',
              'BRIGHTNESS', 'FLIP 180', 'AUTO DIM', 'SWAP +/-', 'FW UPDATE', 'INFO', 'FACTORY RESET', 'EXIT']


def menu(top, row, idx):
    n = len(MENU_NAMES)
    c = Canvas()
    for r in range(2):
        if top + r < n:
            c.text(8, r * 8, MENU_NAMES[top + r])
    c.icon(0, row * 8, 'right')
    th = max(2, 16 // n)
    y = (idx * (16 - th) * 2 + (n - 1)) // (2 * (n - 1))
    c.rect(95, 0, 1, 16)
    c.rect(94, y, 2, th)
    return c


def err(code, title, line2):
    c = Canvas()
    c.icon(0, 0, 'warn')
    c.text(10, 0, (code + ' ' + title)[:14])
    c.text(0, 8, line2)
    return c


def build():
    S = {}
    c = Canvas(); c.big(4, 1, 'WRT'); c.text(50, 0, 'HW V2.0'); c.text(50, 8, 'FW 0.2.0'); S['splash'] = c

    c = Canvas(); c.icon(0, 0, 'bolt'); c.text(8, 0, 'PD REQUEST 9V'); c.text(0, 8, 'WAITING FOR SRC'); c.text(90, 8, '/')
    S['pd_wait'] = c

    c = Canvas(); c.icon(0, 0, 'warn'); c.text(10, 0, 'SOURCE: 9V MAX'); c.text(0, 8, 'REDUCED POWER'); S['pd_degraded'] = c

    S['main_notip'] = main_screen(None, 320, 'NO TIP')
    S['main_off'] = main_screen(24, 320, 'OFF')
    S['main_heating'] = main_screen(187, 320, 'HEATING', 'up', 0.85)
    S['main_ready'] = main_screen(320, 320, 'READY', 'eq', 0.22)
    S['main_cooling'] = main_screen(341, 320, 'COOLING', 'down', 0.0)
    S['main_standby'] = main_screen(150, 150, 'STANDBY', 'eq', 0.10)
    S['main_boost'] = main_screen(352, 370, 'BOOST', 'up', 1.0)
    S['main_f'] = main_screen(608, 608, 'READY', 'eq', 0.2, 'F')

    c = Canvas(); c.text(0, 4, 'SET'); c.big(24, 0, '320'); c.rect(24, 15, 36, 1); c.text(62, 4, '\u00b0C')
    c.icon(80, 1, 'up'); c.icon(80, 11, 'down'); S['set_edit'] = c

    S['menu_a'] = menu(1, 0, 1)        # cursor on STANDBY DELAY, STANDBY TEMP below
    S['menu_b'] = menu(6, 1, 7)        # MAX TEMP above, cursor on UNIT

    c = Canvas(); c.text(0, 0, 'STANDBY DELAY'); c.icon(0, 9, 'left'); c.text(33, 8, '5 MIN'); c.icon(91, 9, 'right')
    S['menu_edit'] = c

    c = Canvas(); c.text(0, 0, 'CAL: ZERO'); c.text(0, 8, 'TIP AT AMBIENT?'); S['cal_zero_a'] = c
    c = Canvas(); c.text(0, 0, 'PB 183 NOW 150'); c.text(0, 8, 'SET 160 WAIT'); S['cal_solder_heat'] = c
    c = Canvas(); c.text(0, 0, 'LF 219 NOW 190'); c.text(0, 8, 'SET 190 OK=CAL'); S['cal_solder_ready'] = c
    c = Canvas(); c.text(0, 0, 'CAL: ZERO'); c.hbar(0, 9, 70, 7, 0.6); c.text(74, 8, '60%'); S['cal_zero_b'] = c

    S['err_overtemp_a'] = err('E01', 'OVER TEMP', 'HEATER OFF')
    S['err_overtemp_b'] = err('E01', 'OVER TEMP', 'OK = CLEAR')
    S['err_sensor_a'] = err('E02', 'SENSOR/TIP', 'CHECK TIP')
    S['err_pd_a'] = err('E05', 'POWER LOST', 'CHECK USB-C PD')

    c = Canvas(); c.text(0, 0, 'PD 9V  PG:OK'); c.text(0, 8, 'DUTY 45%  31\u00b0C'); S['info_a'] = c

    c = Canvas(); c.text(0, 0, 'TIP TYPE'); c.icon(0, 9, 'left'); c.text(21, 8, 'WELLER RT'); c.icon(91, 9, 'right')
    S['tip_select'] = c

    c = Canvas(); c.icon(0, 0, 'warn'); c.text(10, 0, 'STORE ERROR'); c.text(0, 8, 'USING DEFAULTS'); S['warn_eeprom'] = c
    c = Canvas(); c.text(0, 0, 'USB UPDATE?'); c.text(0, 8, 'HOLD OK = YES'); S['update_confirm'] = c
    c = Canvas(); c.text(0, 0, 'USB UPDATE'); c.text(0, 8, 'CONNECT TO PC'); S['update'] = c
    return S


# ---------------------------------------------------------------------------------------------------------------------
# 64x32 layout (docs/gui_64x32_draft.md): 10 x 4 characters, text rows at y = 0, 9, 17, 25
# ---------------------------------------------------------------------------------------------------------------------
R0, R1, R2, R3 = 0, 9, 17, 25


def centered(c, y, s, scale=1):
    c.text((c.w - 6 * scale * len(s)) // 2, y, s, scale=scale)


def main64(temp, setpoint, label, trend=None, duty=0.0, unit='C'):
    c = Canvas(64, 32)
    c.text(0, R0, label)
    if trend:
        c.icon(56, 2, trend)
    c.big(0, 9, num3(temp))
    c.text(38, 9, '\u00b0' + unit)
    c.text(0, 24, 'SET ' + ('%3d' % setpoint))
    c.hbar(46, 24, 18, 7, duty)
    return c


NAMES64 = ['SETPOINT', 'STBY TIME', 'STBY TEMP', 'AUTO OFF', 'BOOST', 'BOOST SEC', 'MAX TEMP', 'UNIT', 'TIP', 'HEATER R',
           'POWER LIM', 'DUTY CAP', 'SRC MAX', 'PD VOLT', 'AUTO HEAT', 'CALIBRATE', 'BRIGHT', 'FLIP', 'AUTO DIM', 'SWAP +/-',
           'UPDATE', 'INFO', 'RESET', 'EXIT']


def menu64(top, row, idx):
    n = len(NAMES64)
    c = Canvas(64, 32)
    for r in range(4):
        if top + r < n:
            c.text(7, r * 8, NAMES64[top + r])
    c.icon(0, row * 8, 'right')
    th = max(3, 32 // n)
    y = (idx * (32 - th)) // (n - 1)
    c.rect(63, 0, 1, 32)
    c.rect(62, y, 2, th)
    return c


def lines64(c, l0=None, l1=None, l2=None, l3=None):
    for y, t in ((R0, l0), (R1, l1), (R2, l2), (R3, l3)):
        if t:
            c.text(0, y, t)


def iconlines64(title, l1=None, l2=None, l3=None):
    c = Canvas(64, 32)
    c.icon(0, 0, 'warn')
    c.text(10, R0, title)
    lines64(c, None, l1, l2, l3)
    return c


def fault64(code, title, a, b):
    c = Canvas(64, 32)
    c.icon(0, 0, 'warn')
    c.text(10, R0, code)
    lines64(c, None, title, a, b)
    return c


def build64():
    S = {}
    c = Canvas(64, 32); c.big(14, 1, 'WRT'); centered(c, 17, 'HW V2.0'); centered(c, 25, 'FW 0.2.0'); S['splash'] = c

    c = Canvas(64, 32); c.icon(0, 0, 'bolt'); c.text(8, R0, 'PD 9V'); lines64(c, None, 'WAITING', 'FOR SOURCE'); c.text(58, R3, '/')
    S['pd_wait'] = c
    S['pd_degraded'] = iconlines64('SOURCE', '9V MAX', 'REDUCED', 'POWER')

    S['main_notip'] = main64(None, 320, 'NO TIP')
    S['main_off'] = main64(24, 320, 'OFF')
    S['main_heating'] = main64(187, 320, 'HEATING', 'up', 0.85)
    S['main_ready'] = main64(320, 320, 'READY', 'eq', 0.22)
    S['main_cooling'] = main64(341, 320, 'COOLING', 'down', 0.0)
    S['main_standby'] = main64(150, 150, 'STANDBY', 'eq', 0.10)
    S['main_boost'] = main64(352, 370, 'BOOST', 'up', 1.0)
    S['main_f'] = main64(608, 608, 'READY', 'eq', 0.2, 'F')

    c = Canvas(64, 32); c.text(0, R0, 'SETPOINT'); c.big(0, 11, '320'); c.rect(0, 26, 36, 1); c.text(38, 11, '\u00b0C')
    c.icon(53, 4, 'up'); c.icon(53, 24, 'down'); S['set_edit'] = c

    S['menu_a'] = menu64(0, 1, 1)
    S['menu_b'] = menu64(4, 3, 7)

    c = Canvas(64, 32); c.text(0, R0, 'STBY TIME'); c.icon(0, 15, 'left'); c.text((64 - 6 * 5) // 2, 14, '5 MIN'); c.icon(59, 15, 'right')
    c.text(0, 24, 'OK SAVE'); S['menu_edit'] = c

    c = Canvas(64, 32); c.text(0, R0, 'CAL: ZERO'); lines64(c, None, 'TIP AT', 'AMBIENT?', 'OK=START'); S['cal_zero_a'] = c
    c = Canvas(64, 32); lines64(c, 'SOLDER PB', 'NOW 150', 'SET 160', 'WAIT'); S['cal_solder_heat'] = c
    c = Canvas(64, 32); lines64(c, 'SOLDER LF', 'NOW 190', 'SET 190', 'OK=CAPTURE'); S['cal_solder_ready'] = c
    c = Canvas(64, 32); c.text(0, R0, 'CAL: ZERO'); c.text(0, R1, 'MEASURING'); c.hbar(0, 18, 36, 8, 0.6); c.text(40, 19, '60%')
    S['cal_zero_b'] = c

    S['err_overtemp_a'] = fault64('E01', 'OVER TEMP', 'HEATER OFF', 'OK = CLEAR')
    S['err_overtemp_b'] = fault64('E01', 'OVER TEMP', 'HEATER OFF', 'OK = CLEAR')
    S['err_sensor_a'] = fault64('E02', 'SENSOR/TIP', 'CHECK TIP', 'AUTO CLEAR')
    S['err_pd_a'] = fault64('E05', 'POWER LOST', 'CHECK PD', 'OK = CLEAR')

    c = Canvas(64, 32); lines64(c, 'POWER', 'SRC 9V', 'PG: OK', 'DUTY 45%'); c.text(46, R0, '1/6'); S['info_a'] = c

    c = Canvas(64, 32); c.text(0, R0, 'TIP TYPE'); c.icon(0, 15, 'left'); c.text((64 - 6 * 9) // 2, 14, 'WELLER RT'); c.icon(59, 15, 'right')
    c.text(0, 24, 'OK=SELECT'); S['tip_select'] = c

    S['warn_eeprom'] = iconlines64('STORE', 'ERROR', 'USING', 'DEFAULTS')
    c = Canvas(64, 32); lines64(c, 'USB', 'UPDATE?', 'HOLD OK', '= YES'); S['update_confirm'] = c
    c = Canvas(64, 32); lines64(c, 'USB', 'UPDATE', 'CONNECT', 'TO PC'); S['update'] = c
    return S


def write_golden(outdir, screens=None):
    os.makedirs(outdir, exist_ok=True)
    for name, cv in (screens or build()).items():
        with open(os.path.join(outdir, name + '.txt'), 'w', encoding='utf8') as f:
            f.write(cv.render(border=False) + '\n')


if __name__ == '__main__':
    out = os.path.join(HERE, '..', 'test', 'golden')
    write_golden(out)
    print('golden files written to', os.path.normpath(out))
    out64 = os.path.join(HERE, '..', 'test', 'golden64')
    write_golden(out64, build64())
    print('golden files (64x32) written to', os.path.normpath(out64))
