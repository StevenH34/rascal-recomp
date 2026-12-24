#!/bin/bash
# Draws packaging/macos/icon.svg into AppIcon.icns. Needs Xcode. Only run it after
# changing the SVG: the .icns is committed and tools/package_macos.sh just copies it.
set -euo pipefail
cd "$(dirname "$0")"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/rascal-icon.XXXXXX")"
trap 'rm -rf "${WORK:?}"' EXIT
mkdir "$WORK/AppIcon.iconset"

cat > "$WORK/draw.swift" <<'SWIFT'
import AppKit
let svg = NSImage(contentsOfFile: CommandLine.arguments[1])!
for points in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let size = points * scale
        let bitmap = NSBitmapImageRep(
            bitmapDataPlanes: nil, pixelsWide: size, pixelsHigh: size, bitsPerSample: 8,
            samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
            colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
        NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
        NSGraphicsContext.current!.imageInterpolation = .high
        svg.draw(in: NSRect(x: 0, y: 0, width: size, height: size))
        NSGraphicsContext.current!.flushGraphics()
        let name = "icon_\(points)x\(points)\(scale == 2 ? "@2x" : "").png"
        let png = bitmap.representation(using: .png, properties: [:])!
        try! png.write(to: URL(fileURLWithPath: CommandLine.arguments[2] + "/" + name))
    }
}
SWIFT
xcrun swift "$WORK/draw.swift" icon.svg "$WORK/AppIcon.iconset"
iconutil --convert icns --output AppIcon.icns "$WORK/AppIcon.iconset"
echo "Wrote $PWD/AppIcon.icns"
