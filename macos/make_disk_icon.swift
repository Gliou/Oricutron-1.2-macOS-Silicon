// make_disk_icon.swift — dessine l'icône des disquettes Oric (.dsk) : une disquette 3 pouces
// Créé le 2026-12-06 by GliouCNR©70
//
// Usage : swift macos/make_disk_icon.swift <sortie.png>   (image 1024 × 1024)

import AppKit

let out = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "OricDisk.png"
let S: CGFloat = 1024

let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: Int(S), pixelsHigh: Int(S),
                           bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                           colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
NSGraphicsContext.saveGraphicsState()
NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
let ctx = NSGraphicsContext.current!.cgContext

func rgb(_ r: Int, _ g: Int, _ b: Int, _ a: CGFloat = 1) -> NSColor {
  NSColor(calibratedRed: CGFloat(r) / 255, green: CGFloat(g) / 255, blue: CGFloat(b) / 255, alpha: a)
}
// Repère : origine en haut à gauche, comme un dessin
func R(_ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat) -> NSRect {
  NSRect(x: x, y: S - y - h, width: w, height: h)
}

// --- Corps de la disquette 3" (plus haute que large, coins arrondis) -------
let body = R(150, 70, 724, 884)
ctx.saveGState()
ctx.setShadow(offset: CGSize(width: 0, height: -14), blur: 30, color: NSColor(white: 0, alpha: 0.45).cgColor)
rgb(28, 28, 32).setFill()
NSBezierPath(roundedRect: body, xRadius: 58, yRadius: 58).fill()
ctx.restoreGState()
// Léger dégradé de matière plastique
NSGradient(starting: rgb(58, 58, 66), ending: rgb(22, 22, 26))!
  .draw(in: NSBezierPath(roundedRect: body.insetBy(dx: 6, dy: 6), xRadius: 52, yRadius: 52), angle: -90)

// Encoche de protection en écriture (coin haut gauche)
rgb(10, 10, 12).setFill()
NSBezierPath(roundedRect: R(190, 108, 46, 70), xRadius: 10, yRadius: 10).fill()

// --- Volet métallique (en haut, au centre) --------------------------------
let shutter = R(300, 70, 424, 330)
NSGradient(colors: [rgb(236, 238, 242), rgb(170, 174, 182), rgb(214, 217, 223)])!
  .draw(in: NSBezierPath(roundedRect: shutter, xRadius: 16, yRadius: 16), angle: 0)
rgb(120, 124, 132).setStroke()
let sp = NSBezierPath(roundedRect: shutter.insetBy(dx: 2, dy: 2), xRadius: 15, yRadius: 15)
sp.lineWidth = 4; sp.stroke()
// Fenêtre de lecture
rgb(40, 40, 46).setFill()
NSBezierPath(roundedRect: R(440, 120, 144, 230), xRadius: 22, yRadius: 22).fill()
rgb(92, 64, 44).setFill()   // le support magnétique visible
NSBezierPath(roundedRect: R(456, 140, 112, 190), xRadius: 14, yRadius: 14).fill()

// --- Étiquette -----------------------------------------------------------
let label = R(214, 470, 596, 430)
rgb(246, 244, 236).setFill()
NSBezierPath(roundedRect: label, xRadius: 24, yRadius: 24).fill()
// Bandeau rouge Oric en haut de l'étiquette
let band = NSBezierPath(roundedRect: R(214, 470, 596, 120), xRadius: 24, yRadius: 24)
band.append(NSBezierPath(rect: R(214, 540, 596, 50)))
rgb(206, 32, 41).setFill()
band.fill()

func text(_ s: String, _ rect: NSRect, size: CGFloat, weight: NSFont.Weight, color: NSColor, kern: CGFloat = 0) {
  let para = NSMutableParagraphStyle(); para.alignment = .center
  let font = NSFont.systemFont(ofSize: size, weight: weight)
  let attrs: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: color,
                                              .paragraphStyle: para, .kern: kern]
  let str = NSAttributedString(string: s, attributes: attrs)
  let h = str.boundingRect(with: rect.size, options: [.usesLineFragmentOrigin]).height
  str.draw(in: NSRect(x: rect.minX, y: rect.midY - h / 2, width: rect.width, height: h))
}
text("ORIC", R(214, 470, 596, 120), size: 104, weight: .black, color: .white, kern: 18)
// Lignes d'écriture de l'étiquette
rgb(200, 196, 186).setFill()
for i in 0..<3 { NSBezierPath(rect: R(262, 640 + CGFloat(i) * 70, 500, 6)).fill() }
text("DSK", R(214, 790, 596, 100), size: 84, weight: .heavy, color: rgb(40, 40, 46), kern: 10)

NSGraphicsContext.restoreGraphicsState()
try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: out))
print("Icône écrite : \(out)")
