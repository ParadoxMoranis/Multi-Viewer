#pragma once
// Make native external render tools discoverable for GUI launches (Finder/Explorer).
// Existing user PATH stays first; only existing, fixed native install directories are added.
void configureRuntimeEnvironment();
