#!/bin/sh
# Builds the SDL2 submodule into build/SDL2.xcframework, a static library for
# iOS and tvOS devices and simulators. Run it once, and again whenever the
# submodule or this script changes.
#
# Current Xcode rejects the iOS 9 and tvOS 9 deployment targets in SDL's own
# Xcode project. This script builds SDL with newer deployment targets, and our
# project links the result instead of SDL's project. The script excludes the
# Metal shader source because SDL compiles in a prebuilt copy of the shader,
# and compiling the source needs Xcode's optional Metal Toolchain.
#
# SDL_HIDAPI_DISABLED leaves out SDL's code for reading Steam Controllers over
# Bluetooth. The game doesn't use that code. If an app contains it, App Store
# Connect warns that the app doesn't explain why it needs Bluetooth. Other
# controllers still work, because SDL reads them through Apple's Game Controller
# framework.
set -eu
cd "$(dirname "$0")"

build() {  # build <SDL target> <sdk>
	xcodebuild -quiet -project SDL/Xcode/SDL/SDL.xcodeproj \
		-target "$1" -configuration Release -sdk "$2" \
		ARCHS=arm64 IPHONEOS_DEPLOYMENT_TARGET=18.0 TVOS_DEPLOYMENT_TARGET=18.0 \
		EXCLUDED_SOURCE_FILE_NAMES=SDL_shaders_metal.metal \
		OTHER_CFLAGS='$(inherited) -DSDL_HIDAPI_DISABLED=1' \
		SYMROOT="$PWD/build/sdl" OBJROOT="$PWD/build/sdl/obj"
}

build "Static Library-iOS" iphoneos
build "Static Library-iOS" iphonesimulator
build "Static Library-tvOS" appletvos
build "Static Library-tvOS" appletvsimulator

rm -rf build/SDL2.xcframework
xcodebuild -create-xcframework \
	-library build/sdl/Release-iphoneos/libSDL2.a \
	-library build/sdl/Release-iphonesimulator/libSDL2.a \
	-library build/sdl/Release-appletvos/libSDL2.a \
	-library build/sdl/Release-appletvsimulator/libSDL2.a \
	-output build/SDL2.xcframework
