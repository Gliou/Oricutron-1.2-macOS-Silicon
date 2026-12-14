// clavier_azerty.swift — fabrique les images des claviers Atmos et Oric-1 en AZERTY
// Créé le 2026-12-04 by GliouCNR©70 — Oric-1 ajouté le 2026-12-04
//
//   swift macos/clavier_azerty.swift            (depuis le dossier du projet)
//
// Lit images/gfx_atmoskbd.bmp et images/gfx_oric1kbd.bmp (claviers QWERTY
// d'origine, 640 x 240, BMP 24 bits) et écrit gfx_atmoskbd_azerty.bmp et
// gfx_oric1kbd_azerty.bmp, affichés par Oricutron en mode Clavier « AZERTY » :
//   - les lettres A/Q, Z/W et M sont échangées (touches recopiées telles quelles) ;
//   - les autres touches de caractères reçoivent les inscriptions d'un clavier Mac
//     AZERTY : en haut le caractère avec Maj, en bas le caractère sans Maj.
// Atmos : les inscriptions sont sur les touches ; on les efface en recopiant, colonne
// par colonne, une ligne sans texte de la même touche (teinte variable de gauche à droite).
// Oric-1 : les inscriptions sont imprimées au-dessus des touches, sur un fond uni ;
// on les efface avec la couleur du fond et on écrit comme sur l'original :
// caractère sans Maj en bas à gauche, caractère avec Maj plus petit en haut à droite.
// Les touches spéciales (ESC, DEL, CTRL, RETURN, SHIFT, FUNCT, flèches, espace) ne changent pas.
// Les rangs des touches sont ceux de keyMap dans keyboard.c.

import Foundation
import CoreGraphics
import CoreText

let W = 640, H = 240, K = 43   // image, et taille d'une touche

struct Keyboard {
    let src: String, dst: String
    let keyPos: (Int) -> (Int, Int)        // coin haut-gauche de la touche n° i (comme kbd_init)
    let oric1: Bool                         // style Oric-1 (inscriptions au-dessus des touches)
}

let keyboards = [
    Keyboard(src: "images/gfx_atmoskbd.bmp", dst: "images/gfx_atmoskbd_azerty.bmp", keyPos: { i in
        if i < 13 { return (i * 43 + 47, 10) }
        if i < 27 { return ((i - 13) * 43 + 23, 53) }
        if i < 40 { return ((i - 27) * 43 + 38, 96) }
        return ((i - 41) * 43 + 103, 139)
    }, oric1: false),
    Keyboard(src: "images/gfx_oric1kbd.bmp", dst: "images/gfx_oric1kbd_azerty.bmp", keyPos: { i in
        if i < 13 { return (i * 43 + 40, 15) }
        if i < 27 { return ((i - 13) * 43 + 16, 58) }
        if i < 40 { return ((i - 27) * 43 + 27, 101) }
        return ((i - 40) * 43 + 49, 144)
    }, oric1: true),
]

for kb in keyboards { make(kb) }

func make(_ kb: Keyboard) {
let src = kb.src, dst = kb.dst
let keyPos = kb.keyPos

// --- Lecture du BMP (24 bits, non compressé, lignes de bas en haut) ----------
guard let file = FileManager.default.contents(atPath: src) else { fatalError("introuvable : \(src)") }
let bmp = [UInt8](file)
let dataOffset = Int(bmp[10]) | Int(bmp[11]) << 8 | Int(bmp[12]) << 16 | Int(bmp[13]) << 24
let rowSize = (W * 3 + 3) & ~3
var rgb = [UInt8](repeating: 0, count: W * H * 3)          // haut en bas, R G B
for y in 0..<H {
    let line = dataOffset + (H - 1 - y) * rowSize
    for x in 0..<W {
        let s = line + x * 3, d = (y * W + x) * 3
        rgb[d] = bmp[s + 2]; rgb[d + 1] = bmp[s + 1]; rgb[d + 2] = bmp[s]
    }
}
let original = rgb

// --- 1. Lettres : on recopie la touche d'origine à sa nouvelle place ---------
let letters = [14: 28, 28: 14, 15: 41, 41: 15, 37: 47]    // emplacement : touche affichée
for (whereKey, whichKey) in letters {
    let (dx, dy) = keyPos(whereKey), (sx, sy) = keyPos(whichKey)
    for y in 0..<K { for x in 0..<K { for c in 0..<3 {
        rgb[((dy + y) * W + dx + x) * 3 + c] = original[((sy + y) * W + sx + x) * 3 + c]
    } } }
}

// --- 2. Nouvelles inscriptions : (haut = avec Maj, bas = sans Maj) -----------
let labels: [Int: (String, String)] = [
    0: ("1", "&"), 1: ("2", "é"), 2: ("3", "\""), 3: ("4", "'"), 4: ("5", "("),
    5: ("6", "§"), 6: ("7", "è"), 7: ("8", "!"), 8: ("9", "ç"), 9: ("0", "à"),
    10: ("°", ")"), 11: ("_", "-"), 12: ("£", "`"),
    24: ("¨", "^"), 25: ("*", "$"),
    38: ("%", "ù"),
    47: ("?", ","), 48: (".", ";"), 49: ("/", ":"), 50: ("+", "="),
]

let font = CTFontCreateWithName("Helvetica-Bold" as CFString, 10.5, nil)
let smallFont = CTFontCreateWithName("Helvetica-Bold" as CFString, 8.5, nil)
let white = CGColor(red: 1, green: 1, blue: 1, alpha: 1)

// Dessine un texte centré sur (cx, baseline) dans une couche RGBA de la taille d'une touche,
// et renvoie la couverture (alpha) de chaque pixel, ligne 0 = haut.
func textAlpha(_ s: String, cx: CGFloat, baseline: CGFloat, font: CTFont = font) -> [UInt8] {
    var px = [UInt8](repeating: 0, count: K * K * 4)
    let ctx = CGContext(data: &px, width: K, height: K, bitsPerComponent: 8, bytesPerRow: K * 4,
                        space: CGColorSpaceCreateDeviceRGB(),
                        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    let attr = [kCTFontAttributeName: font, kCTForegroundColorAttributeName: white] as CFDictionary
    let line = CTLineCreateWithAttributedString(CFAttributedStringCreate(nil, s as CFString, attr))
    let width = CTLineGetTypographicBounds(line, nil, nil, nil)
    ctx.setShouldAntialias(true)
    ctx.textPosition = CGPoint(x: (cx - CGFloat(width) / 2).rounded(), y: CGFloat(K) - baseline)
    CTLineDraw(line, ctx)
    // CGContext : la ligne 0 du tampon est en haut de l'image
    return (0..<(K * K)).map { px[$0 * 4 + 3] }
}

for (key, (top, bottom)) in labels {
    let (kx, ky) = keyPos(key)
    // Placement des deux inscriptions : (texte, centre x, ligne de base, police)
    let placements: [(String, CGFloat, CGFloat, CTFont)]
    if kb.oric1 {
        // Oric-1 : effacer la zone au-dessus de la touche avec la couleur du fond (ligne 1)
        for y in 0...18 { for x in 0..<K { for c in 0..<3 {
            rgb[((ky + y) * W + kx + x) * 3 + c] = rgb[((ky + 1) * W + kx + 1) * 3 + c]
        } } }
        placements = [(top, 26, 8.5, smallFont), (bottom, 17, 16.5, font)]
    } else {
        // Atmos : chaque colonne de la face reprend la couleur de sa ligne 29
        for y in 7...30 { for x in 7...35 { for c in 0..<3 {
            rgb[((ky + y) * W + kx + x) * 3 + c] = rgb[((ky + 29) * W + kx + x) * 3 + c]
        } } }
        placements = [(top, 18.5, 16.5, font), (bottom, 18.5, 27.5, font)]
    }
    // Écrire les deux inscriptions en blanc (mélange selon la couverture du texte)
    for (text, cx, baseline, f) in placements {
        let a = textAlpha(text, cx: cx, baseline: baseline, font: f)
        for y in 0..<K { for x in 0..<K {
            let al = Int(a[y * K + x]); if al == 0 { continue }
            for c in 0..<3 {
                let i = ((ky + y) * W + kx + x) * 3 + c
                rgb[i] = UInt8((Int(rgb[i]) * (255 - al) + 250 * al) / 255)
            }
        } }
    }
}

// --- Écriture du BMP --------------------------------------------------------
var out = [UInt8](bmp[0..<dataOffset])
for y in 0..<H {
    var line = [UInt8](repeating: 0, count: rowSize)
    for x in 0..<W {
        let s = ((H - 1 - y) * W + x) * 3
        line[x * 3] = rgb[s + 2]; line[x * 3 + 1] = rgb[s + 1]; line[x * 3 + 2] = rgb[s]
    }
    out += line
}
FileManager.default.createFile(atPath: dst, contents: Data(out))
print("Écrit : \(dst)")
}
