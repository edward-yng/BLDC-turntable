 # ECE 5 Project Proposal: Mini DJ Controller

## Overview

This project proposes a compact audio player that plays WAV files from a memory card and outputs them to a speaker. A potentiometer controls volume. A motorized scratch knob uses a BLDC motor and magnetic encoder to track knob velocity and provide audio scratch feedback, inspired by the open-source [Smart Knob project](https://share.google/uAUdkYv02XkkdCNGm)as well as [Pudphones Rotation Station](https://www.instagram.com/pudphones/reel/DgRfJIatgal/)

## Features

- Play WAV audio from a memory card.
- Buffer samples read from the SD card, then stream them to the onboard DAC.
- Adjust volume with a potentiometer.
- Scratch or control playback using the motorized knob.
- Play audio through a speaker.

## Processing and improvements

- Run the motor-control loop on one of the Fruit Jam's two cores.
- Use the second core for audio streaming and real-time display updates, coordinating the work with interrupts as needed.
- Buffering SD-card samples before DAC output can help keep audio playback continuous while other tasks run.

Bluetooth streaming and use of a Raspberry Pi Pico 2 W are possible extensions and have not yet been decided.

## Parts and references

- Speaker: [eBay listing](https://www.ebay.com/itm/186655534295)
- Battery: two 18650 lithium-ion cells
- Controller: Adafruit Fruit Jam? (candidate; needs confirmation)
- Motor driver: [SimpleFOCMini](https://www.makerfabs.com/simplefocmini.html)
- BLDC motor: [DFRobot FIT1034 listing](https://www.mouser.com/en/ProductDetail/DFRobot/FIT1034?qs=6avfeC6zeS69VWqeg1y5gQ%3D%3D&mgh=1&srsltid=AYCX9vIoY9fSsu9hGvZC2BdVraxLIqlqGwW6lcVtmkDdK-TybEXPhrXBmEk)
- Motor documentation: [DFRobot FIT1034 Wiki](https://wiki.dfrobot.com/fit1034/)
- Product inspiration: [Teenage Engineering TP-7](https://teenage.engineering/store/tp-7-black)
- Scratch-control inspiration: [Pudphones video](https://www.tiktok.com/@pudphones/video/7663223596508007694)

## Open questions

- Design appropriate charging and protection for the two lithium-ion cells.
- Decide whether Bluetooth streaming is in scope.
