#!/bin/sh
# 360x800 previews (6 s) and contact sheets from the --dump frames.
set -e
cd "$(dirname "$0")"
bin=build/p3s-splash-host
for style in sweep draw; do
	$bin --style $style --dump - --frames 180 |
		ffmpeg -v error -y -f image2pipe -c:v ppm -framerate 30 -i - \
			-vf scale=360:800:flags=area -c:v libx264 -crf 14 \
			-preset slow -pix_fmt yuv420p preview-$style.mp4
	case $style in
	sweep) pick="6 15 24 33 42 51 60 87" ;;
	draw) pick="6 15 24 33 42 49 88 127" ;;
	esac
	sel=$(for n in $pick; do printf 'eq(n\\,%s)+' $n; done)0
	$bin --style $style --dump - --frames 180 |
		ffmpeg -v error -y -f image2pipe -c:v ppm -i - \
			-vf "select=$sel,scale=360:800:flags=area,pad=364:804:2:2:0x303030,tile=4x2" \
			-frames:v 1 contact-$style.png
done
