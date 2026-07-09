#!/bin/bash
UF2=$(find ~/zephyrproject/zephyr_blackbox/blackbox/build -name "zephyr.uf2" | head -1)

if [ -z "$UF2" ]; then
    echo "ERROR: No zephyr.uf2 found. Build the project first."
    exit 1
fi

echo "Waiting for Pico in BOOTSEL mode..."
for i in {1..10}; do
    if [ -d "/media/stefan/RP2350" ]; then
        echo "Pico detected!"
        break
    fi
    sleep 1
done

if [ ! -d "/media/stefan/RP2350" ]; then
    echo "ERROR: RP2350 drive not found. Hold BOOTSEL and press RESET."
    exit 1
fi

echo "Flashing $UF2..."
cp "$UF2" /media/stefan/RP2350/
echo "Done! Pico is rebooting..."
