#!/bin/sh
# Builds the SDL2 submodule into build/SDL2.xcframework, a static library for
# iOS devices and simulators. Run once, and again after updating the submodule.
#
# SDL's own Xcode project targets iOS 9, which current Xcode refuses to build,
# so the deployment target is overridden here instead of linking that project
# into ours. The Metal shader source is excluded because SDL compiles in its
# prebuilt copy, and compiling the source needs Xcode's optional Metal Toolchain.
set -eu
cd "$(dirname "$0")"

for sdk in iphoneos iphonesimulator; do
	xcodebuild -quiet -project SDL/Xcode/SDL/SDL.xcodeproj \
		-target "Static Library-iOS" -configuration Release -sdk "$sdk" \
		ARCHS=arm64 IPHONEOS_DEPLOYMENT_TARGET=18.0 \
		EXCLUDED_SOURCE_FILE_NAMES=SDL_shaders_metal.metal \
		SYMROOT="$PWD/build/sdl" OBJROOT="$PWD/build/sdl/obj"
done

rm -rf build/SDL2.xcframework
xcodebuild -create-xcframework \
	-library build/sdl/Release-iphoneos/libSDL2.a \
	-library build/sdl/Release-iphonesimulator/libSDL2.a \
	-output build/SDL2.xcframework
