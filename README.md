# VCV Rack Plugin Dev
This is a testbed/development environment for creating a VCV Rack plugin.

## Build (Windows, MSYS2 MINGW64)

    make RACK_DIR=/c/path/to/Rack-SDK install

Then restart Rack 2.5.2; the "Container" module appears under "Nest Sandbox".

## Step 1 prototype
`Container`: resizable panel (drag the right edge, 6-40 HP, saved in the patch), 4 in / 4 out jacks passed through.
Compiles against the Linux 2.5.2 SDK; not yet run in Rack.
