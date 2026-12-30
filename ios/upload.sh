#!/bin/sh
# Uploads a build of the app to App Store Connect so that TestFlight can
# install it. A TestFlight build keeps working for 90 days; a build that Xcode
# installs on a device stops working when its development profile expires.
#
# The script needs:
# - everything that a device build needs (see README);
# - an app record in App Store Connect for the bundle ID in project.yml;
# - an Apple account, signed in to Xcode, that has permission to upload
#   builds for the project's team (DEVELOPMENT_TEAM).
# Xcode signs the build with a distribution certificate that it creates in
# the team's Apple developer account.
#
# App Store Connect rejects a build number that it already has, so this script
# numbers each build with the current UTC time, such as 202612300231. The number
# overrides CURRENT_PROJECT_VERSION from project.yml for this build only.
set -eu
cd "$(dirname "$0")"

archive=build/upload/OpenTyrian2000.xcarchive
export=build/upload/export
build_number=$(date -u +%Y%m%d%H%M)

# Regenerates the Xcode project so that it matches project.yml.
xcodegen --quiet

rm -rf "$archive" "$export"
xcodebuild archive -quiet -project OpenTyrian2000.xcodeproj -scheme OpenTyrian2000 \
	-configuration Release -destination 'generic/platform=iOS' \
	-archivePath "$archive" -derivedDataPath build/upload/derived \
	-allowProvisioningUpdates CURRENT_PROJECT_VERSION="$build_number"

# Xcode copies the app with rsync and needs the one that macOS ships. With
# another rsync first in PATH, such as Homebrew's, the export stops with
# "Copy failed".
PATH="/usr/bin:$PATH" \
xcodebuild -exportArchive -archivePath "$archive" -exportPath "$export" \
	-exportOptionsPlist ExportOptions.plist -allowProvisioningUpdates

echo "Uploaded build $build_number."
