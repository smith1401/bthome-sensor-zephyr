#!/usr/bin/env python3
"""Generate doc/ibks105_pinmap.svg from the pin assignments in
boards/arm/nrf51_ibks105/nrf51_ibks105.dts and -pinctrl.dtsi."""

from xml.sax.saxutils import escape

W, H = 1440, 1060
BG      = "#f6f8fa"
INK     = "#17202a"
MUTED   = "#5b6b7a"
LINE    = "#c3ccd6"
CARD    = "#ffffff"
WARN    = "#cf222e"
WARN_BG = "#fff1f0"

C_I2C  = "#1f6feb"
C_W1   = "#8250df"
C_SPI  = "#0f8a5f"
C_ADC  = "#9a6700"
C_GPIO = "#57606a"
C_FREE = "#8c959f"

SANS = "'DejaVu Sans','Helvetica Neue',Helvetica,Arial,sans-serif"
MONO = "'DejaVu Sans Mono','Ubuntu Mono',Menlo,Consolas,monospace"

# (pin, pad/header, role, node, colour)  -- ordered as on the SW2/P1 headers
PINS = [
    ("P0.06", "H1",  "ADC AIN7 — battery sense",  "zephyr,user → &adc 0  (AIN7 = P0.06)", C_ADC),
    ("P0.07", "SW1", "GPIO in, pull-up, active low",   "buttons/energy_pd",         C_GPIO),
    ("P0.09", "SW2", "1-Wire supply enable",           "ds18b20_pwr regulator-fixed", C_W1),
    ("P0.10", "SW2", "1-Wire bus",                     "w1",                        C_W1),
    ("P0.11", "SW2", "I2C0 SCL",                       "i2c0 pinctrl",              C_I2C),
    ("P0.12", "SW2", "I2C0 SDA",                       "i2c0 pinctrl",              C_I2C),
    ("P0.13", "SW2", "SPI0 CS (active low)",           "sd_spi cs-gpios",           C_SPI),
    ("P0.14", "SW2", "SPI0 SCK",                       "spi0 pinctrl",              C_SPI),
    ("P0.15", "SW2", "SPI0 MOSI",                      "spi0 pinctrl",              C_SPI),
    ("P0.16", "SW2", "SPI0 MISO",                      "spi0 pinctrl",              C_SPI),
    ("P0.17", "P1",  "unassigned",                     "",                     C_FREE),
    ("P0.18", "P1",  "unassigned",                     "",                     C_FREE),
    ("P0.19", "P1",  "GPIO out — LED",            "leds/led0",                 C_GPIO),
]

# (first row, last row, colour, title, [detail lines])
GROUPS = [
    (0,  0,  C_ADC,  "ADC · battery",
     ["CR2477 coin cell, gain 1/3, ref internal, 10-bit"]),
    (1,  1,  C_GPIO, "Energy photodiode",
     ["gpio-keys, counts pulses for BTHome energy"]),
    (2,  3,  C_W1,   "1-Wire · DS18B20",
     ["family 0x28, 12-bit  ·  open-drain + pull-up",
      "P0.09 switches the rail: powered only during a read",
      "uart0 is disabled to free both pins; console is RTT"]),
    (4,  5,  C_I2C,  "I2C0 · 3 sensors",
     ["AHT10 / DHT20   @ 0x38   temperature + humidity",
      "BME280          @ 0x77   temp + pressure + humidity",
      "BH1750          @ 0x23   illuminance"]),
    (6,  9,  C_SPI,  "SPI0 · microSD",
     ["sdhc0 → zephyr,sdmmc-disk \"SD\", 8 MHz",
      "used by the data_logger app"]),
    (10, 11, C_FREE, "Free pads",
     ["available on the P1 pads"]),
    (12, 12, C_GPIO, "LED",
     ["aliases led0"]),
]

ROW_H  = 46
ROW_Y0 = 210
RAIL_X, RAIL_W = 56, 470
CARD_X, CARD_W = 640, 744

def row_y(i):
    return ROW_Y0 + i * ROW_H

def esc(t):
    return escape(str(t))

o = []
a = o.append
a(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" '
  f'viewBox="0 0 {W} {H}" font-family={SANS!r}>')
a(f'<rect width="{W}" height="{H}" fill="{BG}"/>')

# ---- header -------------------------------------------------------------
a(f'<text x="56" y="70" font-size="34" font-weight="700" fill="{INK}">'
  f'iBKS105 · nRF51822 pin map</text>')
a(f'<text x="56" y="102" font-size="17" fill="{MUTED}">'
  f'How this firmware drives the beacon’s exposed pads. '
  f'Generated from the board devicetree — see the pinout photo for where each pad sits.</text>')
a(f'<text x="56" y="126" font-size="14" fill="{MUTED}" font-family={MONO!r}>'
  f'boards/arm/nrf51_ibks105/nrf51_ibks105.dts + nrf51_ibks105-pinctrl.dtsi</text>')

# ---- column headings ----------------------------------------------------
hy = ROW_Y0 - 22
a(f'<text x="{RAIL_X}" y="{hy}" font-size="12" font-weight="700" fill="{MUTED}" '
  f'letter-spacing="1.2">PAD</text>')
a(f'<text x="{RAIL_X+72}" y="{hy}" font-size="12" font-weight="700" fill="{MUTED}" '
  f'letter-spacing="1.2">PIN</text>')
a(f'<text x="{RAIL_X+168}" y="{hy}" font-size="12" font-weight="700" fill="{MUTED}" '
  f'letter-spacing="1.2">ROLE</text>')
a(f'<text x="{CARD_X}" y="{hy}" font-size="12" font-weight="700" fill="{MUTED}" '
  f'letter-spacing="1.2">WHAT IT CONNECTS TO</text>')

# ---- pin rows -----------------------------------------------------------
for i, (pin, pad, role, node, col) in enumerate(PINS):
    y = row_y(i)
    cy = y + ROW_H / 2
    a(f'<rect x="{RAIL_X}" y="{y+3}" width="{RAIL_W}" height="{ROW_H-6}" rx="7" '
      f'fill="{CARD}" stroke="{LINE}"/>')
    a(f'<rect x="{RAIL_X}" y="{y+3}" width="5" height="{ROW_H-6}" rx="2.5" fill="{col}"/>')
    # pad / header chip
    a(f'<rect x="{RAIL_X+16}" y="{cy-11}" width="46" height="22" rx="5" '
      f'fill="{BG}" stroke="{LINE}"/>')
    a(f'<text x="{RAIL_X+39}" y="{cy+5}" font-size="13" text-anchor="middle" '
      f'fill="{MUTED}" font-family={MONO!r}>{esc(pad)}</text>')
    # pin name
    a(f'<text x="{RAIL_X+76}" y="{cy+6}" font-size="17" font-weight="700" '
      f'fill="{INK}" font-family={MONO!r}>{esc(pin)}</text>')
    # role + node
    a(f'<text x="{RAIL_X+168}" y="{cy+1}" font-size="15" fill="{INK}">{esc(role)}</text>')
    a(f'<text x="{RAIL_X+168}" y="{cy+17}" font-size="11.5" fill="{MUTED}" '
      f'font-family={MONO!r}>{esc(node)}</text>')

# ---- groups -> cards ----------------------------------------------------
# A card is at least as tall as the pin rows it groups, and at least tall
# enough for its own text; cards are then stacked so they never overlap.
TITLE_DY, DETAIL_DY, DETAIL_LH, PAD_B, GAP = 24, 44, 17, 12, 8

placed, cursor = [], ROW_Y0
for first, last, col, title, details in GROUPS:
    span = (row_y(last) + ROW_H - 3) - (row_y(first) + 3)
    need = DETAIL_DY + max(len(details) - 1, 0) * DETAIL_LH + PAD_B
    h = max(span, need)
    placed.append((first, last, col, title, details, cursor, h))
    cursor += h + GAP

for first, last, col, title, details, ytop, h in placed:
    ymid = ytop + h / 2
    x0, x1 = RAIL_X + RAIL_W, CARD_X
    xm = (x0 + x1) / 2
    for i in range(first, last + 1):
        cy = row_y(i) + ROW_H / 2
        a(f'<path d="M {x0} {cy} H {xm} V {ymid} H {x1}" fill="none" '
          f'stroke="{col}" stroke-width="1.6" opacity="0.55"/>')
    a(f'<circle cx="{x1}" cy="{ymid}" r="3.5" fill="{col}"/>')

    a(f'<rect x="{CARD_X}" y="{ytop}" width="{CARD_W}" height="{h}" rx="9" '
      f'fill="{CARD}" stroke="{LINE}"/>')
    a(f'<rect x="{CARD_X}" y="{ytop}" width="5" height="{h}" rx="2.5" fill="{col}"/>')
    a(f'<text x="{CARD_X+22}" y="{ytop+TITLE_DY}" font-size="16" font-weight="700" '
      f'fill="{col}">{esc(title)}</text>')
    for j, d in enumerate(details):
        a(f'<text x="{CARD_X+22}" y="{ytop+DETAIL_DY+j*DETAIL_LH}" font-size="13" '
          f'fill="{MUTED}" font-family={MONO!r}>{esc(d)}</text>')

CARDS_BOTTOM = cursor - GAP

# ---- debug header note --------------------------------------------------
ny = max(row_y(len(PINS)), CARDS_BOTTOM) + 20
a(f'<rect x="{RAIL_X}" y="{ny}" width="{RAIL_W}" height="52" rx="7" '
  f'fill="{CARD}" stroke="{LINE}" stroke-dasharray="4 3"/>')
a(f'<text x="{RAIL_X+18}" y="{ny+22}" font-size="14" font-weight="700" fill="{INK}">'
  f'P2 — TagConnect TC2030 (SWD)</text>')
a(f'<text x="{RAIL_X+18}" y="{ny+41}" font-size="12" fill="{MUTED}" font-family={MONO!r}>'
  f'AVDD · GND · SWDIO · SWCLK · VCC — non-standard pinout</text>')

# ---- conflict callout ---------------------------------------------------
cy0 = ny
a(f'<rect x="{CARD_X}" y="{cy0}" width="{CARD_W}" height="52" rx="9" '
  f'fill="{WARN_BG}" stroke="{WARN}"/>')
a(f'<rect x="{CARD_X}" y="{cy0}" width="5" height="52" rx="2.5" fill="{WARN}"/>')
a(f'<text x="{CARD_X+22}" y="{cy0+22}" font-size="14" font-weight="700" fill="{WARN}">'
  f'Unresolved: compatible "zephyr,w1-gpio" has no binding in NCS v2.6.1</text>')
a(f'<text x="{CARD_X+22}" y="{cy0+41}" font-size="12" fill="{WARN}" font-family={MONO!r}>'
  f'Only zephyr,w1-serial and the DS248x bridges ship, so the w1 node binds no driver.</text>')

a('</svg>')

out = "doc/ibks105_pinmap.svg"
open(out, "w", encoding="utf-8").write("\n".join(o) + "\n")
print("wrote", out)
