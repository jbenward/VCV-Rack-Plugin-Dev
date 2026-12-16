# VCV Rack Plugin Dev
This is a testbed/development environment for creating a VCV Rack plugin.

## Build (Windows, MSYS2 MINGW64)

    make RACK_DIR=/c/path/to/Rack-SDK install

Then restart Rack 2.5.2; the "Container" module appears under "Nest Sandbox".

## Step 1 prototype
`Container`: resizable panel (drag right edge, saved), 0-8 inputs (bottom row) and 1-8 outputs (row above) set via right-click, editable labels (right-click), auto-widen to fit jacks.
Compiles against the Linux 2.5.2 SDK; not yet run in Rack.
