"""
Generates three real reference PDFs for the TRX Duo hardware integration
project, from the real findings already documented in wiring_plan.md /
protocol_notes.md (this script just formats them - it doesn't invent any
new facts). Re-run this after updating those files to regenerate the PDFs.

Requires: reportlab, pypdf (already installed under C:\\Python314).
Run with: C:\\Python314\\python.exe generate_pdfs.py
"""
import os
from reportlab.lib.pagesizes import letter, landscape
from reportlab.lib import colors
from reportlab.lib.units import inch
from reportlab.lib.styles import getSampleStyleSheet, ParagraphStyle
from reportlab.platypus import (
    SimpleDocTemplate, Paragraph, Spacer, Table, TableStyle, PageBreak, ListFlowable, ListItem
)
from reportlab.pdfgen import canvas
from reportlab.lib.enums import TA_LEFT

OUTDIR = os.path.dirname(os.path.abspath(__file__))

styles = getSampleStyleSheet()
styles.add(ParagraphStyle(name='H1', parent=styles['Heading1'], spaceBefore=14, spaceAfter=8))
styles.add(ParagraphStyle(name='H2', parent=styles['Heading2'], spaceBefore=12, spaceAfter=6, textColor=colors.HexColor('#1a3c6e')))
styles.add(ParagraphStyle(name='Body', parent=styles['Normal'], spaceBefore=2, spaceAfter=6, leading=14))
styles.add(ParagraphStyle(name='Small', parent=styles['Normal'], fontSize=8, leading=10, textColor=colors.HexColor('#444444')))
styles.add(ParagraphStyle(name='Warn', parent=styles['Normal'], spaceBefore=4, spaceAfter=6, leading=13, textColor=colors.HexColor('#8a1f11'), backColor=colors.HexColor('#fdecea')))
styles.add(ParagraphStyle(name='Cell', parent=styles['Normal'], fontSize=9, leading=11))

TABLE_HDR = colors.HexColor('#1a3c6e')
TABLE_ALT = colors.HexColor('#eef2f8')


def std_table(data, colWidths=None, header=True):
    t = Table(data, colWidths=colWidths, repeatRows=1 if header else 0)
    style = [
        ('GRID', (0, 0), (-1, -1), 0.5, colors.HexColor('#999999')),
        ('FONTSIZE', (0, 0), (-1, -1), 9),
        ('VALIGN', (0, 0), (-1, -1), 'MIDDLE'),
        ('LEFTPADDING', (0, 0), (-1, -1), 5),
        ('RIGHTPADDING', (0, 0), (-1, -1), 5),
        ('TOPPADDING', (0, 0), (-1, -1), 3),
        ('BOTTOMPADDING', (0, 0), (-1, -1), 3),
    ]
    if header:
        style += [
            ('BACKGROUND', (0, 0), (-1, 0), TABLE_HDR),
            ('TEXTCOLOR', (0, 0), (-1, 0), colors.white),
            ('FONTNAME', (0, 0), (-1, 0), 'Helvetica-Bold'),
        ]
        for r in range(1, len(data)):
            if r % 2 == 0:
                style.append(('BACKGROUND', (0, r), (-1, r), TABLE_ALT))
    t.setStyle(TableStyle(style))
    return t


# =====================================================================
# PDF 1: Plan going forward
# =====================================================================
def build_plan_pdf():
    path = os.path.join(OUTDIR, 'TRX_Duo_Plan_Going_Forward.pdf')
    doc = SimpleDocTemplate(path, pagesize=letter,
                             topMargin=0.7*inch, bottomMargin=0.7*inch,
                             leftMargin=0.7*inch, rightMargin=0.7*inch)
    s = []
    s.append(Paragraph('TRX Duo Second Radio &mdash; Plan Going Forward', styles['Title']))
    s.append(Paragraph('HL2 Controller CPP23 project &middot; Status as of 2026-09-08 &middot; Research complete, no app code written yet', styles['Small']))
    s.append(Spacer(1, 10))

    s.append(Paragraph('Real Scope', styles['H1']))
    s.append(Paragraph(
        'This is a complete second HF transceiver station build, not a small experiment: '
        'a TRX Duo main board plus a full accessory chain (RF switching board, TX low-pass '
        'filter, RX band-pass filter, a real power amplifier, and an SWR bridge). '
        '<b>The end goal is full TX+RX control of the whole station from this app.</b> '
        'RX-only-first is the safe build sequence given this project&rsquo;s own TX-safety '
        'discipline &mdash; not a scope limit.', styles['Body']))

    s.append(Paragraph('Standing Rule', styles['H1']))
    s.append(Paragraph(
        '<b>A full working Hermes Lite 2 (HL2) integration must always stay this app&rsquo;s '
        '#1 priority.</b> TRX Duo support must be additive-only &mdash; never a refactor of the '
        'existing HL2 RadioSession/protocol/TX-safety code, and never anything that adds risk '
        'to the HL2&rsquo;s own working, hardware-verified integration.', styles['Warn']))

    s.append(Paragraph('Component Inventory', styles['H1']))
    inv = [
        ['Component', 'Role', 'Source'],
        ['TRX Duo (Zynq 7010/7020)', 'Main SDR board — RX/TX + control', 'yupitek / elekitsorparts'],
        ['RF Switching Board', 'Central RX/TX router; LNA + BPF bypass; PTT-controlled antenna relay', '60dbm.com'],
        ['20W HF/6M LPF (10-band)', 'TX low-pass filter, harmonic removal', '60dbm.com'],
        ['HF RX BPF (9-band)', 'RX band-pass filter, front-end selectivity', '60dbm.com'],
        ['10W HF/6M PA, cased', 'TX power amplifier (broadband, no band-select)', '60dbm.com'],
        ['500W Tandem Match SWR bridge', 'Passive forward/reflected power sensing', '60dbm.com'],
    ]
    s.append(std_table(inv, colWidths=[1.9*inch, 3.1*inch, 1.5*inch]))
    s.append(Spacer(1, 10))

    s.append(Paragraph('Protocol Decision', styles['H1']))
    s.append(Paragraph(
        'The TRX Duo firmware (based on the open-source pavel-demin/red-pitaya-notes project, '
        'Franco Venturi&rsquo;s fork) can run either real Metis/OpenHPSDR <b>Protocol 1</b> '
        '(same wire format as the HL2) or a newer multi-DDC <b>Protocol 2</b>. '
        '<b>Protocol 2&rsquo;s genuinely RX-only server (sdr_receiver_hpsdr2_125M) is the '
        'confirmed target</b> for the RX-only-first build phase.', styles['Body']))

    s.append(Paragraph('Control-Bit Budget &mdash; Open Decision', styles['H1']))
    s.append(Paragraph(
        '<b>Correction found 2026-09-08:</b> the protocol&rsquo;s high-priority packet byte 1401 '
        'is documented as carrying 7 open-collector (OC) output bits, but the real server code '
        '(<font face="Courier">(b[1401] &amp; 0x1e) &lt;&lt; 3</font>) only drives 4 of them &mdash; '
        'OC1&ndash;4. The accessory chain needs 7 real control lines (4 shared band-select for the '
        'LPF+BPF, 3 independent for the switching board&rsquo;s PTT/LNA-bypass/BPF-bypass). '
        '<b>This does not fit in the stock firmware&rsquo;s 4 usable bits.</b>', styles['Warn']))

    s.append(Paragraph('Four real options, none chosen yet:', styles['Body']))
    opts = [
        'Firmware modification &mdash; extend the real server source to also decode bits 0&ndash;3 of byte 1401 (the FPGA fabric already wires 4 more bits that the code never uses). Requires rebuilding the actual embedded-Linux/FPGA image (Vivado toolchain) &mdash; a standalone project, not app-side work.',
        'Split control paths &mdash; keep the switching board&rsquo;s 3 lines off the OC byte; drive them via Port B&rsquo;s I2C/SPI pins instead (real pins exist; whether they&rsquo;re reachable over the network protocol at all, vs. Linux-side only, is not yet confirmed).',
        'Reduce scope &mdash; e.g. fix LNA-bypass or BPF-bypass to a manual jumper instead of software control, freeing a bit &mdash; doesn&rsquo;t cleanly work without further re-design.',
        'Re-verify against the real device &mdash; confirm the 0x1e mask really is what ships on the actual firmware image before designing around a hard 4-bit limit; a different firmware build could differ.',
    ]
    s.append(ListFlowable([ListItem(Paragraph(o, styles['Body'])) for o in opts], bulletType='1'))

    s.append(Paragraph('Immediate Next Steps', styles['H1']))
    steps = [
        'Decide the control-bit path (the four options above) before any OC-bit assignment is finalized.',
        'Power on the TRX Duo and check which firmware app it is actually running via its own web dashboard.',
        'Run this app&rsquo;s discovery code / a packet capture against the real unit to confirm the Protocol 2 findings (never yet live-verified).',
        'Confirm the LPF board&rsquo;s BCD logic-level jumper (5V vs 3.3V) &mdash; the BPF board clearly has one, the LPF datasheet text did not call it out as clearly.',
        'Choose SWR bridge voltage-divider resistor values once the station&rsquo;s real max TX power is decided.',
    ]
    s.append(ListFlowable([ListItem(Paragraph(o, styles['Body'])) for o in steps], bulletType='1'))

    s.append(Spacer(1, 14))
    s.append(Paragraph(
        'Full technical detail: docs/trx_duo/protocol_notes.md and docs/trx_duo/hardware/wiring_plan.md '
        '(in this project&rsquo;s git repository).', styles['Small']))

    doc.build(s)
    return path


# =====================================================================
# PDF 2: Wiring / block diagrams (drawn, not just text)
# =====================================================================
def draw_box(c, x, y, w, h, label, sublabel=None, fill=colors.HexColor('#eef2f8'), stroke=colors.HexColor('#1a3c6e')):
    c.setFillColor(fill)
    c.setStrokeColor(stroke)
    c.setLineWidth(1.4)
    c.roundRect(x, y, w, h, 6, fill=1, stroke=1)
    c.setFillColor(colors.black)
    c.setFont('Helvetica-Bold', 10)
    c.drawCentredString(x + w/2, y + h/2 + (4 if sublabel else 0), label)
    if sublabel:
        c.setFont('Helvetica', 7.5)
        c.drawCentredString(x + w/2, y + h/2 - 10, sublabel)


def arrow(c, x1, y1, x2, y2, label=None, dashed=False, color=colors.HexColor('#1a3c6e'), label_dy=4, label_frac=0.5):
    c.setStrokeColor(color)
    c.setLineWidth(1.6)
    if dashed:
        c.setDash(4, 3)
    else:
        c.setDash()
    c.line(x1, y1, x2, y2)
    # simple arrowhead
    import math
    ang = math.atan2(y2 - y1, x2 - x1)
    ah = 7
    c.setDash()
    c.line(x2, y2, x2 - ah*math.cos(ang - 0.4), y2 - ah*math.sin(ang - 0.4))
    c.line(x2, y2, x2 - ah*math.cos(ang + 0.4), y2 - ah*math.sin(ang + 0.4))
    if label:
        c.setFillColor(color)
        c.setFont('Helvetica-Oblique', 7.5)
        mx = x1 + (x2 - x1) * label_frac
        my = y1 + (y2 - y1) * label_frac
        c.drawCentredString(mx, my + label_dy, label)
    c.setDash()


def polyline(c, points, label=None, dashed=False, color=colors.HexColor('#1a3c6e'), label_pos=None):
    """Multi-segment line (list of (x,y)) with one arrowhead at the end - used to route
    around boxes instead of drawing straight through their label text. label_pos, if
    given, is an explicit (x, y) for the label - otherwise it's placed below the
    lowest point, which can land inside a box row for some routes; pass it explicitly
    whenever the route crosses a row of boxes."""
    c.setStrokeColor(color)
    c.setLineWidth(1.6)
    c.setDash((4, 3) if dashed else ())
    for (x1, y1), (x2, y2) in zip(points[:-1], points[1:]):
        c.line(x1, y1, x2, y2)
    import math
    (x1, y1), (x2, y2) = points[-2], points[-1]
    ang = math.atan2(y2 - y1, x2 - x1)
    ah = 7
    c.setDash(())
    c.line(x2, y2, x2 - ah*math.cos(ang - 0.4), y2 - ah*math.sin(ang - 0.4))
    c.line(x2, y2, x2 - ah*math.cos(ang + 0.4), y2 - ah*math.sin(ang + 0.4))
    if label:
        c.setFillColor(color)
        c.setFont('Helvetica-Oblique', 7.5)
        if label_pos:
            mx, my = label_pos
        else:
            mx = sum(p[0] for p in points) / len(points)
            my = min(p[1] for p in points) - 10
        lines = label.split('\n')
        # center the whole stack vertically around my
        top = my + (len(lines) - 1) * 4.5
        for i, ln in enumerate(lines):
            c.drawCentredString(mx, top - i * 9, ln)
    c.setDash(())


def build_diagrams_pdf():
    path = os.path.join(OUTDIR, 'TRX_Duo_Wiring_Diagrams.pdf')
    c = canvas.Canvas(path, pagesize=landscape(letter))
    W, H = landscape(letter)

    # ---------------- Page 1: RF signal flow ----------------
    c.setFont('Helvetica-Bold', 15)
    c.drawString(0.5*inch, H - 0.6*inch, 'TRX Duo Station \u2014 RF Signal Flow (all connectors SMA female unless noted)')
    c.setFont('Helvetica', 8.5)
    c.drawString(0.5*inch, H - 0.8*inch, 'Real signal path per the RF Switching Board\u2019s own product description \u2014 see wiring_plan.md for sourcing')

    bw, bh = 1.55*inch, 0.85*inch
    y_rx = H - 3.1*inch
    y_tx = H - 5.6*inch

    # RX row
    x = 0.5*inch
    draw_box(c, x, y_rx, bw, bh, 'ANTENNA')
    x2 = x + bw + 0.55*inch
    draw_box(c, x2, y_rx, bw, bh, 'RF Switching', 'ANT in (SMA)')
    arrow(c, x + bw, y_rx + bh/2, x2, y_rx + bh/2, 'ANT (SMA)')

    x3 = x2 + bw + 0.55*inch
    draw_box(c, x3, y_rx, bw, bh, 'BPF 9-Band', 'bypassable')
    # BPF_in (above centerline) / BPF_out (below) - labels sit right at each
    # arrow's own start so they never sit under the other arrow's midpoint
    arrow(c, x2 + bw, y_rx + bh*0.72, x3, y_rx + bh*0.72, 'BPF_in', label_frac=0.18, label_dy=7)
    arrow(c, x3, y_rx + bh*0.28, x2 + bw, y_rx + bh*0.28, 'BPF_out', label_frac=0.18, label_dy=-11)

    x4 = x3 + bw + 0.55*inch
    draw_box(c, x4, y_rx, bw, bh, 'Onboard LNA', 'bypassable')
    arrow(c, x3 + bw, y_rx + bh/2, x4, y_rx + bh/2)

    x5 = x4 + bw + 0.55*inch
    draw_box(c, x5, y_rx, bw, bh, 'TRX Duo', 'RX SMA in')
    arrow(c, x4 + bw, y_rx + bh/2, x5, y_rx + bh/2, 'LNA_out')

    # BPF/LNA bypass note routed BELOW the row (clear of all box text)
    by = y_rx - 0.42*inch
    polyline(c, [(x2 + bw/2, y_rx), (x2 + bw/2, by), (x4 + bw/2, by), (x4 + bw/2, y_rx)],
             'RF Switching board can route straight to LNA, bypassing BPF (BPF-OFF)', dashed=True)

    c.setFont('Helvetica-Bold', 10)
    c.setFillColor(colors.HexColor('#1a3c6e'))
    c.drawString(0.5*inch, y_rx + bh + 0.25*inch, 'RECEIVE PATH')

    # TX row
    x = 0.5*inch
    draw_box(c, x, y_tx, bw, bh, 'TRX Duo', 'TX SMA out')
    x2 = x + bw + 0.55*inch
    draw_box(c, x2, y_tx, bw, bh, '10W PA', 'broadband, PTT in')
    arrow(c, x + bw, y_tx + bh/2, x2, y_tx + bh/2, 'Ampl_in')

    x3 = x2 + bw + 0.55*inch
    draw_box(c, x3, y_tx, bw, bh, '20W LPF', '10-band select')
    arrow(c, x2 + bw, y_tx + bh/2, x3, y_tx + bh/2, 'Ampl_out', label_dy=7)

    x4 = x3 + bw + 0.55*inch
    draw_box(c, x4, y_tx, bw, bh, 'SWR Bridge', 'inline, passive')
    arrow(c, x3 + bw, y_tx + bh/2, x4, y_tx + bh/2, 'LPF OUT')

    x5 = x4 + bw + 0.55*inch
    draw_box(c, x5, y_tx, bw, bh, 'RF Switching', 'Tuner_in (SMA)')
    arrow(c, x4 + bw, y_tx + bh/2, x5, y_tx + bh/2)

    c.setFont('Helvetica-Bold', 10)
    c.setFillColor(colors.HexColor('#1a3c6e'))
    c.drawString(0.5*inch, y_tx + bh + 0.25*inch, 'TRANSMIT PATH')

    # PTT routes TX back up to the SAME "RF Switching" box in the RX row -
    # routed down the right margin, clear of every box in between. Label
    # placed explicitly in the blank gap between the two rows (near the
    # vertical segment) so it can't land on top of any box text.
    rightx = x5 + bw + 0.35*inch
    polyline(c, [(x5 + bw, y_tx + bh*0.75), (rightx, y_tx + bh*0.75),
                 (rightx, y_rx + bh*0.25), (x2 + bw, y_rx + bh*0.25)],
             'PTT (UPR_1):\nroutes TX to ANT,\nRX off', dashed=True,
             color=colors.HexColor('#8a1f11'),
             label_pos=(rightx - 0.55*inch, (y_rx + y_tx + bh) / 2))

    c.setFillColor(colors.HexColor('#8a1f11'))
    c.setFont('Helvetica-Oblique', 8)
    c.drawString(0.5*inch, 0.55*inch,
                 'SWR bridge insertion point (between PA/LPF vs. LPF/switching-board) is a physical wiring choice, not fixed by any datasheet \u2014 shown here between LPF and switching board.')
    c.drawString(0.5*inch, 0.38*inch,
                 'All RX/TX/BPF/LPF connectors are SMA female, 50\u03a9, per each board\u2019s own datasheet. See wiring_plan.md for the exact source citations.')
    c.showPage()

    # ---------------- Page 2: Control signal diagram ----------------
    c.setFont('Helvetica-Bold', 15)
    c.drawString(0.5*inch, H - 0.6*inch, 'TRX Duo Station \u2014 Control Signal Diagram (OC bits + switching board)')
    c.setFont('Helvetica', 8.5)
    c.drawString(0.5*inch, H - 0.8*inch, 'CORRECTED 2026-09-08: only OC1\u20134 are real/usable in stock firmware \u2014 see plan PDF for the 4 unresolved options')

    cx = 1.0*inch
    cy = H - 2.2*inch
    draw_box(c, cx, cy, 1.9*inch, 0.7*inch, 'TRX Duo', 'Port A pins 11/13/15/17')
    labels = ['OC1 (DIO4_P)', 'OC2 (DIO5_P)', 'OC3 (DIO6_P)', 'OC4 (DIO7_P)']
    lx = cx + 2.4*inch
    ly = cy + 0.55*inch
    for i, lab in enumerate(labels):
        yy = ly - i * 0.28*inch
        arrow(c, cx + 1.9*inch, cy + 0.35*inch, lx, yy, )
        c.setFont('Helvetica', 8)
        c.setFillColor(colors.black)
        c.drawString(lx + 4, yy - 3, lab)

    busx = lx + 1.6*inch
    draw_box(c, busx, cy - 0.1*inch, 1.7*inch, 0.9*inch, 'Shared 4-bit', 'band-select bus')
    for i in range(4):
        yy = ly - i * 0.28*inch
        c.setStrokeColor(colors.HexColor('#1a3c6e'))
        c.line(lx + 1.3*inch, yy, busx, cy + 0.35*inch)

    bx2 = busx + 2.1*inch
    draw_box(c, bx2, cy + 0.5*inch, 1.7*inch, 0.7*inch, 'LPF board', '4-pin, own truth table')
    draw_box(c, bx2, cy - 0.7*inch, 1.7*inch, 0.7*inch, 'BPF board', '4-pin, DIFFERENT truth table')
    arrow(c, busx + 1.7*inch, cy + 0.55*inch, bx2, cy + 0.85*inch)
    arrow(c, busx + 1.7*inch, cy + 0.35*inch, bx2, cy - 0.35*inch)

    # switching board - unresolved
    sy = cy - 2.2*inch
    draw_box(c, cx, sy, 1.9*inch, 0.7*inch, 'RF Switching Bd', 'PTT / LNA-byp / BPF-byp')
    c.setFillColor(colors.HexColor('#8a1f11'))
    c.setFont('Helvetica-BoldOblique', 9)
    c.drawString(cx + 2.1*inch, sy + 0.5*inch, 'NEEDS 3 MORE CONTROL LINES \u2014')
    c.drawString(cx + 2.1*inch, sy + 0.33*inch, 'not available on the OC byte in stock firmware.')
    c.drawString(cx + 2.1*inch, sy + 0.16*inch, 'See "4 real options" in the plan PDF before wiring this.')

    c.showPage()
    c.save()
    return path


# =====================================================================
# PDF 3: Pinout / control-signal reference tables
# =====================================================================
def build_pinout_pdf():
    path = os.path.join(OUTDIR, 'TRX_Duo_Pinout_Reference.pdf')
    doc = SimpleDocTemplate(path, pagesize=letter,
                             topMargin=0.6*inch, bottomMargin=0.6*inch,
                             leftMargin=0.6*inch, rightMargin=0.6*inch)
    s = []
    s.append(Paragraph('TRX Duo &mdash; Pinout &amp; Control-Signal Reference', styles['Title']))
    s.append(Paragraph(
        'Real, source-verified pinouts. Port A confirmed against TWO independent sources '
        '(the firmware&rsquo;s own FPGA .xdc constraint files and the vendor&rsquo;s connector '
        'guide) &mdash; they match exactly.', styles['Small']))
    s.append(Spacer(1, 8))

    s.append(Paragraph('Port A &mdash; Differential Digital I/O (8 channels, 3.3V logic)', styles['H2']))
    porta = [['Pin', 'Signal', 'FPGA pin', 'Notes'],
             ['1, 2', '3V3', '\u2014', ''],
             ['3 / 4', 'DIO0_P / DIO0_N', 'G17 / G18', 'EXT TRIG on DIO0_P'],
             ['5 / 6', 'DIO1_P / DIO1_N', 'H16 / H17', ''],
             ['7 / 8', 'DIO2_P / DIO2_N', 'J18 / H18', ''],
             ['9 / 10', 'DIO3_P / DIO3_N', 'K17 / K18', ''],
             ['11 / 12', 'DIO4_P / DIO4_N', 'L14 / L15', 'P = OC1 (Protocol 2, current server)'],
             ['13 / 14', 'DIO5_P / DIO5_N', 'L16 / L17', 'P = OC2'],
             ['15 / 16', 'DIO6_P / DIO6_N', 'K16 / J16', 'P = OC3'],
             ['17 / 18', 'DIO7_P / DIO7_N', 'M14 / M15', 'P = OC4'],
             ['19, 20', 'GND', '\u2014', '']]
    s.append(std_table(porta, colWidths=[0.8*inch, 1.6*inch, 1.3*inch, 2.8*inch]))
    s.append(Paragraph(
        'Protocol 1\u2019s own firmware instead uses the N-side of DIO4\u20137 for its 4-bit ALEX '
        'output. Whichever protocol variant actually runs determines which side (P or N) carries '
        'the OC bus \u2014 confirm before wiring.', styles['Small']))
    s.append(Spacer(1, 10))

    s.append(Paragraph('Port B &mdash; SPI / UART / I2C / Analog (3.3V logic unless noted)', styles['H2']))
    portb = [['Pin', 'Signal', 'Range/Notes'],
             ['1, 2', '5V', ''],
             ['3\u20136', 'SPI (MOSI/MISO/SCK/CS#)', '3.3V'],
             ['7, 8', 'UART (TX/RX)', '3.3V'],
             ['9, 10', 'I2C (SCL/SDA)', '3.3V'],
             ['11, 12', 'GND', ''],
             ['13\u201316', 'Analog Input 0\u20133', '0\u20133.3V \u2014 candidate for SWR bridge sense lines (needs voltage divider)'],
             ['17\u201320', 'Analog Output 0\u20133', '0\u20131.8V']]
    s.append(std_table(portb, colWidths=[0.8*inch, 2.2*inch, 3.5*inch]))
    s.append(PageBreak())

    s.append(Paragraph('LPF Board (20W HF/6M, 10-band) &mdash; 4-pin binary band select', styles['H2']))
    s.append(Paragraph('3.3V/5V tolerant, real CD4028BM BCD-to-decimal decoder on board. Separate 3-pin power connector: +5V/GND/GND.', styles['Small']))
    lpf = [['Band (MHz)', 'Pin 1', 'Pin 2', 'Pin 3', 'Pin 4'],
           ['1.8', '0', '0', '0', '0'], ['3.5', '1', '0', '0', '0'], ['7', '0', '1', '0', '0'],
           ['10', '1', '1', '0', '0'], ['14', '0', '0', '1', '0'], ['18', '1', '0', '1', '0'],
           ['21', '0', '1', '1', '0'], ['24', '1', '1', '1', '0'], ['28', '0', '0', '0', '1'],
           ['50', '1', '0', '0', '1']]
    s.append(std_table(lpf, colWidths=[1.3*inch]*5))
    s.append(Spacer(1, 12))

    s.append(Paragraph('BPF Board (RX, 9-band) &mdash; 4-pin binary band select', styles['H2']))
    s.append(Paragraph('<b>DIFFERENT encoding than the LPF above despite the same connector shape</b> &mdash; do not assume they match. Same separate 3-pin power connector.', styles['Warn']))
    bpf = [['Band (MHz)', 'Pin 1', 'Pin 2', 'Pin 3', 'Pin 4'],
           ['1.8', '1', '0', '0', '0'], ['3.5', '0', '1', '0', '0'], ['7', '1', '1', '0', '0'],
           ['10', '0', '0', '1', '0'], ['14', '1', '0', '1', '0'], ['18', '0', '1', '1', '0'],
           ['21', '1', '1', '1', '0'], ['24', '0', '0', '0', '1'], ['28', '1', '0', '0', '1']]
    s.append(std_table(bpf, colWidths=[1.3*inch]*5))
    s.append(Paragraph('No 50 MHz row \u2014 this board only covers 1.8\u201328 MHz.', styles['Small']))
    s.append(Spacer(1, 12))

    s.append(Paragraph('RF Switching Board &mdash; 3 independent control lines', styles['H2']))
    s.append(Paragraph('4-pin PLS-04 connector, 3.3V tolerant: pin 1 = +5V, pins 2/3/4 = UPR_1/UPR_2/UPR_3 (real schematic-confirmed, each through its own transistor buffer/relay driver).', styles['Body']))
    sw = [['Line', 'Function'],
          ['UPR_1 (PTT)', 'Turns off RX path, routes TX path to antenna'],
          ['UPR_2 (LNA)', 'LNA-OFF bypasses the onboard LNA'],
          ['UPR_3 (BPF)', 'BPF-OFF bypasses the external BPF board']]
    s.append(std_table(sw, colWidths=[1.8*inch, 4.5*inch]))
    s.append(Spacer(1, 10))

    s.append(Paragraph('10W PA', styles['H2']))
    s.append(Paragraph('Single PTT line, jumper-selectable GND-active or +(5\u201312)V-active. No band-select needed (broadband 0.5\u201355 MHz). Internal RX bypass relay.', styles['Body']))

    s.append(Paragraph('SWR Bridge', styles['H2']))
    s.append(Paragraph('Passive tandem-match coupler, no digital control. ~7V DC forward-power output at 500W (26dB coupling) \u2014 exceeds Port B\u2019s 0\u20133.3V analog-in range, needs a voltage divider (values not yet chosen).', styles['Body']))

    doc.build(s)
    return path


if __name__ == '__main__':
    p1 = build_plan_pdf()
    p2 = build_diagrams_pdf()
    p3 = build_pinout_pdf()
    print('Generated:')
    for p in (p1, p2, p3):
        print(' -', p)
