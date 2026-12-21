# VCV Rack Plugin Dev
This is a testbed/development environment for creating a VCV Rack plugin.

## Build (Windows, MSYS2 MINGW64)

    make RACK_DIR=/c/path/to/Rack-SDK install

Then restart Rack 2.5.2; the "Container" module appears under "Nest Sandbox".

## Step 1 prototype
`Container`: resizable panel (drag right edge), 2-line patch-name box (default "PATCH 00"), 0-8 inputs (top row) and 1-8 outputs (bottom row) with row-aligned layout, up to 30 knobs (5 wide x 6 tall, unipolar or bipolar), editable labels (right-click), auto-widen.
Compiles against the Linux 2.5.2 SDK; not yet run in Rack.

## Step 3 proof: hosting a hidden inner module
Right-click the Container -> Inner module -> "Test gain (built-in)" (or "Fundamental VCO (experimental)").
The inner module and a hidden `Bridge` module are added to Rack's main engine without widgets, connected by real engine
cables. Panel inputs feed the inner inputs (in order), inner outputs feed the panel outputs, and panel knobs drive the inner
module's non-switch params (scaled to each param's range). The Inner module submenu lists the exact mapping.
Test gain: IN1 = audio, IN2 = CV, knob 1 = gain, OUT1 = result.
Check Rack's log.txt for "Container ...: built inner ..." lines.
