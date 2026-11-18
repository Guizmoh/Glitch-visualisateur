#!/usr/bin/env python3
"""make_skin.py - écrit l'écran tactile MPC de l'Atelier Rythme.

Produit dans <out>/ :
  TUI.json        les pages (GRILLE, REGLAGES, MIX), au format « scripted UI » de la MPC
  Q-Links.json    ce que font les 16 potentiomètres sur chaque page
  img/*.png       les cases de la grille et les boutons
et, avec --preview, un aperçu HTML approximatif de chaque page (pour les captures d'écran).

Usage : python3 tools/make_skin.py --params build/params.json --out "dist/.../Plugin Skins" [--preview build/preview.html]
(params.json vient de « host_sim <plugin.so> dump »)
"""
import argparse, json, os, struct, zlib

# ---------------------------------------------------------------- couleurs (ardoise + bleu, comme l'appli web)
BG, BAR, PANEL = "ff141a22", "ff1b232e", "ff212b38"
TEXT, MUTED, ACCENT = "ffe8eef6", "ff8b98aa", "ff4d8dff"

# ---------------------------------------------------------------- JSON avec clés dupliquées (exigées par la MPC)
class O(list):
    """Objet JSON ordonné qui accepte deux fois la même clé."""
    def __init__(self, *pairs): super().__init__(pairs)

def dump(v, ind=0):
    sp = "  " * ind
    if isinstance(v, O):
        if not v: return "{}"
        inner = ",\n".join(f'{sp}  {json.dumps(k)}: {dump(x, ind + 1)}' for k, x in v)
        return "{\n" + inner + "\n" + sp + "}"
    if isinstance(v, dict): return dump(O(*v.items()), ind)
    if isinstance(v, list):
        if not v: return "[]"
        if all(isinstance(x, (int, float, str)) for x in v): return "[" + ", ".join(json.dumps(x) for x in v) + "]"
        return "[\n" + ",\n".join(sp + "  " + dump(x, ind + 1) for x in v) + "\n" + sp + "]"
    return json.dumps(v, ensure_ascii=False)

# ---------------------------------------------------------------- briques
def img(colour="0", image=""): return O(("version", 1), ("colour", colour), ("image", image))
def bg(colour="0"): return O(("version", 1), ("focussed", img(colour)), ("unfocussed", img(colour)))
def remap(**m): return O(("version", 1), ("map", [O(("key", k), ("value", v)) for k, v in m.items()]))
def bounds(rect, focus="No", invalid="Show", when="Always", extra=None):
    b = O(("version", 2 if extra else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", invalid),
          ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", rect))
    if extra: b.append(("additionalInvalidatingHandles", extra))
    return b
def entry(name, typ, data, rect, handle=None, **kw):
    return O(("version", 2), ("componentData", O(("version", 1), ("name", name), ("type", typ), ("data", data))),
             ("handle remapping", remap(Data=handle) if handle else remap()), ("bounds", bounds(rect, **kw)))
def action(on, handler, handle="Data", extra=""):
    return O(("version", 1), ("onAction", on), ("handler", handler), ("handleName", handle), ("additionalData", extra))
def component(children, actions=(), colour="0", ignore=False):
    return O(("version", 2), ("actions", list(actions)), ("backgroundData", bg(colour)), ("ignoreMousePresses", ignore),
             ("disableCoarseDataWheel", False), ("componentsData", children))
def font(h, style="Regular", name="Titillium Web"): return O(("version", 1), ("name", name), ("style", style), ("height", float(h)))
def tstyle(h, colour=TEXT, style="Regular", just="left verticallyCentred", case="Original"):
    return O(("version", 1), ("font", font(h, style)), ("colour", colour), ("justification", just), ("case", case))
def label(kind, h, colour=TEXT, style="Regular", just="left verticallyCentred", case="Original", text=None, handle="Data"):
    d = O(("version", 1), ("textStyle", tstyle(h, colour, style, just, case)), ("type", kind), ("handleName", "Invalid" if kind == "Text" else handle))
    if kind == "Text": d.append(("text", text))
    return d
def focus_ring(w, h): return entry("focus", "Focus", O(("version", 1), ("backgroundColour", "19ffffff"), ("outlineColour", ACCENT), ("backgroundInset", 4.0), ("outlineThickness", 2.0)), f"0 0 {w} {h}", when="WhenFocussed")
def button(on, off, handle):
    return O(("version", 2), ("onImage", on), ("offImage", off), ("buttonId", 1), ("numButtonsInGroup", 1), ("handleName", handle), ("gestureBehaviour", "Instant"))

SLOT_W, SLOT_H = 278, 107
def slot_component(overlay):
    acts = [action("Mouse Down", "Q-Link"), action("Double Click", "Show Overlay", extra=overlay), action("Enter Pressed", "Show Overlay", extra=overlay)]
    kids = [focus_ring(SLOT_W, SLOT_H), entry("slider", "Slider", O(("version", 1), ("handleName", "Data")), "15 15 248 77")]
    return component(kids, acts, colour=PANEL)

def overlay_component(kind):
    if kind == "knob":
        data = O(("version", 2), ("version", 1), ("actions", [action("Focus Lost", "Focus Lost", "Focus Lost")]),
                 ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Unipolar"), ("showMinusSign", True), ("handleName", "Data"))
        typ = "KnobOverlay"
    else:
        data = O(("version", 1), ("version", 1), ("actions", [action("Focus Lost", "Focus Lost", "Focus Lost")]), ("withNumbers", False), ("handleName", "Data"))
        typ = "MenuOverlay"
    return component([entry("overlay", typ, data, "0 0 1280 800", focus="Yes")], ignore=True)

def tab(name, key, children, qbounds):
    return O(("version", 1), ("tabName", name), ("fnKeyIndex", key), ("fnKeySubIndex", 0),
             ("componentDefinition", component(children, colour=BG)), ("qlinkBoundsData", qbounds))

# ---------------------------------------------------------------- PNG (sans dépendance)
def png(path, w, h, pixel):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w): raw.extend(pixel(x, y))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f: f.write(data)

def rounded(w, h, r, fill, border=None, bw=0):
    """pixel(x,y) d'un rectangle arrondi anti-aliasé ; couleurs (r,g,b,a)."""
    def cov(x, y, inset):
        # distance signée au bord du rectangle arrondi réduit de `inset`
        rr = max(0.0, r - inset); cx = min(max(x + 0.5, inset + rr), w - inset - rr); cy = min(max(y + 0.5, inset + rr), h - inset - rr)
        d = ((x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2) ** 0.5 - rr
        if x + 0.5 < inset or x + 0.5 > w - inset or y + 0.5 < inset or y + 0.5 > h - inset:
            d = max(d, 0.5)
        return max(0.0, min(1.0, 0.5 - d))
    def px(x, y):
        a_out = cov(x, y, 0.5)
        if border and bw:
            a_in = cov(x, y, 0.5 + bw)
            col = [fill[i] * a_in + border[i] * (1 - a_in) for i in range(3)]
            al = (fill[3] * a_in + border[3] * (1 - a_in)) * a_out
        else:
            col = fill[:3]; al = fill[3] * a_out
        return bytes([int(col[0]), int(col[1]), int(col[2]), int(round(al))])
    return px

def hexrgba(s, a=255): return (int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16), a)

# ---------------------------------------------------------------- mise en page
TS_GROUP_STARTS = {0: (16, {0, 4, 8, 12}), 1: (14, {0, 4, 8}), 2: (12, {0, 4, 8}), 3: (12, {0, 6}), 4: (12, {0, 3, 6, 9})}
TRACKS = ["KICK", "CAISSE", "CLAP", "CHARLEY", "OUVERT", "RIM", "TOMS", "PERCU"]
TRACK_COL = ["f97362", "f5b041", "f7dc6f", "58d68d", "48c9b0", "5dade2", "a569bd", "ec7fa9"]
CELL_W, CELL_H, CELL_X0, CELL_DX, ROW_Y0, ROW_DY = 64, 52, 150, 70, 58, 60
ACT_Y, ACT_W, ACT_H = 548, 118, 66

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--params", required=True); ap.add_argument("--out", required=True); ap.add_argument("--preview")
    a = ap.parse_args()
    P = json.load(open(a.params))["params"]
    idx = {p["name"]: p["index"] for p in P}
    def H(name): return f"Parameter {idx[name]}"
    os.makedirs(os.path.join(a.out, "img"), exist_ok=True)

    # images
    off, offa = hexrgba("263142"), hexrgba("33415a")
    on, ona = hexrgba("3b82f6"), hexrgba("7cb0ff")
    for n, f in (("cell_off", off), ("cell_off_beat", offa), ("cell_on", on), ("cell_on_beat", ona)):
        png(os.path.join(a.out, "img", n + ".png"), CELL_W, CELL_H, rounded(CELL_W, CELL_H, 9, f))
    png(os.path.join(a.out, "img", "btn_off.png"), ACT_W, ACT_H, rounded(ACT_W, ACT_H, 12, (0, 0, 0, 0), hexrgba("4d8dff"), 2))
    png(os.path.join(a.out, "img", "btn_on.png"), ACT_W, ACT_H, rounded(ACT_W, ACT_H, 12, hexrgba("3b82f6", 150), hexrgba("9cc2ff"), 3))

    tsIdx = idx["Mesure"]
    preview = {"GRILLE": [], "REGLAGES": [], "MIX": []}

    # ---------- page 1 : GRILLE
    g = []
    g.append(entry("bar", "Image", O(("version", 2), ("imageType", "Regular"), ("colour", BAR), ("image", "")), "0 0 1280 50"))
    g.append(entry("info", "Label", label("Value", 28, TEXT, "SemiBold"), "20 0 720 50", handle=H("Info")))
    for i, (nm, x, w) in enumerate((("Coherence", 760, 250), ("Vue mesure", 1030, 230))):
        g.append(entry(nm + " n", "Label", label("Name", 20, MUTED, case="Upper Case"), f"{x} 0 {w - 90} 50", handle=H(nm)))
        g.append(entry(nm + " v", "Label", label("Value", 26, ACCENT, "SemiBold", "right verticallyCentred"), f"{x + w - 110} 0 100 50", handle=H(nm)))
    preview["GRILLE"].append(("bar", 0, 0, 1280, 50))
    preview["GRILLE"].append(("text", 20, 0, 720, 50, "A - Boom bap - 4/4 - 2 mes.", 28, TEXT))
    preview["GRILLE"].append(("text", 760, 0, 160, 50, "COHERENCE", 20, MUTED)); preview["GRILLE"].append(("text", 900, 0, 100, 50, "96 %", 26, ACCENT, "right"))
    preview["GRILLE"].append(("text", 1030, 0, 140, 50, "VUE MESURE", 20, MUTED)); preview["GRILLE"].append(("text", 1150, 0, 100, 50, "Mes. 1", 26, ACCENT, "right"))
    demo = {0: "x...x.....x.....", 1: "....x.......x...", 2: "............x...", 3: "x.x.x.x.x.x.xxx.", 4: "..............x.", 5: ".......x........", 6: "................", 7: "...x......x....."}
    for t in range(8):
        y = ROW_Y0 + t * ROW_DY
        g.append(entry(TRACKS[t], "Label", label("Text", 22, "ff" + TRACK_COL[t], "SemiBold", text=TRACKS[t]), f"18 {y} 125 {CELL_H}"))
        preview["GRILLE"].append(("text", 18, y, 125, CELL_H, TRACKS[t], 22, "ff" + TRACK_COL[t]))
        for s in range(16):
            # état de la case selon la mesure : cachée, temps fort, ou normale
            states = {}
            for ti, (n, starts) in TS_GROUP_STARTS.items():
                if s < n: states.setdefault(s in starts, []).append(ti)
            x = CELL_X0 + s * CELL_DX
            for beat, tss in states.items():
                runs, run = [], [tss[0]]
                for ti in tss[1:]:
                    if ti == run[-1] + 1: run.append(ti)
                    else: runs.append(run); run = [ti]
                runs.append(run)
                for r in runs:
                    cond = None if len(tss) == 5 else [f"RangedEnabling/{r[0]}/{r[-1]}/5/Parameter {tsIdx}"]
                    sfx = "_beat" if beat else ""
                    g.append(entry(f"{TRACKS[t]} {s + 1}", "Button", button(f"img/cell_on{sfx}.png", f"img/cell_off{sfx}.png", "Data"),
                                   f"{x} {y} {CELL_W} {CELL_H}", handle=H(f"{['Kick','Caisse','Clap','Charley','Ouvert','Rim','Toms','Percu'][t]} {s + 1}"),
                                   focus="No", invalid="Hide", extra=cond))
            hit = demo[t][s] == "x"
            preview["GRILLE"].append(("cell", x, y, CELL_W, CELL_H, hit, s % 4 == 0))
    acts = [("Nouveau", "NOUVEAU"), ("Muter", "MUTER"), ("Fill", "FILL"), ("Ghost notes", "GHOST"), ("Syncoper", "SYNCOPER"),
            ("Simplifier", "SIMPLIFIER"), ("Coherent", "COHERENT"), ("Varier", "VARIER"), ("Copier", "COPIER >"), ("Export MIDI", "MIDI")]
    for i, (nm, txt) in enumerate(acts):
        x = 18 + i * (ACT_W + 7)
        g.append(entry(nm + " t", "Label", label("Text", 20, TEXT, "SemiBold", "horizontallyCentred verticallyCentred", text=txt), f"{x} {ACT_Y} {ACT_W} {ACT_H}"))
        g.append(entry(nm, "Button", button("img/btn_on.png", "img/btn_off.png", "Data"), f"{x} {ACT_Y} {ACT_W} {ACT_H}", handle=H(nm), invalid="Hide"))
        preview["GRILLE"].append(("btn", x, ACT_Y, ACT_W, ACT_H, txt))

    # ---------- pages 2 et 3 : grilles 4 x 4 de curseurs
    XS, YS = (23, 343, 663, 983), (45, 196, 346, 497)
    choice_like = {p["name"] for p in P if p["kind"] in ("choice", "bool")}
    def slots(layout, page):
        kids = []
        for r, row in enumerate(layout):
            for c, nm in enumerate(row):
                if not nm: continue
                typ = "choiceWithFocus" if nm in choice_like else "sliderWithFocus"
                kids.append(entry(nm, typ, O(("version", 1), ("handleName", "Data")), f"{XS[c]} {YS[r]} {SLOT_W} {SLOT_H}", handle=H(nm), focus="Yes", invalid="Hide"))
                p = P[idx[nm]]
                preview[page].append(("slot", XS[c], YS[r], SLOT_W, SLOT_H, nm.upper(), p["display"] + (" " + p["label"] if p["label"] else ""), p["default"]))
        return kids
    def qlinks(layout):
        q = {f"Q-Link {i}": -1 for i in range(1, 17)}
        for r, row in enumerate(layout):
            for c, nm in enumerate(row):
                if nm: q[f"Q-Link {13 + c - 4 * r}"] = idx[nm]
        return O(*sorted(q.items(), key=lambda kv: int(kv[0].split()[1])))

    L2 = [["Style", "Originalite", "Kit", "Volume"],
          ["Mesure", "Complexite", "Percu", "Lecture"],
          ["Longueur", "Swing", "Vue mesure", "Notes MIDI"],
          ["Pattern", "Humain", "Lo-fi", None]]
    L3 = [["Niv. Kick", "Niv. Caisse", "Niv. Clap", "Niv. Charley"],
          ["Niv. Ouvert", "Niv. Rim", "Niv. Toms", "Niv. Percu"],
          ["Muet Kick", "Muet Caisse", "Muet Clap", "Muet Charley"],
          ["Muet Ouvert", "Muet Rim", "Muet Toms", "Muet Percu"]]
    colq = ["38 0 248 624", "358 0 248 624", "678 0 248 624", "998 0 248 624"]
    rowq = ["8 30 1264 137", "8 181 1264 137", "8 331 1264 137", "8 482 1264 137"]
    tabs = [tab("GRILLE", 0, g, []), tab("REGLAGES", 1, slots(L2, "REGLAGES"), colq), tab("MIX", 2, slots(L3, "MIX"), rowq)]

    # la grille : les potards règlent les paramètres principaux
    LG = [["Style", "Originalite", "Kit", "Volume"], ["Mesure", "Complexite", "Percu", None], ["Longueur", "Swing", "Vue mesure", None], ["Pattern", "Humain", None, None]]

    defs = [O(("key", "sliderWithFocus"), ("value", slot_component("knob overlay"))),
            O(("key", "choiceWithFocus"), ("value", slot_component("menu overlay"))),
            O(("key", "knob overlay"), ("value", overlay_component("knob"))),
            O(("key", "menu overlay"), ("value", overlay_component("menu")))]
    repl = [O(("key", f"Parameter {p['index']}"), ("value", p["choices"])) for p in P if p["kind"] in ("choice", "bool") and p["choices"]]
    tui = O(("pageData", O(("version", 1),
                           ("componentDefinitions", O(("version", 2), ("importFiles", []), ("localComponentDefinitions", defs))),
                           ("replacementStrings", repl),
                           ("info", O(("version", 1), ("type", "CompleteDescription"))),
                           ("tabs", tabs))))
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8") as f: f.write(dump(tui) + "\n")

    ql = O(("version", 4), ("info", O(("version", 1), ("type", "CompleteDescription"))),
           ("Screen Mode Q-Links", O(("version", 4), ("map", [
               O(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qlinks(LG))),
               O(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qlinks(L2))),
               O(("Tab", 3), ("SubTab", 1), ("Bank Direction", "RowTopDown"), ("Q-Links", qlinks(L3)))]))),
           ("Program Mode Q-Links", qlinks(LG)))
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8") as f: f.write(dump(ql) + "\n")
    print(f"TUI.json : {len(tabs)} pages, {sum(len(t[4][1][5][1]) for t in tabs)} éléments ; Q-Links.json ; {len(os.listdir(os.path.join(a.out, 'img')))} images")

    if a.preview: write_preview(a.preview, preview, os.path.join(a.out, "img"))

# ---------------------------------------------------------------- aperçu HTML (approximation de l'écran 1280 x 800)
def css(c): return f"#{c[2:]}" if len(c) == 8 else c
def write_preview(path, pages, imgdir):
    import base64
    def b64(n): return "data:image/png;base64," + base64.b64encode(open(os.path.join(imgdir, n), "rb").read()).decode()
    out = ['<!doctype html><meta charset="utf-8"><style>body{margin:0;background:#000;font-family:"Titillium Web",Arial,sans-serif}'
           '.scr{position:relative;width:1280px;height:800px;background:#0b0f14;margin:0 0 20px;overflow:hidden}'
           '.hdr{position:absolute;left:0;top:0;width:1280px;height:110px;background:#0f141b;color:#8b98aa;font-size:22px;display:flex;align-items:center;padding-left:24px;box-sizing:border-box;gap:18px}'
           '.hdr b{color:#e8eef6;font-size:26px}.tab{position:absolute;left:0;top:110px;width:1280px;height:628px;background:%s}'
           '.ft{position:absolute;left:0;bottom:0;width:1280px;height:62px;display:flex;background:#0f141b}'
           '.ft div{flex:1;color:#8b98aa;font-size:20px;display:flex;align-items:center;justify-content:center;border-right:1px solid #1e2733}'
           '.ft .on{color:#fff;background:#1b2a44;border-top:3px solid #4d8dff}.a{position:absolute;box-sizing:border-box}</style>' % css(BG)]
    names = list(pages)
    for name in names:
        out.append(f'<div class="scr" id="{name}"><div class="hdr"><b>Atelier Rythme</b> Atelier · Program 1</div><div class="tab">')
        for it in pages[name]:
            k = it[0]
            if k == "bar": out.append(f'<div class="a" style="left:0;top:0;width:1280px;height:50px;background:{css(BAR)}"></div>')
            elif k == "text":
                _, x, y, w, h, t, fs, col, *j = it
                out.append(f'<div class="a" style="left:{x}px;top:{y}px;width:{w}px;height:{h}px;line-height:{h}px;font-size:{fs}px;color:{css(col)};font-weight:600;text-align:{j[0] if j else "left"}">{t}</div>')
            elif k == "cell":
                _, x, y, w, h, hit, beat = it
                n = ("cell_on" if hit else "cell_off") + ("_beat" if beat else "") + ".png"
                out.append(f'<img class="a" src="{b64(n)}" style="left:{x}px;top:{y}px">')
            elif k == "btn":
                _, x, y, w, h, t = it
                out.append(f'<div class="a" style="left:{x}px;top:{y}px;width:{w}px;height:{h}px;line-height:{h}px;text-align:center;color:#e8eef6;font-size:19px;font-weight:600">{t}</div><img class="a" src="{b64("btn_off.png")}" style="left:{x}px;top:{y}px">')
            elif k == "slot":
                _, x, y, w, h, t, v, d = it
                out.append(f'<div class="a" style="left:{x}px;top:{y}px;width:{w}px;height:{h}px;background:{css(PANEL)};border-radius:4px;padding:15px">'
                           f'<div style="display:flex;justify-content:space-between;color:#e8eef6;font-size:22px;font-weight:600"><span>{t}</span><span style="color:#4d8dff">{v}</span></div>'
                           f'<div style="margin-top:18px;height:14px;background:#2c3848;border-radius:7px"><div style="width:{max(3, d * 100):.0f}%;height:14px;background:#4d8dff;border-radius:7px"></div></div></div>')
        out.append('</div><div class="ft">' + "".join(f'<div class="{"on" if n == name else ""}">{n}</div>' for n in names) + "<div></div>" * 3 + "</div></div>")
    with open(path, "w", encoding="utf-8") as f: f.write("".join(out))
    print("aperçu :", path)

if __name__ == "__main__":
    main()
