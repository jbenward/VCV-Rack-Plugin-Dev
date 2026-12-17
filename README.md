# VCV Rack Plugin Dev
This is a testbed/development environment for creating a VCV Rack plugin.

## Build (Windows, MSYS2 MINGW64)

    make RACK_DIR=/c/path/to/Rack-SDK install

Then restart Rack 2.5.2; the "Container" module appears under "Nest Sandbox".

## Step 1 prototype
`Container`: resizable panel (drag right edge), 2-line patch-name box (default "PATCH 00"), 0-8 inputs (top row) and 1-8 outputs (bottom row) with row-aligned layout, up to 30 knobs (5 wide x 6 tall, unipolar or bipolar), editable labels (right-click), auto-widen.
Compiles against the Linux 2.5.2 SDK; not yet run in Rack.
