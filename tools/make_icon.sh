#!/bin/bash
# Draws the Apps menu picture (needs librsvg and ImageMagick): the station's logo, as at the bottom of thelotradio.com, white on black.
cd "$(dirname "$0")/../assets/launcher"
magick -size 256x256 xc:none -fill '#000' -draw 'rectangle 24,24 231,231' \
	\( <(rsvg-convert -w 164 logo.svg) \) -gravity center -composite -strip PNG32:"The Lot Radio.png"
